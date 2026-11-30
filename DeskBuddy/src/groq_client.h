#pragma once
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <sys/time.h>
#include <time.h>
#include "config.h"
#include "audio_io.h"
#include "face_engine.h"

namespace GroqClient {

using AbortFn     = bool (*)();
using SpeakTickFn = void (*)(float level, float dt);

static void syncClockFromHttpDate(const String& hdrLine) {
  if (time(nullptr) > 1700000000) return;
  int comma = hdrLine.indexOf(',');
  if (comma < 0) return;
  const char* p = hdrLine.c_str() + comma + 1;
  while (*p == ' ') p++;

  int day = 0, year = 0, hh = 0, mm = 0, ss = 0;
  char monStr[4] = {0};
  if (sscanf(p, "%d %3s %d %d:%d:%d", &day, monStr, &year, &hh, &mm, &ss) != 6) return;

  static const char* MONS = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char* mp = strstr(MONS, monStr);
  if (!mp) return;
  int mon = (int)((mp - MONS) / 3) + 1;

  int y = year - (mon <= 2);
  int era = (y >= 0 ? y : y - 399) / 400;
  unsigned yoe = (unsigned)(y - era * 400);
  unsigned doy = (153 * (mon + (mon > 2 ? -3 : 9)) + 2) / 5 + (unsigned)day - 1;
  unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = (int64_t)era * 146097 + (int64_t)doe - 719468;
  time_t epoch = (time_t)(days * 86400LL + hh * 3600 + mm * 60 + ss);

  if (epoch > 1700000000) {
    struct timeval tv = { epoch, 0 };
    settimeofday(&tv, nullptr);
    Serial.printf("[CLOCK] Synced via HTTP Date (epoch=%ld)\n", (long)epoch);
  }
}

struct HttpRespInfo {
  int  statusCode = 0;
  bool isChunked  = false;
  bool ok         = false;
  bool aborted    = false;
};

static HttpRespInfo readHttpHeaders(WiFiClient& c, uint32_t timeoutMs = 25000, AbortFn shouldAbort = nullptr) {
  HttpRespInfo info;
  uint32_t t0 = millis();
  bool firstLine = true;

  while ((c.connected() || c.available()) && millis() - t0 < timeoutMs) {
    if (shouldAbort && shouldAbort()) { info.aborted = true; return info; }
    if (!c.available()) { delay(5); yield(); continue; }
    String line = c.readStringUntil('\n');
    line.trim();

    if (firstLine) {
      firstLine = false;
      int sp = line.indexOf(' ');
      if (sp > 0) info.statusCode = line.substring(sp + 1).toInt();
      continue;
    }
    if (line.length() == 0) {
      info.ok = (info.statusCode >= 200 && info.statusCode < 300);
      return info;
    }
    if (line.startsWith("Date:") || line.startsWith("date:")) {
      syncClockFromHttpDate(line);
    }
    String lower = line;
    lower.toLowerCase();
    if (lower.startsWith("transfer-encoding:") && lower.indexOf("chunked") >= 0) {
      info.isChunked = true;
    }
  }
  return info;
}

class HttpBodyStream : public Stream {
public:
  HttpBodyStream(WiFiClient& c, bool chunked, AbortFn shouldAbort = nullptr)
    : _c(c), _chunked(chunked), _shouldAbort(shouldAbort) {}

  int available() override {
    if (_hasPeek) return 1;
    if (_eof) return 0;
    return _c.available();
  }

  int peek() override {
    if (!_hasPeek) {
      int b = read();
      if (b < 0) return -1;
      _peekByte = (uint8_t)b;
      _hasPeek = true;
    }
    return _peekByte;
  }

  int read() override {
    if (_shouldAbort && _shouldAbort()) { _eof = true; return -1; }
    if (_hasPeek) { _hasPeek = false; return _peekByte; }
    if (_eof) return -1;
    if (!_chunked) {
      int b = rawRead();
      if (b < 0) _eof = true;
      return b;
    }
    if (_chunkLeft == 0 && !nextChunk()) return -1;
    int b = rawRead();
    if (b < 0) { _eof = true; return -1; }
    _chunkLeft--;
    return b;
  }

