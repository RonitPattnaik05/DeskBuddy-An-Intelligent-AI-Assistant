#pragma once
#include <Arduino.h>

#define WIFI_SSID           "YOUR_WIFI_SSID"
#define WIFI_PASS           "YOUR_WIFI_PASSWORD"
#define GROQ_API_KEY        "gsk_PASTE_YOUR_GROQ_KEY_HERE"


#define GROQ_STT_MODEL      "whisper-large-v3-turbo"
#define GROQ_CHAT_MODEL     "openai/gpt-oss-120b"
#define GROQ_TTS_MODEL      "canopylabs/orpheus-v1-english"
#define GROQ_TTS_VOICE      "troy"
#define ENABLE_WEB_SEARCH   1

#define ESP32_HOST          "192.168.1.150"
#define ESP32_PORT          80

#define LOC_NAME            "Jagamohan Nagar, Bhubaneswar, Odisha, India"
#define LOC_LAT             "20.2512"
#define LOC_LON             "85.7966"
#define TZ_POSIX            "IST-5:30"

#define USE_EDGE_IMPULSE    1
#define EI_WAKE_LABEL       "buddy"
#define EI_HINT_MIN         0.80f   // >= 80%: wakes immediately when EI_REPEAT_HITS_WAKE == 1
#define EI_CONFIDENCE_MIN   0.85f   // >= 85%: instant wake -> luminous orange glow
#define EI_REPEAT_HITS_WAKE 1       // 1x >= 80% wakes immediately
#define EI_REPEAT_WINDOW_MS 5000UL
#define WAKE_RMS_GATE       120.0f
#define TOUCH_HOLD_MS       1000UL  // Hold > 1s: abort anything & start listening immediately

#define PIN_MIC_SCK         10
#define PIN_MIC_WS          11
#define PIN_MIC_SD          12

#define PIN_SPK_DIN         13
#define PIN_SPK_BCLK        14
#define PIN_SPK_LRC         15

#define PIN_TFT_DC          16
#define PIN_TFT_CS          17
#define PIN_TFT_SCL         18
#define PIN_TFT_SDA         19
#define PIN_TFT_RST         20

#define PIN_TOUCH           22

#define REC_SAMPLE_RATE     8000
#define EI_SAMPLE_RATE      16000
#define TTS_SAMPLE_RATE     24000
#define REC_MAX_SECONDS     5
#define REC_MAX_SAMPLES     (REC_SAMPLE_RATE * REC_MAX_SECONDS) // 40 KB u-law (5.0s)

// Tuned for a 3W 4-ohm speaker (soft-clipping +6.8 dB loudness maximizer in audio_io.h)
#define SPK_GAIN_Q8         560     // ~2.19x (+6.8 dB) speech boost before soft limiter
#define SPK_SOFT_KNEE       22000   // Linear below 22000, smooth compression above
#define SPK_PEAK_CLAMP      31500   // Max clean int16 ceiling (zero digital clipping)

enum Emotion : uint8_t {
  EMO_CALM = 0,
  EMO_HAPPY,
  EMO_LISTENING,
  EMO_THINKING,
  EMO_EMPATHETIC,
  EMO_CURIOUS,
  EMO_SLEEPY,
  EMO_COUNT
};

enum ScreenId : uint8_t {
  SCREEN_FACE = 0,      // Screen 1: Sleeping snot-bubble idle / Speaking & 7 Studio expressions
  SCREEN_WEATHER,       // Screen 2: Weather (°C) + IST Time (boot default)
  SCREEN_ALARM,         // Screen 3: Clock, Timer, Reminder & Alarm
  SCREEN_COUNT
};

struct Esp32Command {
  bool enabled     = false;
  bool toggle_led1 = false;
  bool toggle_led2 = false;
};

struct DeskBuddyReply {
  bool         ok = false;
  char         error_msg[48]         = {0};
  char         input_transcript[160] = {0};
  char         response_text[320]    = {0};
  Emotion      emoji                 = EMO_CALM;
  ScreenId     target_screen         = SCREEN_FACE;
  uint32_t     alarm_seconds         = 0;
  char         reminder_label[48]    = {0};
  Esp32Command esp32;
};

struct WeatherData {
  bool     valid       = false;
  float    temp_c      = 0.0f;
  float    feels_c     = 0.0f;
  int      humidity    = 0;
  float    wind_kmh    = 0.0f;
  int      wmo_code    = 0;
  uint32_t updated_ms  = 0;
};
