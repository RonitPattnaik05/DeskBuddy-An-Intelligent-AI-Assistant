#include <Arduino.h>
#include <WiFi.h>
#include <TFT_eSPI.h>
#include <time.h>

#include "config.h"
#include "face_engine.h"
#include "audio_io.h"
#include "wake_word.h"
#include "groq_client.h"
#include "screens_ui.h"

TFT_eSPI tft = TFT_eSPI();

ScreenId    currentScreen    = SCREEN_WEATHER;
bool        firstTapPending  = true;
WeatherData weather;
char        bannerMsg[160]   = "Sleeping... Say \"Buddy\" or hold 1s.";

bool        alarmArmed       = false;
bool        alarmRinging     = false;
uint32_t    alarmTargetMs    = 0;
char        alarmLabel[48]   = "Reminder";

bool        ntpStarted       = false;
bool        lastWifiState    = false;
int         lastWeatherMin   = -1;
uint32_t    lastWifiRetryMs  = 0;
uint32_t    lastFrameMs      = 0;
uint32_t    lastClockRedraw  = 0;
uint32_t    dozeAfterMs      = 0;

int         nearHitCount     = 0;
uint32_t    lastNearHitMs    = 0;

static uint32_t touchDownMs   = 0;
static bool     touchHeld     = false;
static bool     abortToListen = false;

bool isLongPressTriggered() {
  if (abortToListen) return true;
  if (digitalRead(PIN_TOUCH) == HIGH) {
    if (!touchHeld) { touchHeld = true; touchDownMs = millis(); }
    if (millis() - touchDownMs >= TOUCH_HOLD_MS) {
      abortToListen = true;
      return true;
    }
  } else {
    touchHeld = false;
  }
  return false;
}

void waitTouchRelease() {
  while (digitalRead(PIN_TOUCH) == HIGH) { delay(15); yield(); }
  touchHeld     = false;
  abortToListen = false;
}

void getIsoTime(char* out, size_t n) {
  time_t now = time(nullptr);
  struct tm t;
  localtime_r(&now, &t);
  strftime(out, n, "%Y-%m-%d %H:%M IST", &t);
}

void startTimeSyncOnce() {
  if (ntpStarted) return;
  setenv("TZ", TZ_POSIX, 1);
  tzset();
  NTP.begin("pool.ntp.org", "time.google.com");
  ntpStarted = true;
}

bool connectWifiPersistent(uint32_t timeoutMs = 15000) {
  if (WiFi.status() == WL_CONNECTED) return true;

  Serial.printf("[WIFI] Connecting to %s ...\n", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("deskbuddy");
  WiFi.noLowPowerMode();
  WiFi.setTimeout(timeoutMs);
  WiFi.begin(WIFI_SSID, WIFI_PASS);

  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < timeoutMs) {
    delay(100);
    yield();
  }

  if (WiFi.status() == WL_CONNECTED) {
    WiFi.noLowPowerMode();
    Serial.printf("[WIFI] Connected! IP=%s RSSI=%ld dBm\n",
                  WiFi.localIP().toString().c_str(), (long)WiFi.RSSI());
    startTimeSyncOnce();
    return true;
  }

  Serial.printf("[WIFI] Connect failed (status=%d)\n", (int)WiFi.status());
  return false;
}

void switchScreen(ScreenId s, bool enterSleeping = true) {
  currentScreen = s;
  nearHitCount  = 0;

  if (s == SCREEN_FACE) {
    FaceEngine::init(tft);
    if (enterSleeping) {
      FaceEngine::setEmotion(EMO_SLEEPY, true);
      dozeAfterMs = 0;
    }
    const char* hdr = (FaceEngine::getEmotion() == EMO_SLEEPY) ? "Sleeping" : "Face";
    ScreensUI::drawFaceScreenChrome(tft, hdr, bannerMsg, false);
    FaceEngine::update(tft, 0.016f);
    lastFrameMs = millis();
  } else if (s == SCREEN_WEATHER) {
    FaceEngine::deinit();
    if (!weather.valid && WiFi.status() == WL_CONNECTED) {
      ScreensUI::drawWeatherScreen(tft, weather, "Syncing weather...");
      WakeWord::stopListening();
      GroqClient::fetchWeather(weather);
      WakeWord::startListening();
    }
    ScreensUI::drawWeatherScreen(tft, weather, "Wi-Fi offline");
  } else {
    FaceEngine::deinit();
    if (time(nullptr) < 1700000000 && WiFi.status() == WL_CONNECTED) {
      WakeWord::stopListening();
      GroqClient::fetchWeather(weather);
      WakeWord::startListening();
    }
    uint32_t rem = (alarmArmed && alarmTargetMs > millis()) ? (alarmTargetMs - millis()) / 1000UL : 0;
    ScreensUI::drawAlarmScreen(tft, alarmArmed, rem, alarmLabel, alarmRinging);
    lastClockRedraw = millis();
  }
}