  // Non-virtual fast burst read (no override keyword for ArduinoCore-API compatibility)
  size_t readBytes(char* buf, size_t len) {
    size_t got = 0;
    while (got < len) {
      if (_shouldAbort && _shouldAbort()) { _eof = true; break; }
      if (_hasPeek) { buf[got++] = (char)_peekByte; _hasPeek = false; continue; }
      if (_eof) break;

      if (!_chunked) {
        int avail = _c.available();
        if (avail > 0) {
          size_t take = (size_t)avail;
          if (take > len - got) take = len - got;
          int r = _c.read((uint8_t*)(buf + got), take);
          if (r > 0) { got += (size_t)r; continue; }
        }
        int b = rawRead();
        if (b < 0) { _eof = true; break; }
        buf[got++] = (char)b;
      } else {
        if (_chunkLeft == 0 && !nextChunk()) break;
        int avail = _c.available();
        if (avail > 0) {
          size_t take = (size_t)avail;
          if (take > len - got) take = len - got;
          if (take > _chunkLeft) take = _chunkLeft;
          int r = _c.read((uint8_t*)(buf + got), take);
          if (r > 0) { got += (size_t)r; _chunkLeft -= (size_t)r; continue; }
        }
        int b = rawRead();
        if (b < 0) { _eof = true; break; }
        buf[got++] = (char)b;
        _chunkLeft--;
      }
    }
    return got;
  }

  size_t write(uint8_t) override { return 0; }

private:
  WiFiClient& _c;
  bool     _chunked     = false;
  AbortFn  _shouldAbort = nullptr;
  bool     _eof         = false;
  bool     _seenChunk   = false;
  bool     _hasPeek     = false;
  uint8_t  _peekByte    = 0;
  size_t   _chunkLeft   = 0;

  int rawRead(uint32_t timeoutMs = 12000) {
    uint32_t t0 = millis();
    while (millis() - t0 < timeoutMs) {
      if (_shouldAbort && _shouldAbort()) return -1;
      if (_c.available()) return _c.read();
      if (!_c.connected()) return -1;
      delay(2);
      yield();
    }
    return -1;
  }

