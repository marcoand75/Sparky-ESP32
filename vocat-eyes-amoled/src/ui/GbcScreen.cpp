#include "GbcScreen.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

GbcScreen gbcScreen;

namespace {

// ---- the fake LCD ---------------------------------------------------------------
// 160x144 Game Boy pixels at 2x, centred on the 368 px glass. The panel ends at
// y = 298, so the controls have the lower 150 pixels and nothing overlaps.
const int SX = 24, SY = 10, SW = 320, SH = 288;

// Face-unit helpers: the pad and the buttons are drawn with the antialiased
// primitives (face units), the game with fillRectPx (crisp, one pixel per pixel).
inline float ux(float px) { return Canvas::fromPxX(px); }
inline float uy(float py) { return Canvas::fromPxY(py); }
inline float uw(float px) { return px / FU_PX; }

// Text centred on a pixel column, `dot` pixels per font dot (1 -> 5x7 px glyphs).
void textPx(Canvas &c, int cx, int y, const char *s, int dot, Rgb color, float alpha = 1.0f) {
  int w = (int)strlen(s) * 6 * dot - dot;
  c.textDot(ux((float)(cx - w / 2)), uy((float)y), s, dot, Paint(color, alpha));
}

void triPx(Canvas &c, float x0, float y0, float x1, float y1, float x2, float y2, Rgb color,
           float alpha = 1.0f) {
  c.fillTriangle(ux(x0), uy(y0), ux(x1), uy(y1), ux(x2), uy(y2), Paint(color, alpha));
}

// Four GBC-style palettes: [0] darkest ink .. [3] lightest paper.
const Rgb PAL[4][4] = {
    {0x0B1B0F, 0x123B1C, 0x2F6B2A, 0x9BBC4A},  // DMG green
    {0x101C28, 0x1C3A54, 0x2E7C8A, 0xBFE8C8},  // teal
    {0x1A1024, 0x3A1F52, 0x8A4AA8, 0xF0C060},  // purple and gold
    {0x101418, 0x2A3440, 0x5A7A44, 0xD8E8A0},  // olive
};

const Rgb KEY_BASE = 0x1B222C;   // control at rest
const Rgb KEY_LIT = 0x2C4A63;    // control under the finger
const Rgb KEY_RIM = 0x3A4757;    // outline
const Rgb HINT = 0x8A93A6;
const Rgb LABEL = 0xC7D2DE;

}  // namespace

void GbcScreen::open() {
  open_ = true;
  hybrid_ = false;
  debug_ = false;
  paused_ = false;
  palette_ = 0;
  touching_ = false;
  held_ = In();
  aFlash_ = bFlash_ = startFlash_ = selectFlash_ = modeFlash_ = 0;
  gx_ = 72.0f;
  gy_ = 112.0f;  // feet on the ground line (Game Boy y = 112)
  vy_ = 0.0f;
  airborne_ = false;
  lastMs_ = 0;
  animMs_ = 0.0f;
}

void GbcScreen::sideButton(bool boot) {
  if (!open_) return;
  const uint32_t now = millis();
  if (hybrid_) {
    if (boot) tapA(now);
    else tapB(now);
  } else {
    if (boot) tapStart(now);
    else tapSelect(now);
  }
}

void GbcScreen::tapA(uint32_t now) {
  if (!airborne_ && !paused_) {
    vy_ = -165.0f;
    airborne_ = true;
  }
  aFlash_ = now ? now : 1;
}

void GbcScreen::tapB(uint32_t now) {
  palette_ = (uint8_t)((palette_ + 1) & 3);
  bFlash_ = now ? now : 1;
}

void GbcScreen::tapStart(uint32_t now) {
  paused_ = !paused_;
  startFlash_ = now ? now : 1;
}

void GbcScreen::tapSelect(uint32_t now) {
  debug_ = !debug_;
  selectFlash_ = now ? now : 1;
}

void GbcScreen::tapMode(uint32_t now) {
  hybrid_ = !hybrid_;
  modeFlash_ = now ? now : 1;
}