void enterIdleWeather() {
  alarmRinging    = false;
  nearHitCount    = 0;
  firstTapPending = true;
  dozeAfterMs     = 0;

  AudioIO::stopSpeaker();
  AudioIO::freeRecBuffer();
  FaceEngine::deinit();

  currentScreen = SCREEN_WEATHER;
  lastWifiState = (WiFi.status() == WL_CONNECTED);
  ScreensUI::drawWeatherScreen(tft, weather, lastWifiState ? "Syncing weather..." : "Wi-Fi offline");

  WakeWord::startListening();
  Serial.printf("[READY] Free heap in wake mode: %lu bytes\n", (unsigned long)rp2040.getFreeHeap());
}

void serviceBackgroundPipeline() {
  uint32_t now = millis();
  bool wifiUp = (WiFi.status() == WL_CONNECTED);

  if (!wifiUp && (now - lastWifiRetryMs >= 15000UL)) {
    lastWifiRetryMs = now;
    WakeWord::stopListening();
    wifiUp = connectWifiPersistent(8000);
    WakeWord::startListening();
  }

  bool redrawWeather = false;
  if (wifiUp != lastWifiState) {
    lastWifiState = wifiUp;
    if (currentScreen == SCREEN_WEATHER) redrawWeather = true;
    else {
      const char* hdr = (currentScreen == SCREEN_FACE)
                        ? (FaceEngine::getEmotion() == EMO_SLEEPY ? "Sleeping" : "Face")
                        : "Timer & Alarm";
      ScreensUI::drawHeader(tft, hdr, (int)currentScreen, false, true);
    }
  }

  if (wifiUp && (!weather.valid || (now - weather.updated_ms >= 900000UL))) {
    WakeWord::stopListening();
    if (GroqClient::fetchWeather(weather)) redrawWeather = true;
    WakeWord::startListening();
  }

  time_t tnow = time(nullptr);
  if (currentScreen == SCREEN_WEATHER && tnow > 1700000000) {
    struct tm t;
    localtime_r(&tnow, &t);
    if (t.tm_min != lastWeatherMin) {
      lastWeatherMin = t.tm_min;
      redrawWeather = true;
    }
  }

  if (currentScreen == SCREEN_WEATHER && redrawWeather) {
    ScreensUI::drawWeatherScreen(tft, weather, wifiUp ? "Syncing weather..." : "Wi-Fi offline");
  }
}

