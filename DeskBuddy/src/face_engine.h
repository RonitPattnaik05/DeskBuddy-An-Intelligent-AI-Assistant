#pragma once
#include <TFT_eSPI.h>
#include <math.h>
#include "config.h"

namespace FaceEngine {

static const int16_t SPR_W = 200;
static const int16_t SPR_H = 160;
static const int16_t SPR_X = 20;
static const int16_t SPR_Y = 36;
static const float   EMO_DURATION = 3.5f;

static const uint16_t COL_BG = 0x10A2; // Matte Charcoal (#141312)
static const uint16_t COL_FG = 0xEF5C; // Warm Paper Ink (#EFECE6)

struct FacePose {
  float eyeScaleL, eyeScaleR;
  float upperLidL, upperLidR;
  float upperSlopeL, upperSlopeR;
  float lowerLidL, lowerLidR;
  float lookX, lookY;
  float headTilt, faceScale;
  float mouthCurve, mouthWidthMul, mouthOpen, mouthShiftX;
};

struct Keyframe { float t; FacePose p; };

static const Keyframe KF_CALM[] = {
  { 0.00f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } },
  { 0.95f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  2.8f,-0.9f,  0.000f,1.00f,  0.29f,1.00f,0.00f, 0.0f } },
  { 2.15f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f, -1.8f, 0.6f,  0.000f,1.00f,  0.25f,1.00f,0.00f, 0.0f } },
  { 3.50f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } }
};
static const Keyframe KF_HAPPY[] = {
  { 0.00f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } },
  { 0.55f, { 0.96f,0.96f, 0.00f,0.00f, 0.00f,0.00f, 0.56f,0.56f,  0.0f,-2.8f,  0.032f,1.00f,  0.84f,1.15f,0.12f, 0.0f } },
  { 2.05f, { 0.94f,0.94f, 0.00f,0.00f, 0.00f,0.00f, 0.62f,0.62f,  0.0f,-3.2f,  0.028f,1.00f,  0.90f,1.18f,0.15f, 0.0f } },
  { 2.85f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.30f,0.30f,  0.0f,-1.2f,  0.012f,1.00f,  0.54f,1.06f,0.02f, 0.0f } },
  { 3.50f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } }
};
static const Keyframe KF_LISTENING[] = {
  { 0.00f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } },
  { 0.45f, { 1.07f,1.07f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f,-1.2f,  0.044f,1.06f,  0.28f,0.88f,0.08f, 0.0f } },
  { 1.15f, { 1.08f,1.08f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 2.3f,  0.048f,1.08f,  0.32f,0.90f,0.06f, 0.0f } },
  { 1.75f, { 1.07f,1.07f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f,-1.0f,  0.036f,1.06f,  0.30f,0.88f,0.08f, 0.0f } },
  { 2.55f, { 1.06f,1.06f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 1.9f,  0.040f,1.07f,  0.34f,0.90f,0.05f, 0.0f } },
  { 3.50f, { 1.02f,1.02f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.018f,1.03f,  0.28f,0.94f,0.02f, 0.0f } }
};
static const Keyframe KF_THINKING[] = {
  { 0.00f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } },
  { 0.60f, { 0.95f,1.02f, 0.25f,0.08f, 0.00f,0.00f, 0.00f,0.00f, 11.2f,-6.6f, -0.050f,1.00f,  0.02f,0.72f,0.00f, 4.5f } },
  { 1.85f, { 0.93f,1.03f, 0.29f,0.10f, 0.00f,0.00f, 0.00f,0.00f, 12.6f,-7.5f, -0.056f,1.00f,  0.00f,0.70f,0.00f, 5.2f } },
  { 2.65f, { 1.00f,1.00f, 0.06f,0.03f, 0.00f,0.00f, 0.16f,0.16f,  2.5f,-1.2f,  0.012f,1.00f,  0.42f,1.00f,0.00f, 0.6f } },
  { 3.50f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } }
};
static const Keyframe KF_EMPATHETIC[] = {
  { 0.00f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } },
  { 0.65f, { 0.95f,0.95f, 0.24f,0.24f, 0.68f,0.68f, 0.00f,0.00f,  0.0f, 2.8f,  0.056f,1.00f, -0.22f,0.86f,0.00f, 0.0f } },
  { 1.75f, { 0.94f,0.94f, 0.26f,0.26f, 0.72f,0.72f, 0.00f,0.00f,  0.0f, 4.6f,  0.064f,1.00f, -0.14f,0.88f,0.00f, 0.0f } },
  { 2.55f, { 0.96f,0.96f, 0.22f,0.22f, 0.60f,0.60f, 0.00f,0.00f,  0.0f, 2.4f,  0.046f,1.00f,  0.06f,0.92f,0.00f, 0.0f } },
  { 3.50f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } }
};
static const Keyframe KF_CURIOUS[] = {
  { 0.00f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } },
  { 0.32f, { 1.15f,1.15f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f,-4.2f, -0.026f,1.04f,  0.05f,0.44f,0.70f, 0.0f } },
  { 1.15f, { 1.12f,1.12f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f,-3.0f, -0.020f,1.03f,  0.12f,0.50f,0.54f, 0.0f } },
  { 2.15f, { 1.04f,1.04f, 0.00f,0.00f, 0.00f,0.00f, 0.22f,0.22f,  0.0f,-1.4f,  0.015f,1.00f,  0.48f,0.96f,0.12f, 0.0f } },
  { 3.50f, { 1.00f,1.00f, 0.00f,0.00f, 0.00f,0.00f, 0.00f,0.00f,  0.0f, 0.0f,  0.000f,1.00f,  0.26f,1.00f,0.00f, 0.0f } }
};
// Peaceful deep sleep pose (closed curved resting eyes + tiny quiet breathing mouth + snot bubble)
static const Keyframe KF_SLEEPY[] = {
  { 0.00f, { 0.96f,0.96f, 0.96f,0.96f, 0.24f,0.24f, 0.04f,0.04f,  0.0f, 4.5f,  0.026f,0.98f,  0.04f,0.34f,0.10f, 0.0f } },
  { 1.75f, { 0.95f,0.95f, 0.98f,0.98f, 0.28f,0.28f, 0.06f,0.06f,  0.0f, 7.2f,  0.044f,0.97f, -0.02f,0.30f,0.18f, 0.0f } },
  { 3.50f, { 0.96f,0.96f, 0.96f,0.96f, 0.24f,0.24f, 0.04f,0.04f,  0.0f, 4.5f,  0.026f,0.98f,  0.04f,0.34f,0.10f, 0.0f } }
};