  bool nextChunk() {
    if (_seenChunk) {
      int b = rawRead();
      if (b == '\r') rawRead();
    }
    char line[24];
    size_t idx = 0;
    while (true) {
      int b = rawRead();
      if (b < 0) { _eof = true; return false; }
      if (b == '\n') {
        if (idx == 0) continue;
        break;
      }
      if (b != '\r' && idx < sizeof(line) - 1) line[idx++] = (char)b;
    }
    line[idx] = '\0';
    _chunkLeft = (size_t)strtoul(line, nullptr, 16);
    _seenChunk = true;
    if (_chunkLeft == 0) { _eof = true; return false; }
    return true;
  }
};

static void sanitizeEnglishText(const char* in, char* out, size_t outLen) {
  if (!in || outLen < 2) { if (outLen > 0) out[0] = '\0'; return; }
  size_t o = 0;
  bool lastSpace = true;

  for (size_t i = 0; in[i] != '\0' && o + 4 < outLen; ) {
    uint8_t c = (uint8_t)in[i];
    if (c == 0xE2 && (uint8_t)in[i + 1] == 0x82 && (uint8_t)in[i + 2] == 0xB9) {
      out[o++] = 'R'; out[o++] = 's'; out[o++] = ' ';
      lastSpace = true;
      i += 3;
      continue;
    }
    if (c == 0xE2 && (uint8_t)in[i + 1] == 0x80 && in[i + 2] != '\0') {
      uint8_t c2 = (uint8_t)in[i + 2];
      if (c2 == 0x98 || c2 == 0x99)      { out[o++] = '\''; lastSpace = false; }
      else if (c2 == 0x9C || c2 == 0x9D) { out[o++] = '"';  lastSpace = false; }
      else if (c2 == 0x93 || c2 == 0x94) { out[o++] = '-';  lastSpace = false; }
      i += 3;
      continue;
    }
    if (c >= 0x80) {
      if ((c & 0xE0) == 0xC0)      i += 2;
      else if ((c & 0xF0) == 0xE0) i += 3;
      else if ((c & 0xF8) == 0xF0) i += 4;
      else                         i += 1;
      continue;
    }
    if (c == '*' || c == '_' || c == '#' || c == '`' || c == '[' || c == ']') {
      i++;
      continue;
    }
    if (c == '\n' || c == '\r' || c == '\t' || c == ' ') {
      if (!lastSpace) { out[o++] = ' '; lastSpace = true; }
      i++;
      continue;
    }
    if (c >= 32 && c <= 126) {
      out[o++] = (char)c;
      lastSpace = false;
    }
    i++;
  }
  while (o > 0 && out[o - 1] == ' ') o--;
  out[o] = '\0';
}

static bool extractJsonObject(const char* src, char* dst, size_t dstLen) {
  if (!src || dstLen < 4) return false;
  const char* start = strchr(src, '{');
  if (!start) return false;
  int depth = 0;
  bool inStr = false, esc = false;
  const char* end = nullptr;
  for (const char* p = start; *p; p++) {
    char c = *p;
    if (inStr) {
      if (esc) esc = false;
      else if (c == '\\') esc = true;
      else if (c == '"') inStr = false;
    } else {
      if (c == '"') inStr = true;
      else if (c == '{') depth++;
      else if (c == '}') {
        if (--depth == 0) { end = p; break; }
      }
    }
  }
  if (!end) return false;
  size_t len = (size_t)(end - start + 1);
  if (len >= dstLen) len = dstLen - 1;
  memcpy(dst, start, len);
  dst[len] = '\0';
  return true;
}

static void buildWavHeader(uint8_t hdr[44], uint32_t sampleRate, uint32_t dataBytes) {
  uint32_t fileSize = dataBytes + 36;
  uint32_t byteRate = sampleRate * 2;
  memcpy(hdr + 0,  "RIFF", 4); memcpy(hdr + 4,  &fileSize, 4);
  memcpy(hdr + 8,  "WAVE", 4); memcpy(hdr + 12, "fmt ", 4);
  uint32_t fmtSz = 16; uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
  memcpy(hdr + 16, &fmtSz, 4); memcpy(hdr + 20, &pcm, 2); memcpy(hdr + 22, &ch, 2);
  memcpy(hdr + 24, &sampleRate, 4); memcpy(hdr + 28, &byteRate, 4);
  memcpy(hdr + 32, &align, 2); memcpy(hdr + 34, &bits, 2);
  memcpy(hdr + 36, "data", 4); memcpy(hdr + 40, &dataBytes, 4);
}

static Emotion parseEmotion(const char* s) {
  if (!s) return EMO_CALM;
  if (strcmp(s, "happy")      == 0) return EMO_HAPPY;
  if (strcmp(s, "listening")  == 0) return EMO_LISTENING;
  if (strcmp(s, "thinking")   == 0) return EMO_THINKING;
  if (strcmp(s, "empathetic") == 0) return EMO_EMPATHETIC;
  if (strcmp(s, "curious")    == 0) return EMO_CURIOUS;
  if (strcmp(s, "sleepy")     == 0) return EMO_SLEEPY;
  return EMO_CALM;
}

static ScreenId parseScreen(const char* s) {
  if (!s) return SCREEN_FACE;
  if (strcmp(s, "weather") == 0) return SCREEN_WEATHER;
  if (strcmp(s, "alarm")   == 0) return SCREEN_ALARM;
  return SCREEN_FACE;
}

static void dumpErrorBody(HttpBodyStream& body, const char* tag, char* captureOut = nullptr, size_t capLen = 0) {
  char errBuf[320];
  size_t n = body.readBytes(errBuf, sizeof(errBuf) - 1);
  errBuf[n] = '\0';
  Serial.printf("[%s] Error body: %s\n", tag, errBuf);
  if (captureOut && capLen > 0) strlcpy(captureOut, errBuf, capLen);
}

// ===================== 1. FAST HTTP WEATHER + CLOCK SEED (PORT 80) =====================
bool fetchWeather(WeatherData& w) {
  if (WiFi.status() != WL_CONNECTED) return false;

  WiFiClient client;
  client.setTimeout(8000);
  if (!client.connect("api.open-meteo.com", 80)) {
    Serial.println("[WEATHER] TCP connect failed");
    return false;
  }

  client.printf("GET /v1/forecast?latitude=%s&longitude=%s"
                "&current=temperature_2m,relative_humidity_2m,apparent_temperature,weather_code,wind_speed_10m HTTP/1.1\r\n"
                "Host: api.open-meteo.com\r\n"
                "Accept-Encoding: identity\r\n"
                "Connection: close\r\n\r\n", LOC_LAT, LOC_LON);

  HttpRespInfo hdr = readHttpHeaders(client, 10000);
  if (!hdr.ok) {
    Serial.printf("[WEATHER] HTTP status=%d\n", hdr.statusCode);
    client.stop();
    return false;
  }

  HttpBodyStream body(client, hdr.isChunked);
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body);
  client.stop();
  if (err) {
    Serial.printf("[WEATHER] JSON err: %s\n", err.c_str());
    return false;
  }

