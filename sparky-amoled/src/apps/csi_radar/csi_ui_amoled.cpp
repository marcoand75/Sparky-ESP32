#include "csi_ui_amoled.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../core/I18n.h"
#include "../../ui/UiTheme.h"

namespace CsiRadar {

namespace {

constexpr Rgb kBg = 0x000000;        // Pure AMOLED black
constexpr Rgb kCard = 0x0B0F17;
constexpr Rgb kBorder = 0x223044;
constexpr Rgb kQuiet = 0x34D399;     // Green
constexpr Rgb kPresence = 0xFBBF24;  // Amber
constexpr Rgb kMotion = 0xFF4757;    // Red
constexpr Rgb kNoSig = 0x4B5563;     // Slate
constexpr Rgb kSol = 0x38E2FF;       // Cyan
constexpr Rgb kP1 = 0xFFD84A;        // Yellow
constexpr Rgb kPt = 0xF055E8;        // Magenta
constexpr Rgb kSparky = 0xFFFFFF;

Rgb zoneColor(ZoneStatus s) {
  switch (s) {
    case ZONE_QUIET: return kQuiet;
    case ZONE_PRESENCE: return kPresence;
    case ZONE_MOTION: return kMotion;
    default: return kNoSig;
  }
}

Rgb nodeTraceColor(int id) {
  if (id == NODE_SOL) return kSol;
  if (id == NODE_P1) return kP1;
  return kPt;
}

const char *sensLabel(uint8_t sens) {
  if (sens == SENS_LOW) return T(Str::RAD_SENS_LOW);
  if (sens == SENS_HIGH) return T(Str::RAD_SENS_HIGH);
  return T(Str::RAD_SENS_MED);
}

// Band Y geometry for the 3 levels (top = SOL/2, mid = P1/1, bottom = PT/0)
void floorBandRect(uint8_t floor, float &y0, float &h) {
  if (floor == 2) { y0 = -20.5f; h = 25.5f; }       // Solaio
  else if (floor == 1) { y0 = 8.0f; h = 25.0f; }    // Primo Piano
  else { y0 = 36.0f; h = 25.0f; }                   // Piano Terra
}

float nodeDrawX(int id) {
  // Exact layout requested: SOL center, P1 left, PT right
  if (id == NODE_SOL) return 64.0f;
  if (id == NODE_P1) return 22.0f;
  return 106.0f;
}

float nodeDrawY(uint8_t floor) {
  float y0, h;
  floorBandRect(floor, y0, h);
  return y0 + (floor == 2 ? 12.5f : 12.0f);
}

// Draw a tiny Wi-Fi AP node glyph
void drawApGlyph(Canvas &c, float cx, float cy, Rgb col) {
  c.fillCircle(cx, cy, 4.2f, Paint(col, 0.22f));
  c.ring(cx, cy, 4.2f, 0.7f, Paint(col, 0.9f));
  c.fillCircle(cx, cy, 1.5f, Paint(col));
}

}  // namespace

void CsiUiAmoled::reset() {
  screen_ = 0;
  focusNode_ = NODE_P1;
  lastSwipeMs_ = 0;
  lastDrawMs_ = 0;
  touchTracked_ = false;
}

void CsiUiAmoled::nextScreen() { screen_ = (screen_ + 1) % 3; }
void CsiUiAmoled::prevScreen() { screen_ = (screen_ + 2) % 3; }

void CsiUiAmoled::handleUpdate(const SensorState &s, uint32_t nowMs, const RadarConfig &cfg) {
  // Detect horizontal swipes directly from raw touch tracking (does not alter Sensors.h).
  if (s.touching) {
    if (!touchTracked_) {
      touchTracked_ = true;
      touchStartX_ = s.touchX;
      touchStartY_ = s.touchY;
    }
    touchLastX_ = s.touchX;
    touchLastY_ = s.touchY;
  } else if (touchTracked_) {
    touchTracked_ = false;
    float dx = touchLastX_ - touchStartX_;
    float dy = touchLastY_ - touchStartY_;
    if (fabsf(dx) > 22.0f && fabsf(dx) > fabsf(dy) * 1.4f &&
        (uint32_t)(nowMs - lastSwipeMs_) >= UiTheme::SWIPE_COOLDOWN_MS) {
      lastSwipeMs_ = nowMs;
      if (dx < 0.0f) nextScreen();
      else prevScreen();
      return;
    }
  }

  if (s.gesture == G_TAP) {
    handleTap(s.gestureX, s.gestureY, cfg);
    return;
  }

  if (s.gesture == G_HOLD) {
    handleHold(s.gestureX, s.gestureY);
  }
}

void CsiUiAmoled::handleTap(float x, float y, const RadarConfig &cfg) {
  if (screen_ == 0) {
    // Footer [ CALIBRA 30s ] button
    if (y >= 63.0f && y <= 84.0f && x >= 60.0f) {
      if (cb_.onCalibrate) cb_.onCalibrate();
      return;
    }
    // Tapping a level band switches oscilloscope focus node (convenient shortcut)
    for (int f = 0; f < 3; f++) {
      float y0, h;
      floorBandRect((uint8_t)f, y0, h);
      if (y >= y0 && y <= y0 + h) {
        if (f == 2) focusNode_ = NODE_SOL;
        else if (f == 1) focusNode_ = NODE_P1;
        else focusNode_ = NODE_PT;
        break;
      }
    }
    return;
  }

  if (screen_ == 1) {
    // Tap graph cycles focused node (SOL / P1 / PT)
    if (y >= -22.0f && y <= 76.0f) {
      focusNode_ = (focusNode_ + 1) % kNodeCount;
    }
    return;
  }

  if (screen_ == 2) {
    // Sparky floor selector pills: y ~ 12..26
    if (y >= 10.0f && y <= 27.0f) {
      uint8_t floor = 0;
      if (x < 44.0f) floor = 0;       // PT
      else if (x < 84.0f) floor = 1;  // P1
      else floor = 2;                 // SOL
      if (cb_.onSparkyFloorChanged) cb_.onSparkyFloorChanged(floor);
      return;
    }
    // Sensitivity pills: y ~ 36..51
    if (y >= 34.0f && y <= 52.0f) {
      uint8_t sens = SENS_MEDIUM;
      if (x < 44.0f) sens = SENS_LOW;
      else if (x < 84.0f) sens = SENS_MEDIUM;
      else sens = SENS_HIGH;
      if (cb_.onSensitivityChanged) cb_.onSensitivityChanged(sens);
      return;
    }
    // Secondary ping toggle: y ~ 55..67
    if (y >= 54.0f && y <= 68.0f) {
      if (cb_.onSecondaryPingChanged) cb_.onSecondaryPingChanged(!cfg.secondaryPing);
      return;
    }
    // Exit button [ Torna a Sparky ]: y ~ 70..84
    if (y >= 69.0f && y <= 85.0f) {
      if (cb_.onExit) cb_.onExit();
    }
  }
}

void CsiUiAmoled::handleHold(float /*x*/, float y) {
  if (screen_ != 0) return;
  for (int f = 0; f < 3; f++) {
    float y0, h;
    floorBandRect((uint8_t)f, y0, h);
    if (y >= y0 && y <= y0 + h) {
      if (cb_.onSparkyFloorChanged) cb_.onSparkyFloorChanged((uint8_t)f);
      return;
    }
  }
}

void CsiUiAmoled::draw(Canvas &c, uint32_t nowMs, const RadarConfig &cfg,
                       const RadarSnapshot &snap, const char *ipStr) {
  lastDrawMs_ = nowMs;
  // Full-bleed pure black background overwrites every tile (skips redundant c.clear()).
  c.fillRect(0.0f, UiTheme::TOP, UiTheme::W, UiTheme::BOTTOM - UiTheme::TOP, Paint(kBg));

  drawTopBar(c, ipStr, snap);

  if (screen_ == 0) drawScreenHome(c, cfg, snap);
  else if (screen_ == 1) drawScreenOsc(c, cfg, snap);
  else drawScreenSettings(c, cfg, ipStr);

  drawPageDots(c);
}

void CsiUiAmoled::drawTopBar(Canvas &c, const char *ipStr, const RadarSnapshot &snap) {
  const float y = UiTheme::TOP;
  c.fillRect(0.0f, y, UiTheme::W, 14.5f, Paint(0x0A0E17));
  c.fillRect(0.0f, y + 14.0f, UiTheme::W, 0.5f, Paint(kBorder));

  // Badge RADAR
  Rgb badgeCol = (snap.state == RADAR_CALIBRATING) ? kPresence
               : (snap.state == RADAR_ACTIVE) ? kSol
                                              : kNoSig;
  c.fillRoundRect(4.0f, y + 2.5f, 34.0f, 9.5f, 2.5f, Paint(badgeCol, 0.22f));
  c.roundRect(4.0f, y + 2.5f, 34.0f, 9.5f, 2.5f, 0.45f, Paint(badgeCol, 0.8f));
  c.text(7.5f, y + 4.3f, "RADAR", 1, Paint(badgeCol));

  // IP address (kept left of StatusBar reserve)
  if (ipStr && ipStr[0]) {
    c.text(41.0f, y + 4.3f, ipStr, 1, Paint(UiTheme::MUTED));
  }
}

void CsiUiAmoled::drawScreenHome(Canvas &c, const RadarConfig &cfg, const RadarSnapshot &snap) {
  const float x0 = 5.0f;
  const float w = 118.0f;

  // Draw the 3 floor bands first
  for (int id = 0; id < kNodeCount; id++) {
    uint8_t floor = (id == NODE_SOL) ? 2 : (id == NODE_P1 ? 1 : 0);
    float y0, h;
    floorBandRect(floor, y0, h);
    const NodeSnapshot &ns = snap.nodes[id];
    Rgb stCol = zoneColor(ns.status);
    bool isSparkyFloor = (cfg.sparkyPos.floor == floor);

    if (floor == 2) {
      // Stylized pitched roof for Solaio
      c.fillTriangle(x0, y0 + 10.0f, 64.0f, y0 - 2.0f, x0 + w, y0 + 10.0f, Paint(kCard));
      c.thickLine(x0, y0 + 10.0f, 64.0f, y0 - 2.0f, 0.7f, Paint(isSparkyFloor ? kSol : kBorder));
      c.thickLine(64.0f, y0 - 2.0f, x0 + w, y0 + 10.0f, 0.7f, Paint(isSparkyFloor ? kSol : kBorder));
      c.fillRoundRect(x0, y0 + 8.0f, w, h - 8.0f, 2.5f, Paint(kCard));
      c.roundRect(x0, y0 + 8.0f, w, h - 8.0f, 2.5f, 0.55f,
                  Paint(isSparkyFloor ? kSol : kBorder, 0.9f));
    } else {
      c.fillRoundRect(x0, y0, w, h, 3.0f, Paint(kCard));
      c.roundRect(x0, y0, w, h, 3.0f, 0.55f, Paint(isSparkyFloor ? kSol : kBorder, 0.9f));
    }

    // Left/Right label + stats placement (avoid overlapping AP glyph)
    float textX = (id == NODE_P1) ? 33.0f : (id == NODE_PT ? 10.0f : 10.0f);
    float barW = (id == NODE_SOL) ? 44.0f : 56.0f;
    float barX = (id == NODE_P1) ? 33.0f : (id == NODE_PT ? 10.0f : 74.0f);
    float rowY = (floor == 2) ? (y0 + 10.5f) : (y0 + 3.5f);

    char hdr[18];
    snprintf(hdr, sizeof(hdr), "%s %d%%", cfg.nodes[id].label, (int)lroundf(ns.motion));
    c.text(textX, rowY, hdr, 1, Paint(UiTheme::TEXT));

    char stat[22];
    if (ns.status == ZONE_NO_SIGNAL) {
      snprintf(stat, sizeof(stat), "NO SIG");
    } else {
      snprintf(stat, sizeof(stat), "%ddBm %dHz", (int)ns.rssi, (int)lroundf(ns.pps));
    }
    c.text(textX, rowY + 8.0f, stat, 1, Paint(ns.status == ZONE_NO_SIGNAL ? kNoSig : UiTheme::MUTED));

    // Motion Score bar
    float barY = (floor == 2) ? (y0 + 18.0f) : (y0 + 18.5f);
    c.fillRoundRect(barX, barY, barW, 3.8f, 1.8f, Paint(0x1C2536));
    float fill = constrain(ns.motion / 100.0f, 0.0f, 1.0f);
    if (fill > 0.02f) {
      c.fillRoundRect(barX, barY, barW * fill, 3.8f, 1.8f, Paint(stCol));
    }

    // Status pill right/left corner
    if (id != NODE_SOL) {
      float dotX = (id == NODE_P1) ? 114.0f : 82.0f;
      c.fillCircle(dotX, y0 + 6.5f, 2.2f, Paint(stCol));
    } else {
      c.fillCircle(114.0f, y0 + 13.0f, 2.2f, Paint(stCol));
    }
  }

  // Draw Sparky position + 3 colored RF beams to the 3 Deco APs
  float sx = constrain(x0 + 12.0f + cfg.sparkyPos.x * (w - 24.0f), x0 + 12.0f, x0 + w - 12.0f);
  float sy = nodeDrawY(cfg.sparkyPos.floor) + 1.5f;

  for (int id = 0; id < kNodeCount; id++) {
    uint8_t floor = (id == NODE_SOL) ? 2 : (id == NODE_P1 ? 1 : 0);
    float ax = nodeDrawX(id);
    float ay = nodeDrawY(floor);
    Rgb col = zoneColor(snap.nodes[id].status);
    float alpha = (snap.nodes[id].status == ZONE_MOTION) ? 0.90f
                : (snap.nodes[id].status == ZONE_PRESENCE) ? 0.65f
                : (snap.nodes[id].status == ZONE_QUIET) ? 0.45f : 0.25f;
    c.thickLine(sx, sy, ax, ay, (snap.nodes[id].status == ZONE_MOTION) ? 1.5f : 0.9f,
                Paint(col, alpha));
    drawApGlyph(c, ax, ay, col);
  }

  // Sparky marker dot
  c.fillCircle(sx, sy, 4.0f, Paint(kBg));
  c.fillCircle(sx, sy, 3.0f, Paint(kSparky));
  c.ring(sx, sy, 5.2f, 0.7f, Paint(kSol, 0.85f));

  // Footer: Breathing BPM + [ CALIBRA 30s ] button
  const float fy = 65.5f;
  c.fillRoundRect(5.0f, fy, 56.0f, 14.0f, 3.0f, Paint(kCard));
  c.roundRect(5.0f, fy, 56.0f, 14.0f, 3.0f, 0.45f, Paint(kBorder));
  char br[20];
  if (snap.breathing.ready && snap.breathing.bpm > 0.5f) {
    snprintf(br, sizeof(br), "%.1f BPM", snap.breathing.bpm);
    c.text(10.0f, fy + 4.3f, br, 1, Paint(kSol));
  } else {
    snprintf(br, sizeof(br), "BR --");
    c.text(10.0f, fy + 4.3f, br, 1, Paint(UiTheme::MUTED));
  }

  bool cal = (snap.state == RADAR_CALIBRATING);
  Rgb btnCol = cal ? kPresence : kSol;
  c.fillRoundRect(64.0f, fy, 59.0f, 14.0f, 3.0f, Paint(btnCol, 0.20f));
  c.roundRect(64.0f, fy, 59.0f, 14.0f, 3.0f, 0.55f, Paint(btnCol, 0.85f));
  char bt[20];
  if (cal) snprintf(bt, sizeof(bt), "CAL %u%%", (unsigned)snap.calibProgress);
  else snprintf(bt, sizeof(bt), "%s", T(Str::RAD_CALIB_BTN));
  c.text(cal ? 77.0f : 63.5f, fy + 4.3f, bt, 1, Paint(btnCol));
}

void CsiUiAmoled::drawScreenOsc(Canvas &c, const RadarConfig &cfg, const RadarSnapshot &snap) {
  const float x0 = 6.0f;
  const float w = 116.0f;

  // Legend header
  c.text(x0, -23.5f, "SOL", 1, Paint(kSol));
  c.text(x0 + 24.0f, -23.5f, "P1", 1, Paint(kP1));
  c.text(x0 + 42.0f, -23.5f, "PT", 1, Paint(kPt));
  char foc[20];
  snprintf(foc, sizeof(foc), "FOC:%s", cfg.nodes[focusNode_].label);
  c.text(84.0f, -23.5f, foc, 1, Paint(nodeTraceColor(focusNode_)));

  // Top chart: 60s Motion Score curves
  const float my = -16.0f, mh = 44.0f;
  c.fillRoundRect(x0, my, w, mh, 2.5f, Paint(kCard));
  c.roundRect(x0, my, w, mh, 2.5f, 0.45f, Paint(kBorder));

  // Dashed threshold line for focused node
  float thrY = my + mh - (cfg.nodes[focusNode_].threshold / 100.0f) * (mh - 4.0f) - 2.0f;
  for (float dx = x0 + 2.0f; dx < x0 + w - 4.0f; dx += 6.0f) {
    c.fillRect(dx, thrY, 3.0f, 0.6f, Paint(nodeTraceColor(focusNode_), 0.6f));
  }

  int cnt = snap.historyCount;
  if (cnt >= 2) {
    for (int id = 0; id < kNodeCount; id++) {
      Rgb col = nodeTraceColor(id);
      for (int i = 1; i < cnt; i++) {
        int i0 = (snap.historyIdx + kHistoryLen - cnt + i - 1) % kHistoryLen;
        int i1 = (snap.historyIdx + kHistoryLen - cnt + i) % kHistoryLen;
        float v0 = constrain(snap.motionHistory[id][i0] / 100.0f, 0.0f, 1.0f);
        float v1 = constrain(snap.motionHistory[id][i1] / 100.0f, 0.0f, 1.0f);
        float px0 = x0 + 2.0f + ((float)(i - 1) / (float)(kHistoryLen - 1)) * (w - 4.0f);
        float px1 = x0 + 2.0f + ((float)i / (float)(kHistoryLen - 1)) * (w - 4.0f);
        float py0 = my + mh - 2.0f - v0 * (mh - 4.0f);
        float py1 = my + mh - 2.0f - v1 * (mh - 4.0f);
        c.thickLine(px0, py0, px1, py1, id == focusNode_ ? 1.1f : 0.7f, Paint(col, 0.9f));
      }
    }
  }

  // Bottom chart: filtered breathing wave (0.1 - 0.5 Hz)
  char bLbl[32];
  snprintf(bLbl, sizeof(bLbl), T(Str::RAD_BREATH_FMT),
           snap.breathing.bpm, (unsigned)snap.breathing.confidence);
  c.text(x0, 32.0f, bLbl, 1, Paint(kSol));

  const float by = 40.0f, bh = 36.0f;
  c.fillRoundRect(x0, by, w, bh, 2.5f, Paint(kCard));
  c.roundRect(x0, by, w, bh, 2.5f, 0.45f, Paint(kBorder));
  c.fillRect(x0 + 2.0f, by + bh * 0.5f, w - 4.0f, 0.4f, Paint(kBorder, 0.7f));

  for (int i = 1; i < 96; i++) {
    int i0 = (snap.breathWaveIdx + i - 1) % 96;
    int i1 = (snap.breathWaveIdx + i) % 96;
    float px0 = x0 + 2.0f + ((float)(i - 1) / 95.0f) * (w - 4.0f);
    float px1 = x0 + 2.0f + ((float)i / 95.0f) * (w - 4.0f);
    float py0 = by + bh * 0.5f - constrain(snap.breathWaveHist[i0], -1.0f, 1.0f) * (bh * 0.42f);
    float py1 = by + bh * 0.5f - constrain(snap.breathWaveHist[i1], -1.0f, 1.0f) * (bh * 0.42f);
    c.thickLine(px0, py0, px1, py1, 1.0f, Paint(kQuiet));
  }
}

void CsiUiAmoled::drawScreenSettings(Canvas &c, const RadarConfig &cfg, const char *ipStr) {
  const float x0 = 6.0f;
  const float w = 116.0f;

  // Web dashboard URL card
  c.fillRoundRect(x0, -23.0f, w, 21.0f, 3.0f, Paint(kCard));
  c.roundRect(x0, -23.0f, w, 21.0f, 3.0f, 0.5f, Paint(kBorder));
  c.text(x0 + 5.0f, -19.5f, T(Str::RAD_WEB_DASH), 1, Paint(UiTheme::MUTED));
  char url[40];
  snprintf(url, sizeof(url), "http://%s/radar", (ipStr && ipStr[0]) ? ipStr : "...");
  c.text(x0 + 5.0f, -10.5f, url, 1, Paint(kSol));

  // Sparky floor selector
  c.text(x0, 2.5f, T(Str::RAD_SPARKY_POS), 1, Paint(UiTheme::MUTED));
  const char *flNames[3] = {"PT", "P1", "SOL"};
  for (int f = 0; f < 3; f++) {
    float bx = x0 + f * 40.0f;
    bool sel = (cfg.sparkyPos.floor == f);
    c.fillRoundRect(bx, 11.0f, 36.0f, 14.5f, 2.5f, Paint(sel ? kSol : kCard, sel ? 0.25f : 1.0f));
    c.roundRect(bx, 11.0f, 36.0f, 14.5f, 2.5f, 0.5f, Paint(sel ? kSol : kBorder));
    c.text(bx + (f == 2 ? 9.0f : 12.0f), 15.3f, flNames[f], 1, Paint(sel ? kSol : UiTheme::TEXT));
  }

  // Sensitivity selector
  c.text(x0, 28.5f, T(Str::RAD_SENS_LBL), 1, Paint(UiTheme::MUTED));
  for (int s = 0; s < 3; s++) {
    float bx = x0 + s * 40.0f;
    bool sel = (cfg.sensitivity == s);
    c.fillRoundRect(bx, 37.0f, 36.0f, 14.0f, 2.5f, Paint(sel ? kP1 : kCard, sel ? 0.25f : 1.0f));
    c.roundRect(bx, 37.0f, 36.0f, 14.0f, 2.5f, 0.5f, Paint(sel ? kP1 : kBorder));
    const char *lb = sensLabel((uint8_t)s);
    c.text(bx + 4.0f, 41.2f, lb, 1, Paint(sel ? kP1 : UiTheme::TEXT));
  }

  // Secondary ping toggle
  c.fillRoundRect(x0, 54.5f, w, 12.5f, 2.5f, Paint(kCard));
  c.roundRect(x0, 54.5f, w, 12.5f, 2.5f, 0.5f, Paint(kBorder));
  c.text(x0 + 4.0f, 58.0f, T(Str::RAD_SEC_PING), 1, Paint(UiTheme::TEXT));
  c.text(x0 + 93.0f, 58.0f, cfg.secondaryPing ? T(Str::ON) : T(Str::OFF), 1,
         Paint(cfg.secondaryPing ? kQuiet : UiTheme::MUTED));

  // Return to Sparky button
  c.fillRoundRect(x0, 69.5f, w, 12.5f, 3.0f, Paint(kMotion, 0.18f));
  c.roundRect(x0, 69.5f, w, 12.5f, 3.0f, 0.55f, Paint(kMotion, 0.8f));
  c.text(24.0f, 73.0f, T(Str::RAD_BACK), 1, Paint(UiTheme::TEXT));
}

void CsiUiAmoled::drawPageDots(Canvas &c) {
  for (int i = 0; i < 3; i++) {
    float cx = 56.0f + i * 8.0f;
    bool act = (i == screen_);
    c.fillCircle(cx, 83.2f, act ? 1.8f : 1.1f, Paint(act ? kSol : kBorder));
  }
}

}  // namespace CsiRadar