void runAssistantPipeline(float wakeScore, bool fromTouch = false) {
  while (true) {
    Serial.printf("\n=== LISTEN START (%s) ===\n", fromTouch ? "HOLD >1s" : "WAKE WORD");
    nearHitCount  = 0;
    alarmRinging  = false;
    dozeAfterMs   = 0;
    abortToListen = false;

    WakeWord::stopListening();
    AudioIO::stopSpeaker();
    AudioIO::freeRecBuffer();

    // 1. Glowing orange wake animation + gentle VBUS-safe chime
    ScreensUI::playWakeOrangeGlow(tft, wakeScore, fromTouch);
    AudioIO::playTone(880, 160, 0.28f);
    delay(130); // Let chime echo fade before mic noise-floor calibration

    if (fromTouch || digitalRead(PIN_TOUCH) == HIGH) {
      waitTouchRelease();
    }

    // 2. Screen 1: Attentive Listening face + glowing orange border & live mic wave
    currentScreen   = SCREEN_FACE;
    firstTapPending = false;
    FaceEngine::init(tft);
    FaceEngine::setEmotion(EMO_LISTENING, true);
    char listenPrompt[32];
    snprintf(listenPrompt, sizeof(listenPrompt), "Speak now (up to %ds)...", REC_MAX_SECONDS);
    ScreensUI::drawFaceScreenChrome(tft, "Listening", listenPrompt, true);
    FaceEngine::update(tft, 0.016f);

    size_t samples = AudioIO::recordUntilDoneOr10s(
      [](float rmsNorm, float elapsedSec) {
        FaceEngine::setAudioLevel(rmsNorm * 0.45f);
        FaceEngine::update(tft, 0.05f);
        ScreensUI::updateListeningOrangeGlow(tft, rmsNorm, elapsedSec);
      },
      isLongPressTriggered
    );
    FaceEngine::setAudioLevel(0.0f);

    if (abortToListen) { fromTouch = true; continue; }

    if (samples == 0) {
      AudioIO::freeRecBuffer();
      strlcpy(bannerMsg, "Didn't catch that. Hold 1s or say \"Buddy\".", sizeof(bannerMsg));
      FaceEngine::setEmotion(EMO_SLEEPY, true);
      ScreensUI::drawFaceScreenChrome(tft, "Sleeping", bannerMsg, false);
      FaceEngine::update(tft, 0.016f);
      break;
    }

    // 3. Transcribe speech (free 4 KB sprite temporarily during 80 KB + TLS upload)
    FaceEngine::setEmotion(EMO_THINKING, true);
    FaceEngine::update(tft, 0.05f);
    ScreensUI::drawHeader(tft, "Transcribing", 0, true, true);
    ScreensUI::drawBanner(tft, "Understanding speech...", true);
    FaceEngine::deinit();

    if (WiFi.status() != WL_CONNECTED && !connectWifiPersistent(10000)) {
      AudioIO::freeRecBuffer();
      strlcpy(bannerMsg, "Wi-Fi offline. Check 2.4GHz piserver.", sizeof(bannerMsg));
      FaceEngine::init(tft);
      FaceEngine::setEmotion(EMO_EMPATHETIC, false);
      ScreensUI::drawFaceScreenChrome(tft, "Face", bannerMsg, false);
      FaceEngine::update(tft, 0.016f);
      dozeAfterMs = millis() + 4500UL;
      break;
    }

    char transcript[160] = {0};
    char sttErr[48]      = {0};
    bool sttOk = GroqClient::transcribeUlaw(AudioIO::g_ulaw_buf, samples, transcript, sizeof(transcript),
                                            sttErr, sizeof(sttErr), isLongPressTriggered);
    AudioIO::freeRecBuffer();

    if (abortToListen) { fromTouch = true; continue; }

    FaceEngine::init(tft);
    if (!sttOk) {
      snprintf(bannerMsg, sizeof(bannerMsg), "Err: %s", sttErr[0] ? sttErr : "STT failed");
      FaceEngine::setEmotion(EMO_EMPATHETIC, false);
      ScreensUI::drawFaceScreenChrome(tft, "Face", bannerMsg, false);
      FaceEngine::update(tft, 0.016f);
      dozeAfterMs = millis() + 4500UL;
      break;
    }

    // 4. Query Groq GPT-OSS-120B (short human English, Jagamohan Nagar default, Team Spass identity)
    FaceEngine::setEmotion(EMO_THINKING, true);
    ScreensUI::drawFaceScreenChrome(tft, "Thinking", transcript, true);
    FaceEngine::update(tft, 0.05f);

    char isoNow[32];
    getIsoTime(isoNow, sizeof(isoNow));
    DeskBuddyReply rep = GroqClient::askGroqWithText(transcript, isoNow, isLongPressTriggered);

    if (abortToListen) { fromTouch = true; continue; }

    if (!rep.ok) {
      snprintf(bannerMsg, sizeof(bannerMsg), "Err: %s", rep.error_msg[0] ? rep.error_msg : "Check COM9");
      FaceEngine::setEmotion(EMO_EMPATHETIC, false);
      ScreensUI::drawFaceScreenChrome(tft, "Face", bannerMsg, false);
      FaceEngine::update(tft, 0.016f);
      dozeAfterMs = millis() + 4500UL;
      break;
    }

    if (rep.esp32.enabled) GroqClient::sendEsp32Toggle(rep.esp32);
    if (rep.alarm_seconds > 0) {
      alarmArmed    = true;
      alarmRinging  = false;
      alarmTargetMs = millis() + (rep.alarm_seconds * 1000UL);
      strlcpy(alarmLabel, rep.reminder_label, sizeof(alarmLabel));
    }

    // 5. Clean speaking animation (expressive mouth + 7-bar orange equalizer) + Orpheus TTS
    strlcpy(bannerMsg, rep.response_text, sizeof(bannerMsg));
    FaceEngine::init(tft);
    Emotion speakEmo = (rep.emoji == EMO_SLEEPY) ? EMO_CALM : rep.emoji;
    FaceEngine::setEmotion(speakEmo, true);
    ScreensUI::drawFaceScreenChrome(tft, "Speaking", bannerMsg, true);
    FaceEngine::update(tft, 0.016f);

    char ttsErr[48] = {0};
    bool ttsOk = GroqClient::speakWithGroqTTS(
      rep.response_text,
      ttsErr,
      sizeof(ttsErr),
      [](float level, float dt) {
        FaceEngine::setAudioLevel(level);
        FaceEngine::update(tft, dt);
        ScreensUI::updateSpeakingOrangeWave(tft, level);
      },
      isLongPressTriggered
    );

    if (abortToListen) { fromTouch = true; continue; }

    // 6. Settle onto Screen 1 (drifts back to sleeping snot-bubble after 4.5s) or target screen
    if (!ttsOk) {
      Serial.printf("[TTS] Failed: %s\n", ttsErr);
      ScreensUI::drawFaceScreenChrome(tft, ttsErr[0] ? ttsErr : "TTS err", bannerMsg, false);
      FaceEngine::update(tft, 0.016f);
      dozeAfterMs = millis() + 4500UL;
    } else if (rep.target_screen != SCREEN_FACE) {
      switchScreen(rep.target_screen, true);
    } else {
      ScreensUI::drawFaceScreenChrome(tft, "Face", bannerMsg, false);
      FaceEngine::update(tft, 0.016f);
      dozeAfterMs = millis() + 4500UL;
    }
    break;
  }

  lastFrameMs = millis();
  WakeWord::startListening();
}

