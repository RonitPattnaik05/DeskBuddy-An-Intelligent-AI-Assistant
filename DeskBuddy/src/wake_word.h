#pragma once
#include <stdlib.h>
#include <math.h>
#include "config.h"
#include "audio_io.h"

#if USE_EDGE_IMPULSE
  #include "edge-impulse-sdk/classifier/ei_run_classifier.h"
#endif

namespace WakeWord {

static inline bool equalsIgnoreCase(const char* a, const char* b) {
  if (!a || !b) return false;
  while (*a && *b) {
    char ca = (*a >= 'A' && *a <= 'Z') ? (*a + 32) : *a;
    char cb = (*b >= 'A' && *b <= 'Z') ? (*b + 32) : *b;
    if (ca != cb) return false;
    a++; b++;
  }
  return (*a == '\0' && *b == '\0');
}

#if USE_EDGE_IMPULSE
static int16_t* g_ring_buf        = nullptr;
static size_t   g_total_len       = 0;
static size_t   g_ring_head       = 0;
static bool     g_ring_filled     = false;
static bool     g_speech_pending  = false;
static size_t   g_post_onset_cnt  = 0;
static uint32_t g_last_eval_ms    = 0;
static float    g_recent_rms      = 0.0f;
static bool     g_low_ram_mode    = false;
static size_t   g_prev_offset     = 0;
static size_t   g_stride          = 0;

static int getRingSignalData(size_t offset, size_t length, float* out_ptr) {
  if (!g_ring_buf) {
    memset(out_ptr, 0, length * sizeof(float));
    return 0;
  }

  size_t start = (g_ring_head + offset) % g_total_len;
  size_t first = g_total_len - start;
  if (first >= length) {
    numpy::int16_to_float(&g_ring_buf[start], out_ptr, length);
  } else {
    numpy::int16_to_float(&g_ring_buf[start], out_ptr, first);
    numpy::int16_to_float(&g_ring_buf[0], out_ptr + first, length - first);
  }

  if (g_low_ram_mode) {
    if (offset > 0 && g_stride == 0) g_stride = offset - g_prev_offset;
    g_prev_offset = offset;
    bool isFinal = (offset + length >= g_total_len) ||
                   (g_stride > 0 && (offset + g_stride + length > g_total_len));
    if (isFinal) {
      free(g_ring_buf);
      g_ring_buf = nullptr;
    }
  }
  return 0;
}

bool startListening() {
  g_total_len = EI_CLASSIFIER_RAW_SAMPLE_COUNT;
  if (!g_ring_buf) {
    g_ring_buf = (int16_t*)malloc(g_total_len * sizeof(int16_t));
    if (!g_ring_buf) {
      Serial.printf("[ML] OOM allocating ring buf (free=%lu)\n", (unsigned long)rp2040.getFreeHeap());
      return false;
    }
    memset(g_ring_buf, 0, g_total_len * sizeof(int16_t));
  }
  g_ring_head      = 0;
  g_ring_filled    = false;
  g_speech_pending = false;
  g_post_onset_cnt = 0;
  g_last_eval_ms   = millis();
  run_classifier_init();
  return AudioIO::startMic(EI_SAMPLE_RATE);
}

void stopListening() {
  AudioIO::stopMic();
  if (g_ring_buf) { free(g_ring_buf); g_ring_buf = nullptr; }
  g_ring_filled    = false;
  g_speech_pending = false;
  run_classifier_deinit();
}

bool stepCapture16ms(float& outRms) {
  outRms = 0.0f;
  if (!g_ring_buf || !AudioIO::micRunning) {
    if (!startListening()) return false;
  }

  const size_t TICK_SAMPLES = 256;
  uint64_t sumSq = 0;
  for (size_t i = 0; i < TICK_SAMPLES; i++) {
    int16_t s = AudioIO::readMicSample16();
    g_ring_buf[g_ring_head] = s;
    if (++g_ring_head >= g_total_len) {
      g_ring_head   = 0;
      g_ring_filled = true;
    }
    sumSq += (int32_t)s * (int32_t)s;
  }
  yield();

  float rms = sqrtf((float)sumSq / TICK_SAMPLES);
  g_recent_rms = rms;
  outRms = rms;

  if (!g_ring_filled) return false;

  if (rms >= WAKE_RMS_GATE) {
    if (!g_speech_pending) {
      g_speech_pending = true;
      g_post_onset_cnt = 0;
    }
  }

  if (g_speech_pending) {
    g_post_onset_cnt += TICK_SAMPLES;
    if (g_post_onset_cnt >= 7200) {
      g_speech_pending = false;
      g_post_onset_cnt = 0;
      return true;
    }
  }

  if (millis() - g_last_eval_ms >= 2800UL) {
    return true;
  }
  return false;
}

float classifyCurrentWindow() {
  if (!g_ring_buf) return 0.0f;
  AudioIO::stopMic();
  yield();

  g_prev_offset = 0;
  g_stride      = 0;

  signal_t signal;
  signal.total_length = g_total_len;
  signal.get_data     = &getRingSignalData;

  ei_impulse_result_t result = {0};
  EI_IMPULSE_ERROR err = run_classifier(&signal, &result, false);
  g_last_eval_ms = millis();
  yield();

  if (err == EI_IMPULSE_OUT_OF_MEMORY && !g_low_ram_mode) {
    Serial.println("[ML] Tight heap -> enabling auto-free DSP mode");
    g_low_ram_mode = true;
  }

  if (!g_ring_buf) {
    g_ring_buf = (int16_t*)malloc(g_total_len * sizeof(int16_t));
    if (g_ring_buf) memset(g_ring_buf, 0, g_total_len * sizeof(int16_t));
    g_ring_head   = 0;
    g_ring_filled = false;
  }
  AudioIO::startMic(EI_SAMPLE_RATE);
  for (int i = 0; i < 256; i++) AudioIO::readMicSample16();

  if (err != EI_IMPULSE_OK) {
    Serial.printf("[ML] run_classifier error %d (free=%lu)\n", (int)err, (unsigned long)rp2040.getFreeHeap());
    return 0.0f;
  }

  float buddyScore = 0.0f;
  for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
    Serial.print(result.classification[i].label);
    Serial.print(": ");
    Serial.print(result.classification[i].value, 3);
    Serial.print("  ");
    if (equalsIgnoreCase(result.classification[i].label, EI_WAKE_LABEL)) {
      buddyScore = result.classification[i].value;
    }
  }
  Serial.printf("| rms=%d dsp=%dms nn=%dms free=%lu\n",
                (int)g_recent_rms, result.timing.dsp, result.timing.classification,
                (unsigned long)rp2040.getFreeHeap());
  return buddyScore;
}
#else
bool startListening() { return true; }
void stopListening() {}
bool stepCapture16ms(float& outRms) { outRms = 0.0f; delay(16); yield(); return false; }
float classifyCurrentWindow() { return 0.0f; }
#endif

} // namespace WakeWord
