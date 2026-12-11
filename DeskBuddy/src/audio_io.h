#pragma once
#include <I2S.h>
#include <stdlib.h>
#include <math.h>
#include "config.h"

namespace AudioIO {

static uint8_t* g_ulaw_buf = nullptr;
static I2S i2sIn(INPUT);
static I2S i2sOut(OUTPUT);
static bool    micRunning = false;
static bool    spkRunning = false;
static bool    useRightCh = false;
static uint8_t micShift   = 13;
static int32_t dcEstQ8    = 0;

static inline uint8_t linearToUlaw(int16_t pcm) {
  const int BIAS = 0x84;
  const int CLIP = 32635;
  int sign = (pcm >> 8) & 0x80;
  int mag  = sign ? -(int)pcm : (int)pcm;
  if (mag > CLIP) mag = CLIP;
  mag += BIAS;
  int exp = 7;
  for (int mask = 0x4000; (mag & mask) == 0 && exp > 0; exp--, mask >>= 1) {}
  int mant = (mag >> (exp + 3)) & 0x0F;
  return (uint8_t)(~(sign | (exp << 4) | mant));
}

static inline int16_t ulawToLinear(uint8_t u) {
  u = ~u;
  int sign = u & 0x80;
  int exp  = (u >> 4) & 0x07;
  int mant = u & 0x0F;
  int mag  = ((mant << 3) + 0x84) << exp;
  mag -= 0x84;
  return (int16_t)(sign ? -mag : mag);
}

// Broadcast-style soft-knee loudness maximizer (+6.8 dB boost, C1 smooth compression, zero clipping)
static inline int16_t maximizeAndSoftLimit(int16_t s) {
  int32_t x  = ((int32_t)s * SPK_GAIN_Q8) >> 8;
  int32_t ax = (x < 0) ? -x : x;
  if (ax > SPK_SOFT_KNEE) {
    int32_t over = ax - SPK_SOFT_KNEE;
    int32_t head = SPK_PEAK_CLAMP - SPK_SOFT_KNEE;
    int32_t comp = (over * head) / (over + head);
    ax = SPK_SOFT_KNEE + comp;
    x  = (x < 0) ? -ax : ax;
  }
  return (int16_t)x;
}

bool allocRecBuffer() {
  if (!g_ulaw_buf) g_ulaw_buf = (uint8_t*)malloc(REC_MAX_SAMPLES);
  return g_ulaw_buf != nullptr;
}

void freeRecBuffer() {
  if (g_ulaw_buf) { free(g_ulaw_buf); g_ulaw_buf = nullptr; }
}

void stopMic()     { if (micRunning) { i2sIn.end();  micRunning = false; } }
void stopSpeaker() { if (spkRunning) { i2sOut.end(); spkRunning = false; } }

// Push silence through all 14 DMA buffers so speech tails never cut off or pop
void drainAndStopSpeaker() {
  if (!spkRunning) return;
  for (int i = 0; i < 4096; i++) {
    i2sOut.write16(0, 0);
    if ((i & 0xFF) == 0) yield();
  }
  i2sOut.flush();
  delay(20);
  stopSpeaker();
}

// shiftBits: 13 (+18 dB) for wake-word, 12 (+24 dB) for desk-distance STT recording
bool startMic(uint32_t sampleRate, uint8_t shiftBits = 13) {
  stopSpeaker();
  stopMic();
  micShift   = shiftBits;
  useRightCh = false;
  dcEstQ8    = 0;

  i2sIn.setBCLK(PIN_MIC_SCK);
  i2sIn.setDATA(PIN_MIC_SD);
  i2sIn.setBitsPerSample(32);
  i2sIn.setBuffers(4, 256);
  micRunning = i2sIn.begin(sampleRate);
  if (!micRunning) return false;

  uint64_t sumL = 0, sumR = 0;
  int warmDrop = (sampleRate >= 16000) ? 800 : 560;
  for (int i = 0; i < warmDrop; i++) {
    int32_t l = 0, r = 0;
    i2sIn.read32(&l, &r);
    if (i >= warmDrop - 256) {
      sumL += (l < 0) ? (uint64_t)(-(int64_t)l) : (uint64_t)l;
      sumR += (r < 0) ? (uint64_t)(-(int64_t)r) : (uint64_t)r;
    }
    if ((i & 0xFF) == 0) yield();
  }
  useRightCh = (sumR > sumL * 2ULL);

  int64_t dcSum = 0;
  for (int i = 0; i < 256; i++) {
    int32_t l = 0, r = 0;
    i2sIn.read32(&l, &r);
    int32_t raw = useRightCh ? r : l;
    dcSum += (raw >> micShift);
  }
  dcEstQ8 = (int32_t)((dcSum / 256) << 8);
  yield();
  return true;
}

bool startSpeaker(uint32_t sampleRate, uint8_t dmaBuffers = 14) {
  stopMic();
  stopSpeaker();
  i2sOut.setBCLK(PIN_SPK_BCLK); // GP14 = BCLK, GP15 = LRC (pin + 1)
  i2sOut.setDATA(PIN_SPK_DIN);  // GP13 = DIN
  i2sOut.setBitsPerSample(16);
  i2sOut.setBuffers(dmaBuffers, 512); // 14x512 = 28 KB (~300 ms hardware cushion @ 24 kHz)
  spkRunning = i2sOut.begin(sampleRate);
  if (!spkRunning) {
    Serial.printf("[SPK] I2S begin(%lu) failed!\n", (unsigned long)sampleRate);
  }
  return spkRunning;
}

inline int16_t readMicSample16() {
  int32_t l = 0, r = 0;
  i2sIn.read32(&l, &r);
  int32_t raw = useRightCh ? r : l;
  int32_t shifted = raw >> micShift;
  int32_t dc = dcEstQ8 >> 8;
  dcEstQ8 += (shifted - dc);
  int32_t s = shifted - dc;
  if (s >  32767) s =  32767;
  if (s < -32768) s = -32768;
  return (int16_t)s;
}

size_t recordUntilDoneOr10s(void (*onFrameTick)(float rmsNorm, float elapsedSec), bool (*shouldAbort)()) {
  if (!allocRecBuffer() || !startMic(REC_SAMPLE_RATE, 12)) return 0;

  const size_t CHUNK          = 400;   // 50 ms @ 8 kHz
  const int    SILENCE_CHUNKS = 25;    // 1.25s silence stops recording
  const int    MIN_SPEECH_CHK = 14;
  const size_t START_WAIT_SMP = REC_SAMPLE_RATE * 4;

  size_t total = 0;
  uint64_t calSq = 0;
  for (int c = 0; c < 2; c++) {
    if (shouldAbort && shouldAbort()) { stopMic(); return 0; }
    for (size_t i = 0; i < CHUNK; i++) {
      int16_t s = readMicSample16();
      g_ulaw_buf[total + i] = linearToUlaw(s);
      calSq += (int32_t)s * (int32_t)s;
    }
    total += CHUNK;
    yield();
  }

  float noiseFloor   = sqrtf((float)calSq / (float)total);
  float cappedNoise  = fminf(noiseFloor, 450.0f);
  float speechThresh = fmaxf(240.0f, cappedNoise * 1.85f);
  float quietThresh  = fmaxf(160.0f, cappedNoise * 1.35f);
  bool  speechHeard  = (noiseFloor > 550.0f);
  int   speechChunk  = speechHeard ? 2 : 0;
  int   silentCount  = 0;
  float maxChunkRms  = noiseFloor;

  Serial.printf("[VAD] ch=%s noise=%d startTh=%d stopTh=%d imm=%d\n",
                useRightCh ? "R" : "L", (int)noiseFloor, (int)speechThresh,
                (int)quietThresh, speechHeard ? 1 : 0);

  while (total + CHUNK <= REC_MAX_SAMPLES) {
    if (shouldAbort && shouldAbort()) { stopMic(); return 0; }

    uint64_t sumSq = 0;
    for (size_t i = 0; i < CHUNK; i++) {
      int16_t s = readMicSample16();
      g_ulaw_buf[total + i] = linearToUlaw(s);
      sumSq += (int32_t)s * (int32_t)s;
    }
    yield();
    total += CHUNK;

    float rms = sqrtf((float)sumSq / CHUNK);
    if (rms > maxChunkRms) maxChunkRms = rms;
    float elapsed = (float)total / (float)REC_SAMPLE_RATE;
    if (onFrameTick) onFrameTick(fminf(1.0f, rms / 3500.0f), elapsed);

    if (rms >= speechThresh) {
      speechHeard = true;
      speechChunk++;
      silentCount = 0;
    } else if (speechHeard) {
      speechChunk++;
      if (rms < quietThresh) {
        if (speechChunk >= MIN_SPEECH_CHK && ++silentCount >= SILENCE_CHUNKS) {
          Serial.printf("[VAD] End of speech at %dms (maxRms=%d)\n",
                        (int)(elapsed * 1000.0f), (int)maxChunkRms);
          break;
        }
      } else {
        silentCount = 0;
      }
    } else if (total >= START_WAIT_SMP) {
      break;
    }
  }

  stopMic();

  float minAcceptRms = fmaxf(180.0f, cappedNoise * 1.45f);
  if (!speechHeard && maxChunkRms < minAcceptRms) {
    Serial.printf("[VAD] Rejected silence (maxRms=%d < min=%d)\n", (int)maxChunkRms, (int)minAcceptRms);
    return 0;
  }

  if (speechHeard && silentCount >= 8) {
    size_t trim = (size_t)(silentCount - 5) * CHUNK;
    if (total > trim + REC_SAMPLE_RATE / 2) total -= trim;
  }
  Serial.printf("[VAD] Captured %dms (maxRms=%d, %u B)\n",
                (int)((total * 1000UL) / REC_SAMPLE_RATE), (int)maxChunkRms, (unsigned)total);
  return total;
}

// Smooth pop-free chime with 12 ms fade-in / fade-out envelope
void playTone(uint16_t freqHz, uint16_t durationMs = 170, float gain = 0.50f) {
  if (!startSpeaker(16000, 6)) return;
  if (gain > 0.65f) gain = 0.65f;
  uint32_t n = (16000UL * durationMs) / 1000UL;
  uint32_t ramp = 192; // 12 ms
  float phase = 0.0f, inc = 6.283185f * freqHz / 16000.0f;
  for (uint32_t i = 0; i < n; i++) {
    float env = 1.0f;
    if (i < ramp)          env = (float)i / (float)ramp;
    else if (i > n - ramp) env = (float)(n - i) / (float)ramp;
    int16_t s = (int16_t)(sinf(phase) * 32767.0f * gain * env);
    i2sOut.write16(s, s);
    phase += inc;
    if ((i & 0xFF) == 0) yield();
  }
  drainAndStopSpeaker();
}

} // namespace AudioIO