GbcScreen::In GbcScreen::currentInputs(uint32_t now) const {
  In in = held_;
  auto lit = [now](uint32_t at) { return at != 0 && (uint32_t)(now - at) < 160; };
  in.a = in.a || lit(aFlash_);
  in.b = in.b || lit(bFlash_);
  in.start = in.start || lit(startFlash_);
  in.select = in.select || lit(selectFlash_);
  return in;
}

void GbcScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  uint32_t dt = lastMs_ ? (uint32_t)(nowMs - lastMs_) : 0;
  lastMs_ = nowMs;
  if (dt > 100) dt = 100;  // a stall must not teleport the sprite
  const float dts = (float)dt * 0.001f;
  animMs_ += (float)dt;

  const bool down = s.touching;
  const int tx = (int)(Canvas::toPxX(s.touchX) + 0.5f);
  const int ty = (int)(Canvas::toPxY(s.touchY) + 0.5f);
  const bool edge = down && !touching_;
  touching_ = down;

  auto inRect = [](int x, int y, int x0, int y0, int x1, int y1) {
    return x >= x0 && x <= x1 && y >= y0 && y <= y1;
  };
  auto inCircle = [](int x, int y, int cx, int cy, int r) {
    int dx = x - cx, dy = y - cy;
    return dx * dx + dy * dy <= r * r;
  };

  In in;
  // The cross of the D-pad: the horizontal bar and the vertical bar. The centre
  // square is inside both, so a press in the middle can give a diagonal.
  const bool onPad = down && (inRect(tx, ty, 25, 348, 151, 392) || inRect(tx, ty, 66, 307, 110, 433));
  if (onPad) {
    if (tx < 88 - 14) in.left = true;
    if (tx > 88 + 14) in.right = true;
    if (ty < 370 - 14) in.up = true;
    if (ty > 370 + 14) in.down = true;
  }
  if (down && inCircle(tx, ty, 322, 350, 36)) in.a = true;
  if (down && inCircle(tx, ty, 258, 404, 36)) in.b = true;
  if (hybrid_) {
    if (down && inRect(tx, ty, 156, 338, 196, 374)) in.select = true;
    if (down && inRect(tx, ty, 200, 338, 240, 374)) in.start = true;
  }
  const bool onMode = down && inRect(tx, ty, 152, 306, 228, 334);

  // Rising edges of the glass controls (a slide from the pad to A counts as a press).
  if (edge && onMode) tapMode(nowMs);
  if (in.a && !held_.a) tapA(nowMs);
  if (in.b && !held_.b) tapB(nowMs);
  if (in.select && !held_.select) tapSelect(nowMs);
  if (in.start && !held_.start) tapStart(nowMs);

  held_ = in;

  if (!paused_) {
    const float vx = (in.right ? 1.0f : 0.0f) - (in.left ? 1.0f : 0.0f);
    gx_ += vx * 78.0f * dts;
    if (gx_ < 8.0f) gx_ = 8.0f;
    if (gx_ > 152.0f) gx_ = 152.0f;
    if (airborne_) {
      vy_ += 540.0f * dts;
      gy_ += vy_ * dts;
      if (gy_ >= 112.0f) {
        gy_ = 112.0f;
        vy_ = 0.0f;
        airborne_ = false;
      }
    }
  }
}

void GbcScreen::draw(Canvas &c, uint32_t nowMs) {
  if (!open_) return;

  c.clear();
  c.fillRectPx(0, 0, SCREEN_W, SCREEN_H, 0x05070B);

  drawFrame(c);
  drawGame(c, nowMs);
  drawPad(c, nowMs);
  drawAb(c, nowMs);
  drawCenter(c, nowMs);

  // The only gesture the page cannot show with a control: the way out.
  textPx(c, SCREEN_W / 2, 437, "HOLD BOOT/PWR = EXIT", 1, HINT, 0.85f);
}