struct Track { const Keyframe* frames; uint8_t count; float breathSec; };
static const Track TRACKS[EMO_COUNT] = {
  { KF_CALM,       4, 4.0f },
  { KF_HAPPY,      5, 4.0f },
  { KF_LISTENING,  6, 4.0f },
  { KF_THINKING,   5, 4.3f },
  { KF_EMPATHETIC, 5, 4.4f },
  { KF_CURIOUS,    5, 4.0f },
  { KF_SLEEPY,     3, 4.6f } // 4.6s smooth sleep breath & snot-bubble cycle
};

static TFT_eSprite* spr = nullptr;
static bool     spriteReady      = false;
static Emotion  activeEmo        = EMO_SLEEPY;
static bool     loopEmo          = true;
static float    emoTime          = 0.0f;
static float    breathPhase      = 0.0f;
static float    breathPeriod     = 4.6f;
static float    breathSleepAmp   = 1.4f;
static float    speechRms        = 0.0f;
static float    smoothRms        = 0.0f;
static float    speechClock      = 0.0f;
static bool     speaking         = false;
static float    blinkClock       = 0.0f, nextBlink = 2.6f, blinkProg = 0.0f;
static bool     blinkOn          = false;
static FacePose livePose         = KF_SLEEPY[0].p;
static FacePose velPose          = {};

inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline float easeCubic(float u) {
  u = fmaxf(0.0f, fminf(1.0f, u));
  return (u < 0.5f) ? (4.0f * u * u * u) : (1.0f - powf(-2.0f * u + 2.0f, 3.0f) * 0.5f);
}
inline void spring(float& x, float& v, float tgt, float w, float dt) {
  float a = (tgt - x) * (w * w) - v * (2.0f * w);
  v += a * dt;
  x += v * dt;
}

static FacePose samplePose(Emotion e, float t) {
  const Track& tr = TRACKS[e];
  uint8_t i = 0;
  while (i < tr.count - 2 && t > tr.frames[i + 1].t) i++;
  const Keyframe& k0 = tr.frames[i];
  const Keyframe& k1 = tr.frames[i + 1];
  float u = easeCubic((t - k0.t) / fmaxf(0.001f, k1.t - k0.t));
  FacePose o;
  o.eyeScaleL     = lerpf(k0.p.eyeScaleL,     k1.p.eyeScaleL,     u);
  o.eyeScaleR     = lerpf(k0.p.eyeScaleR,     k1.p.eyeScaleR,     u);
  o.upperLidL     = lerpf(k0.p.upperLidL,     k1.p.upperLidL,     u);
  o.upperLidR     = lerpf(k0.p.upperLidR,     k1.p.upperLidR,     u);
  o.upperSlopeL   = lerpf(k0.p.upperSlopeL,   k1.p.upperSlopeL,   u);
  o.upperSlopeR   = lerpf(k0.p.upperSlopeR,   k1.p.upperSlopeR,   u);
  o.lowerLidL     = lerpf(k0.p.lowerLidL,     k1.p.lowerLidL,     u);
  o.lowerLidR     = lerpf(k0.p.lowerLidR,     k1.p.lowerLidR,     u);
  o.lookX         = lerpf(k0.p.lookX,         k1.p.lookX,         u);
  o.lookY         = lerpf(k0.p.lookY,         k1.p.lookY,         u);
  o.headTilt      = lerpf(k0.p.headTilt,      k1.p.headTilt,      u);
  o.faceScale     = lerpf(k0.p.faceScale,     k1.p.faceScale,     u);
  o.mouthCurve    = lerpf(k0.p.mouthCurve,    k1.p.mouthCurve,    u);
  o.mouthWidthMul = lerpf(k0.p.mouthWidthMul, k1.p.mouthWidthMul, u);
  o.mouthOpen     = lerpf(k0.p.mouthOpen,     k1.p.mouthOpen,     u);
  o.mouthShiftX   = lerpf(k0.p.mouthShiftX,   k1.p.mouthShiftX,   u);
  return o;
}

static void drawQuadStroke(float x0, float y0, float x1, float y1, float x2, float y2, int16_t r, uint16_t c) {
  for (int i = 0; i <= 22; i++) {
    float t = i / 22.0f, mt = 1.0f - t;
    int16_t x = (int16_t)roundf(mt*mt*x0 + 2*mt*t*x1 + t*t*x2);
    int16_t y = (int16_t)roundf(mt*mt*y0 + 2*mt*t*y1 + t*t*y2);
    spr->fillCircle(x, y, r, c);
  }
}

