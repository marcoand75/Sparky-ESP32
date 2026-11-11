#include "InfoScreen.h"

#include <stdio.h>

#include "../core/MathUtil.h"

namespace {

const float CX = DISC_CX;

// Color of the charge: green when full, orange, red when almost empty.
Rgb chargeColor(float pct) {
  if (pct < 20.0f) return mixRgb(0xFF4030, 0xFFB020, clamp01(pct / 20.0f));
  if (pct < 50.0f) return mixRgb(0xFFB020, 0x5BE36A, clamp01((pct - 20.0f) / 30.0f));
  return 0x5BE36A;
}

// ---- rectangular info layout ------------------------------------------------------
// The stage is 128 FU wide × 128 FU tall (y from −24 to 104).
// We stack: clock at top, battery bar in the middle, stats at bottom.

void drawClockDigital(Canvas &c, const SensorState &s, float appear) {
  // Large time display centred on the upper half.
  if (s.rtcValid) {
    char txt[8];
    snprintf(txt, sizeof(txt), "%02d:%02d", s.clock.hour, s.clock.minute);
    c.textCentered(CX, 8.0f, txt, 3, Paint(INK_WHITE, appear));
    char sec[4];
    snprintf(sec, sizeof(sec), "%02d", s.clock.second);
    c.textCentered(CX + 32.0f, 10.0f, sec, 1, Paint(INK_GRAY, appear));
  } else {
    c.textCentered(CX, 8.0f, "--:--", 3, Paint(INK_GRAY, appear));
  }
}

void drawBatteryBar(Canvas &c, const SensorState &s, float appear) {
  // Horizontal bar below the clock.
  const float y = 32.0f;
  const float w = 70.0f, h = 7.0f;
  const float x0 = CX - w * 0.5f;
  c.fillRoundRect(x0, y, w, h, 2.0f, Paint(INK_DARK, appear));
  if (s.battery.valid) {
    Rgb bc = chargeColor((float)s.battery.percent);
    float fill = clamp01(s.battery.percent / 100.0f);
    if (fill > 0.01f) {
      c.fillRoundRect(x0, y, w * fill, h, 2.0f, Paint(bc, appear));
    }
    if (s.battery.charging) {
      // Small bolt icon on the right end.
      const float bx = x0 + w - 5.0f;
      const float by = y + 1.0f;
      c.fillTriangle(bx + 2.0f, by - 2.0f, bx - 2.0f, by + 3.0f,
                     bx + 3.0f, by + 3.0f, Paint(INK_SKY, appear));
      c.fillTriangle(bx - 1.0f, by + 1.0f, bx - 4.0f, by + 6.0f,
                     bx + 2.0f, by + 6.0f, Paint(INK_SKY, appear));
    }
    char txt[8];
    snprintf(txt, sizeof(txt), "%d%%", (int)s.battery.percent);
    c.textCentered(CX, y + h + 4.0f, txt, 1, Paint(bc, appear));
  } else {
    c.textCentered(CX, y + h + 4.0f, "USB power", 1, Paint(INK_GRAY, appear));
  }
}

void drawStats(Canvas &c, const SensorState &s, const char *net, bool netOk, bool sdOk, float appear, const char *ip) {
  const float yBase = 52.0f;
  const float lineH = 8.0f;
  // Row 1: IP address when connected, otherwise the Wi-Fi status/error.
  char line[26];
  if (netOk && ip && ip[0])
    snprintf(line, sizeof(line), "IP %.18s", ip);
  else if (net)
    snprintf(line, sizeof(line), "%.20s", net);
  else
    snprintf(line, sizeof(line), "no wifi");
  c.textCentered(CX, yBase, line, 1, Paint(netOk ? INK_MINT : INK_AMBER, appear));
  // Row 2: SD card status
  c.textCentered(CX, yBase + lineH, sdOk ? "SD card" : "SD none", 1, Paint(sdOk ? INK_MINT : INK_GRAY, appear));
  // Row 3: mode
  const char *mode = s.touching ? "awake" : "auto";
  c.textCentered(CX, yBase + lineH * 2.0f, mode, 1, Paint(INK_GRAY, appear));
  // Row 4: hint
  c.textCentered(CX, yBase + lineH * 3.0f, "tap: settings", 1, Paint(INK_GRAY, 0.6f));
}

}  // namespace

namespace InfoScreen {

void draw(Canvas &c, const SensorState &s, float time, const char *net, bool netOk, bool sdMounted,
          const char *ip) {
  c.clear();
  float appear = clamp01(time * 3.0f);

  drawClockDigital(c, s, appear);
  drawBatteryBar(c, s, appear);
  drawStats(c, s, net, netOk, sdMounted, appear, ip);
}

}  // namespace InfoScreen