void GbcScreen::drawFrame(Canvas &c) {
  // The plastic around the LCD: two rounded rectangles, the outer one darker.
  c.fillRoundRect(ux(14), uy(0), uw(340), uw(302), uw(13), Paint(0x11151C));
  c.fillRoundRect(ux(18), uy(3), uw(332), uw(296), uw(11), Paint(0x1D232C));
  c.roundRect(ux(18), uy(3), uw(332), uw(296), uw(11), uw(0.8f), Paint(KEY_RIM, 0.75f));

  c.fillRectPx(SX - 2, SY - 2, SW + 4, SH + 4, 0x05070A);

  textPx(c, 92, 1, "GAME BOY COLOR", 1, 0x5C6B5A);
  textPx(c, 310, 1, "CONCEPT", 1, 0x5C6B5A);
  c.fillCircle(ux(343), uy(5), uw(2.2f), Paint(0x50FFBE, 0.9f));
}

void GbcScreen::drawGame(Canvas &c, uint32_t now) {
  const Rgb *p = PAL[palette_];

  c.fillRectPx(SX, SY, SW, SH, p[3]);
  c.fillRectPx(SX, SY, SW, 132, p[2], 0.18f);  // a soft band under the top edge

  // sun
  c.fillCircle(ux((float)SX + 262.0f), uy((float)SY + 46.0f), uw(20), Paint(p[3], 0.55f));
  c.fillCircle(ux((float)SX + 262.0f), uy((float)SY + 46.0f), uw(13), Paint(0xFFFFFF, 0.55f));

  // hills, slow parallax
  const int scroll = (int)(gx_ * 0.8f);
  for (int i = 0; i < 3; i++) {
    int cx = SX + ((i * 150 - scroll) % 450 + 450) % 450 - 60;
    triPx(c, (float)cx, (float)(SY + 224), (float)(cx + 90), (float)(SY + 118),
          (float)(cx + 180), (float)(SY + 224), p[2]);
    triPx(c, (float)(cx + 60), (float)(SY + 224), (float)(cx + 140), (float)(SY + 150),
          (float)(cx + 220), (float)(SY + 224), p[1], 0.55f);
  }

  // ground and the tiles that scroll with the world
  c.fillRectPx(SX, SY + 224, SW, SH - 224, p[1]);
  c.fillRectPx(SX, SY + 224, SW, 2, p[0]);
  for (int i = -1; i < 11; i++) {
    int x = SX + ((i * 32 - (int)gx_ * 2) % 320 + 320) % 320;
    c.fillRectPx(x, SY + 226, 1, SH - 226, p[0], 0.35f);
  }
  c.fillRectPx(SX, SY + 254, SW, 1, p[0], 0.25f);

  // coins
  for (int i = 0; i < 3; i++) {
    const int wx = 24 + i * 52;
    int x = SX + ((wx * 2 - (int)(gx_ * 1.2f)) % 380 + 380) % 380 - 30;
    int y = SY + 150 - (i % 2) * 20;
    c.fillRectPx(x, y, 14, 14, p[0]);
    c.fillRectPx(x + 5, y + 4, 4, 6, p[3]);
  }

  // the player: a tiny robot, 26x32 px, feet on its Game Boy y
  const int feetX = SX + (int)(gx_ * 2.0f);
  const int feetY = SY + (int)(gy_ * 2.0f);
  c.fillEllipse(ux((float)feetX), uy((float)feetY - 2.0f), uw(16), uw(4), Paint(p[0], 0.25f));
  const int bob = airborne_ ? 0 : (int)(sinf(animMs_ * 0.012f) * 1.5f);
  const int bx = feetX - 13, by = feetY - 32 + bob;
  c.fillRectPx(bx + 12, by - 6, 2, 7, p[0]);   // antenna stem
  c.fillRectPx(bx + 9, by - 8, 8, 3, p[0]);    // antenna tip
  c.fillRectPx(bx + 4, by, 18, 12, p[0]);      // head
  c.fillRectPx(bx + 8, by + 4, 3, 3, p[3]);    // eyes
  c.fillRectPx(bx + 15, by + 4, 3, 3, p[3]);
  c.fillRectPx(bx + 3, by + 12, 20, 14, p[0]);  // body
  c.fillRectPx(bx, by + 13, 4, 9, p[0]);        // arms
  c.fillRectPx(bx + 22, by + 13, 4, 9, p[0]);
  c.fillRectPx(bx + 4, by + 26, 6, 6, p[0]);    // legs
  c.fillRectPx(bx + 16, by + 26, 6, 6, p[0]);

  // the LCD: scanlines and the four dark edges
  for (int y = SY; y < SY + SH; y += 4) c.fillRectPx(SX, y, SW, 1, 0x000000, 0.07f);
  c.fillRectPx(SX, SY, SW, 2, p[0]);
  c.fillRectPx(SX, SY + SH - 2, SW, 2, p[0]);
  c.fillRectPx(SX, SY, 2, SH, p[0]);
  c.fillRectPx(SX + SW - 2, SY, 2, SH, p[0]);

  c.textDot(ux((float)SX + 8.0f), uy((float)SY + 6.0f), "1UP", 2, Paint(p[0], 0.85f));
  char score[16];
  snprintf(score, sizeof(score), "%06d", (int)(gx_ * 10.0f));
  c.textDot(ux((float)SX + 8.0f), uy((float)SY + 22.0f), score, 2, Paint(p[0], 0.85f));

  if (debug_) drawDebug(c, now);
  if (paused_) drawPause(c);
}