  w.temp_c     = doc["current"]["temperature_2m"]       | 0.0f;
  w.feels_c    = doc["current"]["apparent_temperature"] | 0.0f;
  w.humidity   = doc["current"]["relative_humidity_2m"] | 0;
  w.wind_kmh   = doc["current"]["wind_speed_10m"]       | 0.0f;
  w.wmo_code   = doc["current"]["weather_code"]         | 0;
  w.valid      = true;
  w.updated_ms = millis();
  int t10 = (int)roundf(w.temp_c * 10.0f);
  Serial.printf("[WEATHER] OK: %d.%d C, %d%% RH, code=%d\n", t10 / 10, abs(t10) % 10, w.humidity, w.wmo_code);
  return true;
}

// ===================== 2. GROQ STT (STRICTLY ENGLISH: language=en) =====================
bool transcribeUlaw(const uint8_t* ulawBuf, size_t numSamples, char* outText, size_t outLen,
                    char* errMsg, size_t errLen, AbortFn shouldAbort = nullptr) {
  outText[0] = '\0';
  if (strcmp(GROQ_API_KEY, "gsk_PASTE_YOUR_GROQ_KEY_HERE") == 0 || strlen(GROQ_API_KEY) < 20) {
    strlcpy(errMsg, "Set GROQ_API_KEY", errLen);
    return false;
  }
  if (!ulawBuf || numSamples == 0 || WiFi.status() != WL_CONNECTED) {
    strlcpy(errMsg, "No audio/Wi-Fi", errLen);
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(8192, 1024);
  client.setTimeout(22000);
  if (!client.connect("api.groq.com", 443)) {
    Serial.printf("[STT] TLS connect failed (free=%lu)\n", (unsigned long)rp2040.getFreeHeap());
    strlcpy(errMsg, "STT TLS failed", errLen);
    return false;
  }

  const char* boundary = "----DeskBuddyGroqBoundary9X4K2";
  String head;
  head.reserve(380);
  head += "--"; head += boundary; head += "\r\n";
  head += "Content-Disposition: form-data; name=\"model\"\r\n\r\n";
  head += GROQ_STT_MODEL; head += "\r\n";
  head += "--"; head += boundary; head += "\r\n";
  head += "Content-Disposition: form-data; name=\"language\"\r\n\r\nen\r\n";
  head += "--"; head += boundary; head += "\r\n";
  head += "Content-Disposition: form-data; name=\"response_format\"\r\n\r\njson\r\n";
  head += "--"; head += boundary; head += "\r\n";
  head += "Content-Disposition: form-data; name=\"file\"; filename=\"audio.wav\"\r\n";
  head += "Content-Type: audio/wav\r\n\r\n";

  String tail = "\r\n--";
  tail += boundary;
  tail += "--\r\n";

  uint32_t pcmBytes = (uint32_t)numSamples * 2;
  uint32_t totalLen = head.length() + 44 + pcmBytes + tail.length();

  client.printf("POST /openai/v1/audio/transcriptions HTTP/1.1\r\n"
                "Host: api.groq.com\r\n"
                "Authorization: Bearer %s\r\n"
                "Content-Type: multipart/form-data; boundary=%s\r\n"
                "Accept-Encoding: identity\r\n"
                "Content-Length: %lu\r\n"
                "Connection: close\r\n\r\n",
                GROQ_API_KEY, boundary, (unsigned long)totalLen);

  client.print(head);

  uint8_t wavHdr[44];
  buildWavHeader(wavHdr, REC_SAMPLE_RATE, pcmBytes);
  client.write(wavHdr, 44);

  int16_t pcmChunk[256];
  size_t pos = 0;
  while (pos < numSamples) {
    if (shouldAbort && shouldAbort()) { client.stop(); return false; }
    size_t n = (numSamples - pos > 256) ? 256 : (numSamples - pos);
    for (size_t i = 0; i < n; i++) {
      pcmChunk[i] = AudioIO::ulawToLinear(ulawBuf[pos + i]);
    }
    client.write((const uint8_t*)pcmChunk, n * 2);
    pos += n;
    yield();
  }
  client.print(tail);

  HttpRespInfo hdr = readHttpHeaders(client, 22000, shouldAbort);
  if (hdr.aborted) { client.stop(); return false; }
  HttpBodyStream body(client, hdr.isChunked, shouldAbort);
  if (!hdr.ok) {
    Serial.printf("[STT] HTTP %d\n", hdr.statusCode);
    dumpErrorBody(body, "STT");
    client.stop();
    snprintf(errMsg, errLen, "STT HTTP %d", hdr.statusCode);
    return false;
  }

  JsonDocument filter;
  filter["text"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
  client.stop();
  if (shouldAbort && shouldAbort()) return false;
  if (err) {
    snprintf(errMsg, errLen, "STT JSON err");
    return false;
  }

  const char* txt = doc["text"] | "";
  sanitizeEnglishText(txt, outText, outLen);
  Serial.printf("[STT] Transcript (en): \"%s\"\n", outText);
  if (outText[0] == '\0') {
    strlcpy(errMsg, "No speech heard", errLen);
    return false;
  }
  return true;
}

// ===================== 3. GROQ GPT-OSS-120B (AGENT + HUMAN SHORT + JAGAMOHAN NAGAR + TEAM SPASS) =====================
static String buildSystemPrompt(const char* isoTime) {
  String p;
  p.reserve(980);
  p += "You are Buddy, a friendly, sharp personal desk agent. ";
  p += "IDENTITY: If asked who you are, what you are, or who built/developed you, answer naturally: \"I am a helpful robo at your service, developed by Team Spass.\" ";
  p += "DEFAULT LOCATION: If the user does not explicitly mention an area or city, always use Jagamohan Nagar, Bhubaneswar, Odisha, India (and Indian INR Rs prices / local context). ";
  p += "Current IST time: "; p += isoTime; p += ". ";
  p += "STRICT LANGUAGE: Reply strictly in plain natural English (ASCII only). Never output Hindi, Odia, Devanagari, Hinglish, markdown, bullets, brackets, or emojis. Write 'Rs' instead of the rupee symbol. ";
  p += "STYLE: Act like a helpful, concise human friend — short, direct, and essential info only. Never verbose, never lecture, no filler or unnecessary intros. ";
  p += "Use browser_search for live news, current prices, top phones, local places, weather, or recent facts. ";
  p += "Keep response.text strictly under 185 characters (normal Q&A <= 20 words; lists like top 5 phones under 50k: just the model names and approx Rs prices). ";
  p += "Output ONLY one raw JSON object (no code fences): ";
  p += "{\"input\":\"query\",\"response\":{\"text\":\"short natural English answer under 185 chars\"},";
  p += "\"emoji\":\"calm|happy|listening|thinking|empathetic|curious|sleepy\",";
  p += "\"target_screen\":\"face|weather|alarm\",\"alarm_seconds\":0,";
  p += "\"reminder_label\":\"Timer\",\"send_esp32\":{\"enabled\":false,\"toggle_led1\":false,\"toggle_led2\":false}}.";
  return p;
}

static bool parseReplyPayload(const char* rawText, const char* transcript, DeskBuddyReply& out) {
  if (!rawText || rawText[0] == '\0') return false;
  strlcpy(out.input_transcript, transcript, sizeof(out.input_transcript));

  char cleanJson[640];
  if (extractJsonObject(rawText, cleanJson, sizeof(cleanJson))) {
    JsonDocument inner;
    if (!deserializeJson(inner, cleanJson)) {
      const char* ans = inner["response"]["text"] | inner["response"] | "";
      sanitizeEnglishText(ans, out.response_text, sizeof(out.response_text));
      out.emoji         = parseEmotion(inner["emoji"] | "happy");
      out.target_screen = parseScreen(inner["target_screen"] | "face");
      out.alarm_seconds = inner["alarm_seconds"] | 0;
      strlcpy(out.reminder_label,   inner["reminder_label"] | "Timer", sizeof(out.reminder_label));
      out.esp32.enabled     = inner["send_esp32"]["enabled"] | false;
      out.esp32.toggle_led1 = inner["send_esp32"]["toggle_led1"] | false;
      out.esp32.toggle_led2 = inner["send_esp32"]["toggle_led2"] | false;
      out.ok = (out.response_text[0] != '\0');
    }
  }
  if (!out.ok) {
    sanitizeEnglishText(rawText, out.response_text, sizeof(out.response_text));
    out.emoji = EMO_CALM;
    out.target_screen = SCREEN_FACE;
    out.ok = (out.response_text[0] != '\0');
  }
  return out.ok;
}

static int callGroqChatOnce(const char* transcript, const char* isoTime, bool useSearch,
                            DeskBuddyReply& out, AbortFn shouldAbort = nullptr) {
  WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(16384, 1024);
  client.setTimeout(28000);
  if (!client.connect("api.groq.com", 443)) {
    strlcpy(out.error_msg, "Chat TLS failed", sizeof(out.error_msg));
    return -1;
  }

  JsonDocument req;
  req["model"] = GROQ_CHAT_MODEL;
  req["messages"][0]["role"]    = "system";
  req["messages"][0]["content"] = buildSystemPrompt(isoTime);
  req["messages"][1]["role"]    = "user";
  req["messages"][1]["content"] = transcript;
  req["temperature"]            = 0.25;
  if (useSearch) {
    req["tools"][0]["type"] = "browser_search";
    req["tool_choice"]      = "auto";
  } else {
    req["response_format"]["type"] = "json_object";
  }

  String reqBody;
  serializeJson(req, reqBody);

  client.printf("POST /openai/v1/chat/completions HTTP/1.1\r\n"
                "Host: api.groq.com\r\n"
                "Authorization: Bearer %s\r\n"
                "Content-Type: application/json\r\n"
                "Accept-Encoding: identity\r\n"
                "Content-Length: %u\r\n"
                "Connection: close\r\n\r\n",
                GROQ_API_KEY, (unsigned)reqBody.length());
  client.print(reqBody);

  HttpRespInfo hdr = readHttpHeaders(client, 28000, shouldAbort);
  if (hdr.aborted) { client.stop(); return -9; }
  HttpBodyStream body(client, hdr.isChunked, shouldAbort);
  if (!hdr.ok) {
    Serial.printf("[GROQ] HTTP %d (search=%d)\n", hdr.statusCode, useSearch ? 1 : 0);
    dumpErrorBody(body, "GROQ");
    client.stop();
    snprintf(out.error_msg, sizeof(out.error_msg), "Groq HTTP %d", hdr.statusCode);
    return hdr.statusCode;
  }

  JsonDocument filter;
  filter["choices"][0]["message"]["content"] = true;
  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
  client.stop();
  if (shouldAbort && shouldAbort()) return -9;
  if (err) {
    Serial.printf("[GROQ] JSON err: %s\n", err.c_str());
    strlcpy(out.error_msg, "Groq JSON err", sizeof(out.error_msg));
    return -2;
  }

  const char* rawText = doc["choices"][0]["message"]["content"] | "";
  if (!parseReplyPayload(rawText, transcript, out)) {
    strlcpy(out.error_msg, "Empty Groq reply", sizeof(out.error_msg));
    return -3;
  }
  Serial.printf("[GROQ] OK (search=%d) | A: %s\n", useSearch ? 1 : 0, out.response_text);
  return 200;
}

DeskBuddyReply askGroqWithText(const char* transcript, const char* isoTime, AbortFn shouldAbort = nullptr) {
  DeskBuddyReply out;
  if (strcmp(GROQ_API_KEY, "gsk_PASTE_YOUR_GROQ_KEY_HERE") == 0 || strlen(GROQ_API_KEY) < 20) {
    strlcpy(out.error_msg, "Set GROQ_API_KEY", sizeof(out.error_msg));
    return out;
  }
#if ENABLE_WEB_SEARCH
  int code = callGroqChatOnce(transcript, isoTime, true, out, shouldAbort);
  if (out.ok || code == -9) return out;
  if (code == 400 || code == 403 || code == 422 || code == 429) {
    Serial.println("[GROQ] browser_search failed -> retrying standard chat");
    callGroqChatOnce(transcript, isoTime, false, out, shouldAbort);
  }
#else
  callGroqChatOnce(transcript, isoTime, false, out, shouldAbort);
#endif
  return out;
}

// ===================== 4. STREAMING GROQ ORPHEUS WAV TTS (VBUS-SAFE LIMITED + LIVE ANIM) =====================
static bool readExact(HttpBodyStream& s, uint8_t* buf, size_t n) {
  return s.readBytes((char*)buf, n) == n;
}

static bool speakOneChunkOrpheus(const char* chunk, char* errOut, size_t errLen,
                                 SpeakTickFn onSpeakTick, AbortFn shouldAbort) {
  WiFiClientSecure client;
  client.setInsecure();
  client.setBufferSizes(16384, 1024);
  client.setTimeout(22000);
  if (!client.connect("api.groq.com", 443)) {
    Serial.printf("[TTS] TLS connect failed (free=%lu)\n", (unsigned long)rp2040.getFreeHeap());
    strlcpy(errOut, "TTS TLS failed", errLen);
    return false;
  }

  JsonDocument req;
  req["model"]           = GROQ_TTS_MODEL;
  req["input"]           = chunk;
  req["voice"]           = GROQ_TTS_VOICE;
  req["response_format"] = "wav";

  String reqBody;
  serializeJson(req, reqBody);

  client.printf("POST /openai/v1/audio/speech HTTP/1.1\r\n"
                "Host: api.groq.com\r\n"
                "Authorization: Bearer %s\r\n"
                "Content-Type: application/json\r\n"
                "Accept-Encoding: identity\r\n"
                "Content-Length: %u\r\n"
                "Connection: close\r\n\r\n",
                GROQ_API_KEY, (unsigned)reqBody.length());
  client.print(reqBody);

  HttpRespInfo hdr = readHttpHeaders(client, 22000, shouldAbort);
  if (hdr.aborted) { client.stop(); return false; }
  HttpBodyStream body(client, hdr.isChunked, shouldAbort);
  if (!hdr.ok) {
    Serial.printf("[TTS] HTTP %d\n", hdr.statusCode);
    char rawErr[180] = {0};
    dumpErrorBody(body, "TTS", rawErr, sizeof(rawErr));
    client.stop();
    if (strstr(rawErr, "terms") != nullptr) strlcpy(errOut, "Accept Orpheus terms", errLen);
    else snprintf(errOut, errLen, "TTS HTTP %d", hdr.statusCode);
    return false;
  }

  uint8_t riff[12];
  if (!readExact(body, riff, 12) || memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
    Serial.println("[TTS] Invalid WAV header");
    strlcpy(errOut, "TTS invalid WAV", errLen);
    client.stop();
    return false;
  }

  uint16_t numCh      = 1;
  uint32_t sampleRate = TTS_SAMPLE_RATE;
  bool     foundData  = false;

  while (!foundData) {
    uint8_t chHdr[8];
    if (!readExact(body, chHdr, 8)) break;
    uint32_t chSize = (uint32_t)chHdr[4] | ((uint32_t)chHdr[5] << 8) |
                      ((uint32_t)chHdr[6] << 16) | ((uint32_t)chHdr[7] << 24);

    if (memcmp(chHdr, "fmt ", 4) == 0 && chSize >= 16) {
      uint8_t fmt[16];
      if (!readExact(body, fmt, 16)) break;
      numCh      = (uint16_t)fmt[2] | ((uint16_t)fmt[3] << 8);
      sampleRate = (uint32_t)fmt[4] | ((uint32_t)fmt[5] << 8) |
                   ((uint32_t)fmt[6] << 16) | ((uint32_t)fmt[7] << 24);
      for (uint32_t k = 16; k < chSize; k++) { if (body.read() < 0) break; }
    } else if (memcmp(chHdr, "data", 4) == 0) {
      foundData = true;
    } else {
      uint32_t skip = chSize + (chSize & 1);
      for (uint32_t k = 0; k < skip; k++) { if (body.read() < 0) break; }
    }
  }

  if (!foundData) {
    strlcpy(errOut, "TTS no data chunk", errLen);
    client.stop();
    return false;
  }
  if (sampleRate < 8000 || sampleRate > 48000) sampleRate = TTS_SAMPLE_RATE;
  Serial.printf("[TTS] Streaming WAV: %lu Hz, %u ch\n", (unsigned long)sampleRate, (unsigned)numCh);

  if (!AudioIO::startSpeaker(sampleRate)) {
    strlcpy(errOut, "I2S speaker init fail", errLen);
    client.stop();
    return false;
  }

  uint8_t  netBuf[512];
  uint8_t  carryByte  = 0;
  bool     hasCarry   = false;
  int16_t  leftSamp   = 0;
  bool     hasLeft    = false;
  uint32_t bytePos    = 0;
  uint32_t sampleCnt  = 0;
  uint64_t rmsAcc     = 0;
  uint32_t lastAnimMs = millis();
  uint32_t animStep   = sampleRate / 16; // ~16 FPS smooth sync with zero audio stutter

  auto pushByte = [&](uint8_t b) {
    if (!hasCarry) { carryByte = b; hasCarry = true; return; }
    int16_t samp = (int16_t)((uint16_t)carryByte | ((uint16_t)b << 8));
    hasCarry = false;
    bytePos += 2;

    if (numCh == 1) {
      int16_t safe = AudioIO::applySafeLimit(samp);
      AudioIO::i2sOut.write16(safe, safe);
      rmsAcc += (int32_t)samp * (int32_t)samp; // Full-range RMS drives lively mouth
      sampleCnt++;
    } else {
      if (!hasLeft) { leftSamp = samp; hasLeft = true; return; }
      AudioIO::i2sOut.write16(AudioIO::applySafeLimit(leftSamp), AudioIO::applySafeLimit(samp));
      hasLeft = false;
      rmsAcc += (int32_t)leftSamp * (int32_t)leftSamp;
      sampleCnt++;
    }

    if (bytePos >= 4096 && sampleCnt >= animStep) {
      float rawRms = sqrtf((float)rmsAcc / sampleCnt);
      float norm   = fminf(1.0f, rawRms / 4200.0f);
      float shaped = (norm > 0.04f) ? powf(norm, 0.72f) : 0.0f;
      uint32_t now = millis();
      float dt = fminf(0.065f, (now - lastAnimMs) * 0.001f);
      lastAnimMs = now;
      if (onSpeakTick) onSpeakTick(shaped, dt);
      sampleCnt = 0; rmsAcc = 0;
      yield();
    }
  };

  while (true) {
    if (shouldAbort && shouldAbort()) break;
    size_t got = body.readBytes((char*)netBuf, sizeof(netBuf));
    if (got == 0) break;
    for (size_t i = 0; i < got; i++) pushByte(netBuf[i]);
    yield();
  }

  if (onSpeakTick) onSpeakTick(0.0f, 0.03f);
  if (shouldAbort && shouldAbort()) AudioIO::stopSpeaker();
  else                              AudioIO::drainAndStopSpeaker();
  client.stop();
  Serial.printf("[TTS] Chunk done (%lu bytes)\n", (unsigned long)bytePos);
  if (bytePos == 0) { strlcpy(errOut, "TTS empty audio", errLen); return false; }
  return true;
}

bool speakWithGroqTTS(const char* text, char* errOut, size_t errLen,
                      SpeakTickFn onSpeakTick = nullptr, AbortFn shouldAbort = nullptr) {
  if (errOut && errLen > 0) errOut[0] = '\0';
  if (!text || text[0] == '\0' || WiFi.status() != WL_CONNECTED) {
    strlcpy(errOut, "No text/Wi-Fi", errLen);
    return false;
  }

  char clean[320];
  sanitizeEnglishText(text, clean, sizeof(clean));
  if (clean[0] == '\0') { strlcpy(errOut, "Empty ASCII text", errLen); return false; }

  const size_t MAX_CHUNK = 195;
  const char* p = clean;
  bool anyOk = false;

  while (*p) {
    while (*p == ' ' || *p == '\n') p++;
    if (!*p) break;
    if (shouldAbort && shouldAbort()) break;

    size_t rem = strlen(p);
    size_t take = rem;
    if (take > MAX_CHUNK) {
      take = MAX_CHUNK;
      size_t split = 0;
      for (size_t i = take; i > 60; i--) {
        if (p[i - 1] == '.' || p[i - 1] == '!' || p[i - 1] == '?') { split = i; break; }
      }
      if (split == 0) {
        for (size_t i = take; i > 40; i--) {
          if (p[i - 1] == ' ') { split = i; break; }
        }
      }
      if (split > 0) take = split;
    }

    char buf[200];
    memcpy(buf, p, take);
    buf[take] = '\0';
    if (speakOneChunkOrpheus(buf, errOut, errLen, onSpeakTick, shouldAbort)) anyOk = true;
    else break;
    p += take;
  }
  return anyOk;
}

bool sendEsp32Toggle(const Esp32Command& cmd) {
  if (!cmd.enabled || WiFi.status() != WL_CONNECTED) return false;
  WiFiClient client;
  if (!client.connect(ESP32_HOST, ESP32_PORT)) return false;

  JsonDocument doc;
  doc["toggle_led1"] = cmd.toggle_led1;
  doc["toggle_led2"] = cmd.toggle_led2;
  String payload;
  serializeJson(doc, payload);

  client.printf("POST /led HTTP/1.1\r\nHost: %s\r\nContent-Type: application/json\r\n"
                "Content-Length: %u\r\nConnection: close\r\n\r\n%s",
                ESP32_HOST, (unsigned)payload.length(), payload.c_str());
  delay(80);
  client.stop();
  return true;
}

} // namespace GroqClient