static void drawEye(float cx, float cy, int8_t side, float sc, float uLid, float uSlope, float lLid, float blink) {
  float sq = 1.0f - fminf(1.0f, uLid * 1.1f);
  float w  = 23.0f * sc * (1.0f + blink * 0.10f * sq);
  float h  = 33.0f * sc * (1.0f - blink * 0.76f * sq);
  float rx = w * 0.5f, ry = fmaxf(1.8f, h * 0.5f);
  float effU = fmaxf(uLid, blink * 0.92f);

  // Peaceful downward-curved closed eyelid arc during sleep or blink
  if (blink > 0.88f || effU > 0.92f) {
    float lift = lLid * 5.0f - (uLid > 0.5f ? 4.2f : 1.2f);
    float dy   = (uLid > 0.5f) ? (ry * 0.42f) : 1.0f;
    drawQuadStroke(cx - rx*0.92f, cy + dy, cx, cy + dy - lift, cx + rx*0.92f, cy + dy, 2, 1);
    return;
  }

  spr->fillRoundRect((int16_t)(cx - rx), (int16_t)(cy - ry), (int16_t)(w + 0.5f),
                     (int16_t)(h + 0.5f), (int16_t)(fminf(rx, ry) * 0.96f), 1);

  bool hasU = (effU > 0.01f || fabsf(uSlope) > 0.02f);
  bool hasL = (lLid > 0.01f);
  if (!hasU && !hasL) return;

  float baseD = effU * h * 0.96f;
  float sShft = uSlope * h * 0.24f;
  float inY   = -ry + baseD - sShft * 0.45f;
  float outY  = -ry + baseD + sShft * 0.85f;
  float arch  = (effU > 0.42f) ? (effU - 0.42f) * 5.2f : -1.8f;
  float uCtrl = -ry + baseD + sShft * 0.08f + arch;
  float lY    = (side < 0) ? outY : inY;
  float rY    = (side < 0) ? inY  : outY;
  float leY   = ry - lLid * h * 0.14f;
  float lcY   = ry - lLid * h * 0.76f;

  int16_t topB = (int16_t)floorf(cy - ry) - 2;
  int16_t botB = (int16_t)ceilf(cy + ry) + 2;
  int16_t irx  = (int16_t)ceilf(rx) + 1;

  for (int16_t dx = -irx; dx <= irx; dx++) {
    float t = fmaxf(0.0f, fminf(1.0f, (dx + rx) / (2.0f * rx))), mt = 1.0f - t;
    int16_t sx = (int16_t)(cx + dx);
    if (hasU) {
      int16_t yU = (int16_t)roundf(cy + mt*mt*lY + 2*mt*t*uCtrl + t*t*rY);
      if (yU > topB) spr->drawFastVLine(sx, topB, yU - topB + 1, 0);
    }
    if (hasL) {
      int16_t yL = (int16_t)roundf(cy + mt*mt*leY + 2*mt*t*lcY + t*t*leY);
      if (yL < botB) spr->drawFastVLine(sx, yL, botB - yL + 1, 0);
    }
  }
}

static void drawMouth(float mx, float my, float curve, float wMul, float openAmt) {
  float hw  = 18.0f * wMul;
  float cy  = -curve * 5.4f;
  float myC = curve * 9.8f;
  if (openAmt > 0.05f) {
    float oh   = openAmt * 21.0f;
    float topC = myC * 0.25f - oh * 0.48f;
    float botC = myC * 0.78f + oh * 0.98f;
    drawQuadStroke(mx - hw, my + cy, mx, my + topC, mx + hw, my + cy, 2, 1);
    drawQuadStroke(mx - hw, my + cy, mx, my + botC, mx + hw, my + cy, 2, 1);
    spr->fillCircle((int16_t)roundf(mx - hw), (int16_t)roundf(my + cy), 2, 1);
    spr->fillCircle((int16_t)roundf(mx + hw), (int16_t)roundf(my + cy), 2, 1);
  } else {
    drawQuadStroke(mx - hw, my + cy, mx, my + myC, mx + hw, my + cy, 2, 1);
  }
}

// Minimalist sleeping snot bubble: inflates, drifts upward cleanly, and deflates with breath
static void drawSleepBubble(float ox, float oy, float phase) {
  float u = 0.5f - 0.5f * cosf(phase);       // Smooth 0 -> 1 -> 0 cycle
  float r = 3.0f + powf(u, 0.85f) * 12.5f;   // 3 px .. 15.5 px radius

  // Rises gently upward & slightly right as it inflates
  float bx = ox + r * 0.65f + u * 5.0f;
  float by = oy - r * 0.88f - u * 7.5f;

  int16_t ix = (int16_t)roundf(bx);
  int16_t iy = (int16_t)roundf(by);
  int16_t ir = (int16_t)roundf(r);

  // Thin connecting neck near origin while small/mid size
  spr->drawLine((int16_t)roundf(ox), (int16_t)roundf(oy), ix, iy, 1);

  // Clean hollow bubble with crisp 2px rim & minimal glossy highlight
  spr->fillCircle(ix, iy, ir, 0);
  spr->drawCircle(ix, iy, ir, 1);
  if (ir >= 6) spr->drawCircle(ix, iy, ir - 1, 1);

  if (ir >= 7) {
    int16_t hx = ix - (ir * 38) / 100;
    int16_t hy = iy - (ir * 38) / 100;
    spr->fillCircle(hx, hy, (ir >= 11) ? 2 : 1, 1);
    if (ir >= 11) spr->drawPixel(hx + 3, hy - 2, 1);
  }
}