void GbcScreen::drawPad(Canvas &c, uint32_t now) {
  (void)now;
  const In in = held_;
  const float cx = ux(88), cy = uy(370);
  const float th = uw(22), len = uw(63);

  // Four arms drawn separately, so each one can light up on its own.
  c.fillRoundRect(cx - len, cy - th, len - th + 1.0f, th * 2.0f, uw(5),
                  Paint(in.left ? KEY_LIT : KEY_BASE));
  c.fillRoundRect(cx + th - 1.0f, cy - th, len - th + 1.0f, th * 2.0f, uw(5),
                  Paint(in.right ? KEY_LIT : KEY_BASE));
  c.fillRoundRect(cx - th, cy - len, th * 2.0f, len - th + 1.0f, uw(5),
                  Paint(in.up ? KEY_LIT : KEY_BASE));
  c.fillRoundRect(cx - th, cy + th - 1.0f, th * 2.0f, len - th + 1.0f, uw(5),
                  Paint(in.down ? KEY_LIT : KEY_BASE));
  c.fillRect(cx - th, cy - th, th * 2.0f, th * 2.0f, Paint(KEY_BASE));
  c.fillCircle(cx, cy, uw(7.0f), Paint(0x232C38));
  c.ring(cx, cy, uw(7.0f), uw(0.9f), Paint(KEY_RIM, 0.85f));

  // The four arrows.
  const Rgb ink = 0xB7C2D0;
  const float h = uw(3.6f), w = uw(4.4f);
  c.fillTriangle(cx - w, cy - len + uw(12.0f) + h, cx + w, cy - len + uw(12.0f) + h, cx,
                 cy - len + uw(12.0f) - h, Paint(ink, 0.9f));
  c.fillTriangle(cx - w, cy + len - uw(12.0f) - h, cx + w, cy + len - uw(12.0f) - h, cx,
                 cy + len - uw(12.0f) + h, Paint(ink, 0.9f));
  c.fillTriangle(cx - len + uw(12.0f) - h, cy - w, cx - len + uw(12.0f) - h, cy + w,
                 cx - len + uw(12.0f) + h, cy, Paint(ink, 0.9f));
  c.fillTriangle(cx + len - uw(12.0f) + h, cy - w, cx + len - uw(12.0f) + h, cy + w,
                 cx + len - uw(12.0f) - h, cy, Paint(ink, 0.9f));
}

void GbcScreen::drawAb(Canvas &c, uint32_t now) {
  const In in = currentInputs(now);
  auto button = [&c](int px, int py, const char *label, bool on) {
    const float cx = ux((float)px), cy = uy((float)py), r = uw(27.0f);
    c.fillCircle(cx, cy, r, Paint(on ? KEY_LIT : KEY_BASE));
    c.ring(cx, cy, r, uw(1.6f), Paint(KEY_RIM, 0.95f));
    c.fillCircle(cx - uw(6.0f), cy - uw(7.0f), uw(8.0f), Paint(0xFFFFFF, on ? 0.14f : 0.06f));
    c.textCentered(cx, cy - uw(7.0f), label, 1, Paint(0xEAF2FA, 0.95f));
  };
  // In the hybrid mapping A and B are the two side buttons: the same spots stay on
  // the glass as dim outlines, so the layout is still readable but nothing pretends
  // to be touchable there.
  auto ghost = [&c](int px, int py, const char *label) {
    const float cx = ux((float)px), cy = uy((float)py), r = uw(27.0f);
    c.ring(cx, cy, r, uw(1.2f), Paint(KEY_RIM, 0.40f));
    c.textCentered(cx, cy - uw(7.0f), label, 1, Paint(0x5A6575, 0.85f));
  };
  if (hybrid_) {
    ghost(322, 350, "A");
    ghost(258, 404, "B");
  } else {
    button(322, 350, "A", in.a);
    button(258, 404, "B", in.b);
  }
}

