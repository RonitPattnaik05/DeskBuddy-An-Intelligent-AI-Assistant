#pragma once
#include <I2S.h>
#include <stdlib.h>
#include <math.h>
#include "config.h"

namespace AudioIO {

static uint8_t* g_ulaw_buf = nullptr;
static I2S i2sIn(INPUT);
static I2S i2sOut(OUTPUT);
static bool micRunning = false;
static bool spkRunning = false;
static int32_t dcEst   = 0;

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

static inline int16_t applySafeLimit(int16_t s) {
  int32_t v = ((int32_t)s * SPK_VOL_MUL_Q8) >> 8;
  if (v >  SPK_PEAK_CLAMP) v =  SPK_PEAK_CLAMP;
  if (v < -SPK_PEAK_CLAMP) v = -SPK_PEAK_CLAMP;
  return (int16_t)v;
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

void drainAndStopSpeaker() {
  if (!spkRunning) return;
  for (int i = 0; i < 2048; i++) {
    i2sOut.write16(0, 0);
    if ((i & 0xFF) == 0) yield();
  }
  i2sOut.flush();
  delay(25);
  stopSpeaker();
}

bool startMic(uint32_t sampleRate) {
  stopSpeaker();
  stopMic();
  dcEst = 0;
  i2sIn.setBCLK(PIN_MIC_SCK);
  i2sIn.setDATA(PIN_MIC_SD);
  i2sIn.setBitsPerSample(32);
  i2sIn.setBuffers(4, 256);
  micRunning = i2sIn.begin(sampleRate);
  return micRunning;
}

bool startSpeaker(uint32_t sampleRate) {
  stopMic();
  stopSpeaker();
  i2sOut.setBCLK(PIN_SPK_BCLK); // GP14 = BCLK, GP15 = LRC (pin + 1)
  i2sOut.setDATA(PIN_SPK_DIN);  // GP13 = DIN
  i2sOut.setBitsPerSample(16);
  i2sOut.setBuffers(8, 512);    // ~170 ms DMA cushion @ 24 kHz
  spkRunning = i2sOut.begin(sampleRate);
  if (!spkRunning) {
    Serial.printf("[SPK] I2S begin(%lu) failed!\n", (unsigned long)sampleRate);
  }
  return spkRunning;
}

inline int16_t readMicSample16() {
  int32_t l = 0, r = 0;
  i2sIn.read32(&l, &r);
  int32_t raw = (l != 0) ? l : r;
  int32_t shifted = raw >> 14;
  dcEst += (shifted - dcEst) >> 8;
  int32_t s = shifted - dcEst;
  if (s >  32767) s =  32767;
  if (s < -32768) s = -32768;
  return (int16_t)s;
}

size_t recordUntilDoneOr10s(void (*onFrameTick)(float rmsNorm, float elapsedSec), bool (*shouldAbort)()) {
  if (!allocRecBuffer() || !startMic(REC_SAMPLE_RATE)) return 0;

  const size_t CHUNK          = 400;   // 50 ms @ 8 kHz
  const int    SILENCE_CHUNKS = 25;    // 1.25s silence stops recording
  const int    MIN_SPEECH_CHK = 16;
  const size_t START_WAIT_SMP = REC_SAMPLE_RATE * 35 / 10;

  uint64_t calSq = 0;
  for (int i = 0; i < 1200; i++) {
    if (shouldAbort && shouldAbort()) { stopMic(); return 0; }
    int16_t s = readMicSample16();
    if (i >= 400) calSq += (int32_t)s * (int32_t)s;
    if ((i & 0xFF) == 0) yield();
  }
  float noiseFloor   = sqrtf((float)calSq / 800.0f);
  float speechThresh = fmaxf(280.0f, noiseFloor * 2.1f);
  float quietThresh  = fmaxf(200.0f, noiseFloor * 1.45f);
  Serial.printf("[VAD] noise=%d startTh=%d stopTh=%d (max %ds)\n",
                (int)noiseFloor, (int)speechThresh, (int)quietThresh, REC_MAX_SECONDS);

  size_t total       = 0;
  int    silentCount = 0;
  int    speechChunk = 0;
  bool   speechHeard = false;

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
    float elapsed = (float)total / (float)REC_SAMPLE_RATE;
    if (onFrameTick) onFrameTick(fminf(1.0f, rms / 4500.0f), elapsed);

    if (rms >= speechThresh) {
      speechHeard = true;
      speechChunk++;
      silentCount = 0;
    } else if (speechHeard) {
      speechChunk++;
      if (rms < quietThresh) {
        if (speechChunk >= MIN_SPEECH_CHK && ++silentCount >= SILENCE_CHUNKS) {
          Serial.printf("[VAD] End of speech at %dms\n", (int)(elapsed * 1000.0f));
          break;
        }
      } else {
        silentCount = 0;
      }
    } else if (total >= START_WAIT_SMP) {
      if (rms < 80.0f && ++silentCount >= 10) break;
    }
  }

  stopMic();
  if (speechHeard && silentCount >= 8) {
    size_t trim = (size_t)(silentCount - 5) * CHUNK;
    if (total > trim + REC_SAMPLE_RATE / 2) total -= trim;
  }
  Serial.printf("[VAD] Captured %dms (%u bytes u-law)\n",
                (int)((total * 1000UL) / REC_SAMPLE_RATE), (unsigned)total);
  return total;
}

void playTone(uint16_t freqHz, uint16_t durationMs = 180, float gain = 0.28f) {
  if (!startSpeaker(16000)) return;
  if (gain > 0.35f) gain = 0.35f; // Safe ceiling for VBUS-shared 6 dB amp
  uint32_t n = (16000UL * durationMs) / 1000UL;
  float phase = 0.0f, inc = 6.283185f * freqHz / 16000.0f;
  for (uint32_t i = 0; i < n; i++) {
    int16_t s = (int16_t)(sinf(phase) * 32767.0f * gain);
    i2sOut.write16(s, s);
    phase += inc;
    if ((i & 0xFF) == 0) yield();
  }
  drainAndStopSpeaker();
}

} // namespace AudioIO