void init(TFT_eSPI& tft) {
  static TFT_eSprite spriteObj(&tft);
  spr = &spriteObj;
  if (!spriteReady) {
    spr->setColorDepth(1);
    if (spr->createSprite(SPR_W, SPR_H) != nullptr) {
      spr->setBitmapColor(COL_FG, COL_BG);
      spriteReady = true;
    } else {
      Serial.printf("[FACE] Sprite alloc failed (free=%lu)\n", (unsigned long)rp2040.getFreeHeap());
    }
  }
}

void deinit() {
  if (spr && spriteReady) {
    spr->deleteSprite();
    spriteReady = false;
  }
}

void setEmotion(Emotion e, bool repeat = true) {
  activeEmo = (e < EMO_COUNT) ? e : EMO_CALM;
  loopEmo   = repeat;
  emoTime   = 0.0f;
}

Emotion getEmotion() { return activeEmo; }

void setAudioLevel(float rms) {
  speechRms = fmaxf(0.0f, fminf(1.0f, rms));
  speaking  = (speechRms > 0.02f);
}

void update(TFT_eSPI& tft, float dt) {
  if (!spriteReady) return;
  bool sleepy = (activeEmo == EMO_SLEEPY);

  emoTime += dt;
  if (emoTime >= EMO_DURATION) {
    if (loopEmo) emoTime = fmodf(emoTime, EMO_DURATION);
    else { activeEmo = EMO_SLEEPY; loopEmo = true; emoTime = 0.0f; }
  }

  FacePose tgt = samplePose(activeEmo, emoTime);
  float w = sleepy ? 6.8f : 10.4f;
  spring(livePose.eyeScaleL,     velPose.eyeScaleL,     tgt.eyeScaleL,     w, dt);
  spring(livePose.eyeScaleR,     velPose.eyeScaleR,     tgt.eyeScaleR,     w, dt);
  spring(livePose.upperLidL,     velPose.upperLidL,     tgt.upperLidL,     w, dt);
  spring(livePose.upperLidR,     velPose.upperLidR,     tgt.upperLidR,     w, dt);
  spring(livePose.upperSlopeL,   velPose.upperSlopeL,   tgt.upperSlopeL,   w, dt);
  spring(livePose.upperSlopeR,   velPose.upperSlopeR,   tgt.upperSlopeR,   w, dt);
  spring(livePose.lowerLidL,     velPose.lowerLidL,     tgt.lowerLidL,     w, dt);
  spring(livePose.lowerLidR,     velPose.lowerLidR,     tgt.lowerLidR,     w, dt);
  spring(livePose.lookX,         velPose.lookX,         tgt.lookX,         w, dt);
  spring(livePose.lookY,         velPose.lookY,         tgt.lookY,         w, dt);
  spring(livePose.headTilt,      velPose.headTilt,      tgt.headTilt,      w, dt);
  spring(livePose.faceScale,     velPose.faceScale,     tgt.faceScale,     w, dt);
  spring(livePose.mouthCurve,    velPose.mouthCurve,    tgt.mouthCurve,    w, dt);
  spring(livePose.mouthWidthMul, velPose.mouthWidthMul, tgt.mouthWidthMul, w, dt);
  spring(livePose.mouthOpen,     velPose.mouthOpen,     tgt.mouthOpen,     w, dt);
  spring(livePose.mouthShiftX,   velPose.mouthShiftX,   tgt.mouthShiftX,   w, dt);

  float blinkAmt = 0.0f;
  if (!sleepy) {
    if (!blinkOn) {
      blinkClock += dt;
      if (blinkClock >= nextBlink) { blinkOn = true; blinkProg = 0.0f; blinkClock = 0.0f; nextBlink = 2.6f + random(0, 200) * 0.01f; }
    } else {
      blinkProg += dt / 0.15f;
      if (blinkProg >= 1.0f) { blinkOn = false; blinkProg = 0.0f; }
      else blinkAmt = (blinkProg < 0.42f) ? sinf((blinkProg / 0.42f) * 1.5708f)
                                          : cosf(((blinkProg - 0.42f) / 0.58f) * 1.5708f);
    }
  }

  if (speaking) speechClock += dt;
  float effSpeech = speaking ? speechRms : 0.0f;
  smoothRms += (effSpeech - smoothRms) * fminf(1.0f, dt * 24.0f);

  breathPeriod   += (TRACKS[activeEmo].breathSec - breathPeriod) * fminf(1.0f, dt * 2.0f);
  breathSleepAmp += ((sleepy ? 1.65f : 1.0f) - breathSleepAmp) * fminf(1.0f, dt * 2.0f);
  breathPhase     = fmodf(breathPhase + (6.283185f / breathPeriod) * dt, 6.283185f);

  // Subtle lively vertical bounce & tilt while speaking
  float speakBobY  = -smoothRms * 2.8f;
  float speakTilt  = speaking ? (sinf(speechClock * 3.6f) * 0.028f * smoothRms) : 0.0f;
  float breathY    = sinf(breathPhase) * 1.55f * breathSleepAmp + speakBobY;
  float totalScale = livePose.faceScale * (1.0f + sinf(breathPhase - 0.5f) * 0.012f * breathSleepAmp + smoothRms * 0.028f);

  float cx = SPR_W * 0.5f, cy = SPR_H * 0.5f + breathY;
  float effTilt = livePose.headTilt + speakTilt;
  float cosT = cosf(effTilt), sinT = sinf(effTilt);

  auto pt = [&](float dx, float dy, float depth, float& ox, float& oy) {
    float sx = (dx + livePose.lookX * depth) * totalScale;
    float sy = (dy + livePose.lookY * depth) * totalScale;
    ox = cx + sx * cosT - sy * sinT;
    oy = cy + sx * sinT + sy * cosT;
  };

  float lx, ly, rx, ry, mx, my;
  pt(-38.0f, -14.0f, 1.0f, lx, ly);
  pt( 38.0f, -14.0f, 1.0f, rx, ry);
  pt(livePose.mouthShiftX, 27.0f, 0.62f, mx, my);

  float talkCheek = (speaking && !sleepy) ? (smoothRms * 0.18f) : 0.0f;

  spr->fillSprite(0);
  drawEye(lx, ly, -1, livePose.eyeScaleL * totalScale, livePose.upperLidL, livePose.upperSlopeL,
          fminf(0.75f, livePose.lowerLidL + talkCheek), blinkAmt);
  drawEye(rx, ry,  1, livePose.eyeScaleR * totalScale, livePose.upperLidR, livePose.upperSlopeR,
          fminf(0.75f, livePose.lowerLidR + talkCheek), blinkAmt);

  // Clean expressive vowel articulation while speaking
  float vowelMod     = speaking ? (0.85f + 0.25f * sinf(speechClock * 16.0f)) : 1.0f;
  float combinedOpen = fminf(1.0f, fmaxf(livePose.mouthOpen, smoothRms * 0.96f * vowelMod));
  float mouthW       = livePose.mouthWidthMul * (1.0f - smoothRms * 0.20f) * totalScale;
  drawMouth(mx, my, livePose.mouthCurve + smoothRms * 0.16f, mouthW, combinedOpen);

  // Sleeping snot bubble rises & inflates/deflates cleanly when dozing
  if (sleepy && !speaking && smoothRms < 0.05f) {
    drawSleepBubble(mx + 6.0f, my - 9.0f, breathPhase);
  }

  spr->pushSprite(SPR_X, SPR_Y);
}

} // namespace FaceEngine
