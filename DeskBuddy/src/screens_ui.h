#pragma once
#include <WiFi.h>
#include <TFT_eSPI.h>
#include <time.h>
#include <math.h>
#include "config.h"
#include "face_engine.h"

namespace ScreensUI {

static const uint16_t COL_BG          = 0x10A2; // Matte Charcoal (#141312)
static const uint16_t COL_HAIR        = 0x2944; // Minimal Hairline (#2C2A27)
static const uint16_t COL_MUTED       = 0x7BCF; // Warm Stone Gray (#7E7A73)
static const uint16_t COL_FG          = 0xEF5C; // Warm Paper Ink (#EFECE6)
static const uint16_t COL_ORANGE_SOFT = 0xD3A0; // Warm Amber-Orange (#D87400)
static const uint16_t COL_ORANGE      = 0xFB40; // Vibrant Orange (#FF6800)
static const uint16_t COL_ORANGE_HI   = 0xFD88; // Glowing Bright Orange (#FFB040)
static const uint16_t COL_ORANGE_DIM  = 0x5140; // Deep Ember Halo (#522800)
static const uint16_t COL_ALERT       = 0xC226; // Muted Terracotta Alert

static inline uint16_t lerp565(uint16_t c0, uint16_t c1, float t) {
  t = fmaxf(0.0f, fminf(1.0f, t));
  int r0 = (c0 >> 11) & 0x1F, g0 = (c0 >> 5) & 0x3F, b0 = c0 & 0x1F;
  int r1 = (c1 >> 11) & 0x1F, g1 = (c1 >> 5) & 0x3F, b1 = c1 & 0x1F;
  int r = (int)roundf(r0 + (r1 - r0) * t);
  int g = (int)roundf(g0 + (g1 - g0) * t);
  int b = (int)roundf(b0 + (b1 - b0) * t);
  return (uint16_t)((r << 11) | (g << 5) | b);
}

// Integer-safe 1-decimal formatter (bypasses newlib-nano missing %f support)
static void fmtTenths(float val, char* out, size_t n, const char* suffix = "") {
  int t10 = (int)roundf(val * 10.0f);
  snprintf(out, n, "%s%d.%d%s", (t10 < 0 ? "-" : ""), abs(t10) / 10, abs(t10) % 10, suffix);
}

static const char* wmoText(int code) {
  if (code == 0)  return "Clear Sky";
  if (code <= 3)  return "Partly Cloudy";
  if (code <= 48) return "Mist / Haze";
  if (code <= 67) return "Rain";
  if (code <= 82) return "Showers";
  if (code >= 95) return "Thunderstorm";
  return "Overcast";
}

static void drawPageDots(TFT_eSPI& tft, int activeIdx) {
  const int baseX = 204, y = 16;
  for (int i = 0; i < 3; i++) {
    int x = baseX + i * 11;
    if (i == activeIdx) tft.fillCircle(x, y, 3, COL_FG);
    else                tft.drawCircle(x, y, 2, COL_MUTED);
  }
}

static void drawBigDigits(TFT_eSPI& tft, const char* txt, int x, int y, uint16_t fg, uint16_t bg, bool centered = false) {
  tft.setTextColor(fg, bg);
  tft.setTextDatum(centered ? TC_DATUM : TL_DATUM);
#ifdef LOAD_FONT6
  tft.drawString(txt, x, y, 6);
#else
  tft.setTextSize(2);
  tft.drawString(txt, x, y, 4);
  tft.setTextSize(1);
#endif
  tft.setTextDatum(TL_DATUM);
}

static int bigDigitsWidth(TFT_eSPI& tft, const char* txt) {
#ifdef LOAD_FONT6
  return tft.textWidth(txt, 6);
#else
  return tft.textWidth(txt, 4) * 2;
#endif
}

void drawHeader(TFT_eSPI& tft, const char* label, int activeDot = -1, bool orangeAccent = false, bool showWifiDot = true) {
  tft.fillRect(6, 5, 228, 27, COL_BG);
  int x = 16;
  if (showWifiDot) {
    tft.fillCircle(20, 16, 3, (WiFi.status() == WL_CONNECTED) ? COL_ORANGE : COL_MUTED);
    x = 30;
  }
  tft.setTextFont(2);
  tft.setTextColor(orangeAccent ? COL_ORANGE_HI : COL_MUTED, COL_BG);
  tft.setCursor(x, 8);
  tft.print(label);
  if (activeDot >= 0) drawPageDots(tft, activeDot);
  tft.drawFastHLine(16, 31, 208, orangeAccent ? COL_ORANGE : COL_HAIR);
}

void drawIdleFooter(TFT_eSPI& tft, ScreenId screen) {
  tft.fillRect(8, 276, 224, 38, COL_BG);
  tft.drawFastHLine(16, 284, 208, COL_HAIR);
  tft.setTextDatum(TC_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(COL_MUTED, COL_BG);
  if (screen == SCREEN_WEATHER)   tft.drawString("Hold 1s: Talk  |  Tap: Face", 120, 293);
  else if (screen == SCREEN_FACE) tft.drawString("Hold 1s: Talk  |  Tap: Weather", 120, 293);
  else                            tft.drawString("Hold 1s: Talk  |  Tap: Face", 120, 293);
  tft.setTextDatum(TL_DATUM);
}

void playOrangeNearRipple(TFT_eSPI& tft, float score, int hitCount) {
  int pct = (int)roundf(score * 100.0f);
  float norm = fmaxf(0.0f, fminf(1.0f, (score - EI_HINT_MIN) / fmaxf(0.01f, EI_CONFIDENCE_MIN - EI_HINT_MIN)));
  int targetHalfW = 40 + (int)roundf(norm * 64.0f);

  for (int f = 1; f <= 7; f++) {
    float u = f / 7.0f;
    int hw  = (int)roundf(targetHalfW * u);
    int rip = (int)roundf(104.0f * u);
    uint16_t coreCol = lerp565(COL_ORANGE_DIM, COL_ORANGE_SOFT, 0.45f + 0.55f * u);
    uint16_t haloCol = lerp565(COL_BG, COL_ORANGE_DIM, 1.0f - 0.30f * u);

    tft.fillRect(12, 277, 216, 15, COL_BG);
    tft.drawFastHLine(120 - hw, 281, hw * 2, haloCol);
    tft.fillRect(120 - hw, 282, hw * 2, 4, coreCol);
    tft.drawFastHLine(120 - hw, 286, hw * 2, haloCol);

    uint16_t ripCol = lerp565(COL_ORANGE, COL_BG, u * 0.85f);
    if (rip > 6 && rip < 104) {
      tft.drawFastVLine(120 - rip, 279, 10, ripCol);
      tft.drawFastVLine(120 + rip, 279, 10, ripCol);
    }
    tft.drawFastHLine(120 - rip, 317, rip * 2, lerp565(COL_ORANGE_DIM, COL_BG, u * 0.6f));
    delay(18);
    yield();
  }

  tft.fillRect(12, 291, 216, 22, COL_BG);
  tft.setTextDatum(TC_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(COL_ORANGE_HI, COL_BG);
  char msg[40];
  snprintf(msg, sizeof(msg), "Buddy %d%% (%d/%d) - repeat!", pct, hitCount, EI_REPEAT_HITS_WAKE);
  tft.drawString(msg, 120, 293);
  tft.setTextDatum(TL_DATUM);
}

void drawGlowingOrangeFrame(TFT_eSPI& tft, float pulse) {
  uint16_t inner = lerp565(COL_ORANGE, COL_ORANGE_HI, pulse);
  uint16_t outer = lerp565(COL_ORANGE_DIM, COL_ORANGE, pulse);
  tft.drawRoundRect(0, 0, 240, 320, 12, outer);
  tft.drawRoundRect(1, 1, 238, 318, 12, inner);
  tft.drawRoundRect(2, 2, 236, 316, 11, inner);
  tft.drawRoundRect(3, 3, 234, 314, 11, outer);
  tft.drawRoundRect(4, 4, 232, 312, 10, COL_ORANGE_DIM);
}

void playWakeOrangeGlow(TFT_eSPI& tft, float score, bool fromTouch = false) {
  int pct = (int)roundf(score * 100.0f);

  for (int step = 0; step <= 8; step++) {
    float t = step / 8.0f;
    uint16_t col    = lerp565(COL_ORANGE_SOFT, COL_ORANGE_HI, t);
    uint16_t midCol = lerp565(COL_ORANGE_DIM,  COL_ORANGE,    t);
    int hw = 60 + (int)roundf(t * 48.0f);

    tft.drawFastHLine(120 - hw, 280, hw * 2, COL_ORANGE_DIM);
    tft.fillRect(120 - hw, 281, hw * 2, 5, col);
    tft.drawFastHLine(120 - hw, 286, hw * 2, COL_ORANGE_DIM);

    tft.drawRoundRect(0, 0, 240, 320, 12, midCol);
    tft.drawRoundRect(1, 1, 238, 318, 12, col);
    tft.drawRoundRect(2, 2, 236, 316, 11, col);
    tft.drawRoundRect(3, 3, 234, 314, 11, midCol);
    tft.drawRoundRect(4, 4, 232, 312, 10, COL_ORANGE_DIM);

    if (step == 0 || step == 8) {
      tft.fillRect(14, 291, 212, 22, COL_BG);
      tft.setTextDatum(TC_DATUM);
      tft.setTextFont(2);
      tft.setTextColor(col, COL_BG);
      char msg[36];
      if (fromTouch) snprintf(msg, sizeof(msg), "Release to speak...");
      else           snprintf(msg, sizeof(msg), step < 4 ? "Buddy %d%%" : "Listening... (%d%%)", pct);
      tft.drawString(msg, 120, 293);
      tft.setTextDatum(TL_DATUM);
    }
    delay(18);
    yield();
  }
}

void updateListeningOrangeGlow(TFT_eSPI& tft, float rmsNorm, float elapsedSec) {
  float pulse = 0.5f + 0.5f * sinf(elapsedSec * 7.0f);
  drawGlowingOrangeFrame(tft, fmaxf(pulse * 0.6f, rmsNorm));

  int hw = 26 + (int)roundf(fminf(1.0f, rmsNorm * 1.4f + pulse * 0.25f) * 78.0f);
  uint16_t core = lerp565(COL_ORANGE, COL_ORANGE_HI, rmsNorm);
  uint16_t halo = lerp565(COL_ORANGE_DIM, COL_ORANGE, rmsNorm * 0.7f);

  tft.fillRect(10, 278, 220, 13, COL_BG);
  tft.drawFastHLine(120 - hw, 280, hw * 2, halo);
  tft.fillRect(120 - hw, 281, hw * 2, 5, core);
  tft.drawFastHLine(120 - hw, 286, hw * 2, halo);

  static int lastHalf = -1;
  int halfSec = (int)(elapsedSec * 2.0f);
  if (halfSec != lastHalf) {
    lastHalf = halfSec;
    tft.fillRect(14, 291, 212, 22, COL_BG);
    tft.setTextDatum(TC_DATUM);
    tft.setTextFont(2);
    tft.setTextColor(COL_ORANGE_HI, COL_BG);
    char tBuf[12], msg[36];
    fmtTenths(elapsedSec, tBuf, sizeof(tBuf), "s");
    snprintf(msg, sizeof(msg), "Listening  %s / %ds", tBuf, REC_MAX_SECONDS);
    tft.drawString(msg, 120, 293);
    tft.setTextDatum(TL_DATUM);
  }
}

// Clean minimalist 7-bar glowing orange speaking equalizer at bottom of TFT
void updateSpeakingOrangeWave(TFT_eSPI& tft, float rmsNorm) {
  static const float WEIGHTS[7] = { 0.42f, 0.72f, 0.92f, 1.00f, 0.92f, 0.72f, 0.42f };
  static float phase = 0.0f;
  phase += 0.55f;

  tft.fillRect(36, 281, 168, 26, COL_BG);
  uint16_t col = lerp565(COL_ORANGE, COL_ORANGE_HI, rmsNorm);

  for (int i = 0; i < 7; i++) {
    float ripple = 0.75f + 0.25f * sinf(phase + i * 0.9f);
    int h = 4 + (int)roundf(rmsNorm * WEIGHTS[i] * ripple * 18.0f);
    if (h > 22) h = 22;
    int x = 66 + i * 16;
    int y = 294 - h / 2;
    tft.fillRoundRect(x, y, 8, h, 3, col);
  }
}

void drawBanner(TFT_eSPI& tft, const char* text, bool orangeAccent = false) {
  tft.fillRect(10, 200, 220, 74, COL_BG);
  tft.drawFastHLine(16, 202, 208, orangeAccent ? COL_ORANGE : COL_HAIR);
  tft.setTextFont(2);
  tft.setTextColor(COL_FG, COL_BG);
  tft.setTextWrap(true, true);
  tft.setCursor(16, 210);
  char buf[150];
  strlcpy(buf, text, sizeof(buf));
  tft.print(buf);
}

void drawFaceScreenChrome(TFT_eSPI& tft, const char* statusLabel, const char* bannerText, bool orangeGlow = false) {
  tft.fillScreen(COL_BG);
  if (orangeGlow) drawGlowingOrangeFrame(tft, 0.85f);
  drawHeader(tft, statusLabel, 0, orangeGlow, true);
  drawBanner(tft, bannerText, orangeGlow);
  if (!orangeGlow) drawIdleFooter(tft, SCREEN_FACE);
}

// ===================== SCREEN 2: WEATHER (°C) + CURRENT TIME =====================
void drawWeatherScreen(TFT_eSPI& tft, const WeatherData& w, const char* statusOverride = nullptr) {
  tft.fillScreen(COL_BG);
  drawHeader(tft, "Weather", 1, false, true);

  tft.setTextFont(2);
  tft.setTextColor(COL_MUTED, COL_BG);
  tft.setCursor(16, 38);
  tft.print("JAGAMOHAN NAGAR");

  time_t now = time(nullptr);
  if (now > 1700000000) {
    struct tm t;
    localtime_r(&now, &t);
    char hm[8];
    snprintf(hm, sizeof(hm), "%02d:%02d", t.tm_hour, t.tm_min);
    tft.setTextColor(COL_FG, COL_BG);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(hm, 224, 38);
    tft.setTextDatum(TL_DATUM);
  }

  if (!w.valid) {
    tft.setTextColor(COL_FG, COL_BG);
    tft.setCursor(16, 130);
    tft.print(statusOverride ? statusOverride : "Syncing weather...");
    drawIdleFooter(tft, SCREEN_WEATHER);
    return;
  }

  // Full temperature digits + crisp double-ring degree symbol + "C"
  char tempBuf[16];
  fmtTenths(w.temp_c, tempBuf, sizeof(tempBuf));
  drawBigDigits(tft, tempBuf, 16, 66, COL_FG, COL_BG, false);

  int degX = 16 + bigDigitsWidth(tft, tempBuf) + 10;
  tft.drawCircle(degX, 74, 5, COL_FG);
  tft.drawCircle(degX, 74, 4, COL_FG);
  tft.setTextColor(COL_FG, COL_BG);
  tft.drawString("C", degX + 10, 66, 4);

  tft.setTextFont(2);
  tft.setTextColor(COL_ORANGE, COL_BG);
  tft.setCursor(16, 122);
  tft.print(wmoText(w.wmo_code));

  tft.drawFastHLine(16, 148, 208, COL_HAIR);

  auto drawMetric = [&](int y, const char* key, const char* val) {
    tft.setTextFont(2);
    tft.setTextColor(COL_MUTED, COL_BG);
    tft.setCursor(16, y);
    tft.print(key);
    tft.setTextColor(COL_FG, COL_BG);
    tft.setTextDatum(TR_DATUM);
    tft.drawString(val, 224, y);
    tft.setTextDatum(TL_DATUM);
  };

  char humBuf[16], feelsBuf[16], windBuf[20];
  snprintf(humBuf, sizeof(humBuf), "%d %%", w.humidity);
  fmtTenths(w.feels_c, feelsBuf, sizeof(feelsBuf), " C");
  fmtTenths(w.wind_kmh, windBuf, sizeof(windBuf), " km/h");

  drawMetric(158, "Humidity",   humBuf);
  tft.drawFastHLine(16, 184, 208, COL_HAIR);
  drawMetric(194, "Feels like", feelsBuf);
  tft.drawFastHLine(16, 220, 208, COL_HAIR);
  drawMetric(230, "Wind",       windBuf);

  drawIdleFooter(tft, SCREEN_WEATHER);
}

// ===================== SCREEN 3: TIMER, REMINDER & ALARM =====================
void drawAlarmScreen(TFT_eSPI& tft, bool alarmArmed, uint32_t remainSec, const char* label, bool ringing) {
  tft.fillScreen(COL_BG);
  drawHeader(tft, "Timer & Alarm", 2, ringing, true);

  time_t now = time(nullptr);
  bool timeSynced = (now > 1700000000);
  struct tm t;
  localtime_r(&now, &t);

  char hmStr[10], secStr[8], dateStr[28];
  if (timeSynced) {
    snprintf(hmStr, sizeof(hmStr), "%02d:%02d", t.tm_hour, t.tm_min);
    snprintf(secStr, sizeof(secStr), ":%02d", t.tm_sec);
    strftime(dateStr, sizeof(dateStr), "%a, %d %b %Y", &t);
  } else {
    strcpy(hmStr, "--:--");
    strcpy(secStr, "");
    strcpy(dateStr, WiFi.status() == WL_CONNECTED ? "Syncing clock..." : "Wi-Fi offline");
  }

  int hw = bigDigitsWidth(tft, hmStr);
  int startX = (240 - hw - (timeSynced ? 24 : 0)) / 2;
  drawBigDigits(tft, hmStr, startX, 46, COL_FG, COL_BG, false);

  if (timeSynced) {
    tft.setTextFont(2);
    tft.setTextColor(COL_MUTED, COL_BG);
    tft.setCursor(startX + hw + 4, 74);
    tft.print(secStr);
  }

  tft.setTextDatum(TC_DATUM);
  tft.setTextFont(2);
  tft.setTextColor(COL_MUTED, COL_BG);
  tft.drawString(dateStr, 120, 102);
  tft.drawFastHLine(16, 128, 208, COL_HAIR);

  if (ringing) {
    tft.fillRoundRect(16, 142, 208, 120, 12, COL_ALERT);
    tft.setTextColor(COL_FG, COL_ALERT);
    tft.setTextFont(4);
    tft.drawString("TIME UP", 120, 164);
    tft.setTextFont(2);
    tft.drawString(label, 120, 202);
    tft.drawString("Tap to stop", 120, 232);
  } else if (alarmArmed) {
    uint32_t hh = remainSec / 3600;
    uint32_t mm = (remainSec % 3600) / 60;
    uint32_t ss = remainSec % 60;
    char rem[16];
    if (hh > 0) snprintf(rem, sizeof(rem), "%lu:%02lu:%02lu", (unsigned long)hh, (unsigned long)mm, (unsigned long)ss);
    else        snprintf(rem, sizeof(rem), "%02lu:%02lu", (unsigned long)mm, (unsigned long)ss);

    tft.setTextFont(2);
    tft.setTextColor(COL_MUTED, COL_BG);
    tft.drawString("ACTIVE REMINDER", 120, 142);

    drawBigDigits(tft, rem, 120, 170, COL_ORANGE, COL_BG, true);

    tft.setTextDatum(TC_DATUM);
    tft.setTextFont(2);
    tft.setTextColor(COL_FG, COL_BG);
    tft.drawString(label, 120, 236);
  } else {
    tft.setTextFont(2);
    tft.setTextColor(COL_MUTED, COL_BG);
    tft.drawString("No active timer or alarm", 120, 178);
    tft.drawString("Hold 1s -> \"Set a timer\"", 120, 206);
  }
  tft.setTextDatum(TL_DATUM);
  drawIdleFooter(tft, SCREEN_ALARM);
}

} // namespace ScreensUI