void GbcScreen::drawCenter(Canvas &c, uint32_t now) {
  const bool modeLit = modeFlash_ != 0 && (uint32_t)(now - modeFlash_) < 180;
  c.fillRoundRect(ux(152), uy(306), uw(76), uw(28), uw(7), Paint(modeLit ? 0x1E4B60 : 0x141B2B));
  c.roundRect(ux(152), uy(306), uw(76), uw(28), uw(7), uw(1.0f), Paint(0x35E0FF, 0.45f));
  textPx(c, 190, 313, hybrid_ ? "HYBRID" : "SPEC", 2, 0x9FE9FF);

  if (hybrid_) {
    const In in = currentInputs(now);
    // START / SELECT move to the glass: the side buttons are A and B here.
    c.fillRoundRect(ux(156), uy(338), uw(40), uw(36), uw(6), Paint(in.select ? KEY_LIT : KEY_BASE));
    c.fillRoundRect(ux(200), uy(338), uw(40), uw(36), uw(6), Paint(in.start ? KEY_LIT : KEY_BASE));
    c.roundRect(ux(156), uy(338), uw(40), uw(36), uw(6), uw(1.0f), Paint(KEY_RIM, 0.8f));
    c.roundRect(ux(200), uy(338), uw(40), uw(36), uw(6), uw(1.0f), Paint(KEY_RIM, 0.8f));
    textPx(c, 176, 350, "SEL", 2, LABEL);
    textPx(c, 220, 350, "STA", 2, LABEL);
    textPx(c, 198, 398, "BOOT = A", 1, HINT);
    textPx(c, 198, 412, "PWR = B", 1, HINT);
  } else {
    textPx(c, 190, 348, "BOOT = START", 1, LABEL);
    textPx(c, 190, 364, "PWR = SELECT", 1, LABEL);
    const In in = currentInputs(now);
    if (in.start) c.fillCircle(ux(190), uy(392), uw(3.0f), Paint(0x35E0FF, 0.9f));
    if (in.select) c.fillCircle(ux(190), uy(408), uw(3.0f), Paint(0x35E0FF, 0.9f));
  }
}

void GbcScreen::drawDebug(Canvas &c, uint32_t now) {
  const Rgb *p = PAL[palette_];
  const int bx = SX + SW - 184, by = SY + 8, bw = 176, bh = 62;
  c.fillRectPx(bx, by, bw, bh, p[0], 0.84f);
  c.fillRectPx(bx, by, bw, 1, p[3], 0.55f);

  const In in = currentInputs(now);
  struct Item {
    const char *name;
    bool on;
  };
  const Item items[8] = {{"U", in.up},     {"D", in.down},   {"L", in.left},  {"R", in.right},
                         {"A", in.a},      {"B", in.b},      {"ST", in.start}, {"SE", in.select}};
  for (int i = 0; i < 8; i++) {
    const int x = bx + 10 + (i % 4) * 40;
    const int y = by + 12 + (i / 4) * 26;
    c.fillRectPx(x - 8, y - 2, 34, 20, items[i].on ? p[3] : p[2]);
    textPx(c, x + 9, y + 2, items[i].name, 1, items[i].on ? p[0] : p[3]);
  }
}

void GbcScreen::drawPause(Canvas &c) {
  const Rgb *p = PAL[palette_];
  c.fillRectPx(SX, SY + 118, SW, 52, p[0], 0.8f);
  textPx(c, SX + SW / 2, SY + 130, "PAUSED", 4, p[3]);
}