void handleTouch() {
  static bool wasDown = false;
  static uint32_t downAt = 0;

  bool isDown = (digitalRead(PIN_TOUCH) == HIGH);
  if (isDown && !wasDown) {
    wasDown = true; downAt = millis();
  } else if (isDown && wasDown && (millis() - downAt >= TOUCH_HOLD_MS)) {
    wasDown = false;
    runAssistantPipeline(1.0f, true);
  } else if (!isDown && wasDown) {
    wasDown = false;
    if (alarmRinging) {
      alarmRinging = false;
      alarmArmed   = false;
      switchScreen(SCREEN_WEATHER, true);
      WakeWord::startListening();
      return;
    }
    if (firstTapPending) {
      firstTapPending = false;
      switchScreen(SCREEN_FACE, true);
    } else {
      switchScreen((ScreenId)((currentScreen + 1) % SCREEN_COUNT), true);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIN_TOUCH, INPUT);

  tft.init();
  tft.setRotation(0);

  // Two-tone boot chime verifies MAX98357A speaker immediately on power-up
  AudioIO::playTone(660, 140, 0.28f);
  AudioIO::playTone(880, 180, 0.28f);

  tft.fillScreen(ScreensUI::COL_BG);
  ScreensUI::drawHeader(tft, "DeskBuddyy", -1, true, false);
  tft.setTextDatum(MC_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(ScreensUI::COL_FG, ScreensUI::COL_BG);
  tft.drawString("Connecting to piserver...", 120, 148);
  tft.setTextDatum(TL_DATUM);

  if (connectWifiPersistent(15000)) {
    tft.setTextDatum(MC_DATUM);
    tft.drawString("Fetching time & weather...", 120, 174);
    tft.setTextDatum(TL_DATUM);
    GroqClient::fetchWeather(weather);
  }

  enterIdleWeather();
}

void loop() {
  handleTouch();

  if (alarmArmed && !alarmRinging && (int32_t)(millis() - alarmTargetMs) >= 0) {
    WakeWord::stopListening();
    alarmRinging = true;
    switchScreen(SCREEN_ALARM, true);
  }
  if (alarmRinging) {
    AudioIO::playTone(1046, 160, 0.28f);
    delay(140);
    return;
  }

  float tickRms = 0.0f;
  bool shouldClassify = WakeWord::stepCapture16ms(tickRms);

  if (nearHitCount > 0 && (millis() - lastNearHitMs > EI_REPEAT_WINDOW_MS)) {
    nearHitCount = 0;
    ScreensUI::drawIdleFooter(tft, currentScreen);
  }

  uint32_t now = millis();
  if (currentScreen == SCREEN_FACE) {
    if (dozeAfterMs > 0 && (int32_t)(now - dozeAfterMs) >= 0) {
      dozeAfterMs = 0;
      FaceEngine::setEmotion(EMO_SLEEPY, true);
      ScreensUI::drawHeader(tft, "Sleeping", 0, false, true);
    }
    float dt = fminf(0.05f, (now - lastFrameMs) * 0.001f);
    lastFrameMs = now;
    FaceEngine::update(tft, dt);
  } else if (currentScreen == SCREEN_ALARM && (now - lastClockRedraw >= 1000)) {
    lastClockRedraw = now;
    uint32_t rem = (alarmArmed && alarmTargetMs > now) ? (alarmTargetMs - now) / 1000UL : 0;
    ScreensUI::drawAlarmScreen(tft, alarmArmed, rem, alarmLabel, alarmRinging);
  }

  serviceBackgroundPipeline();

  if (shouldClassify) {
    float score = WakeWord::classifyCurrentWindow();

    if (score >= EI_CONFIDENCE_MIN) {
      runAssistantPipeline(score, false);
    } else if (score >= EI_HINT_MIN) {
      if (millis() - lastNearHitMs > EI_REPEAT_WINDOW_MS) nearHitCount = 0;
      nearHitCount++;
      lastNearHitMs = millis();

      if (nearHitCount >= EI_REPEAT_HITS_WAKE) {
        runAssistantPipeline(score, false);
      } else {
        ScreensUI::playOrangeNearRipple(tft, score, nearHitCount);
      }
    }
  }
}
