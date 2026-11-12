#include "NetActivity.h"

#include <Arduino.h>
#include <math.h>

#include "UiTheme.h"

namespace {

uint32_t gWifiUntil = 0;
uint32_t gCpuUntil = 0;
const uint32_t HOLD_MS = 260;  // how long a single event keeps the icon lit

// The pulse: bright when the event happens, then a slow breath while it is held.
float glowAlpha(uint32_t until, uint32_t now) {
  if (until == 0 || (int32_t)(now - until) >= 0) return 0.0f;
  uint32_t left = until - now;
  float k = (float)left / (float)HOLD_MS;  // 1 -> 0
  float breath = 0.65f + 0.35f * sinf((float)now * 0.02f);
  return 0.25f + 0.65f * k * breath;
}

}  // namespace

namespace NetActivity {

void wifi() {
  uint32_t now = millis();
  gWifiUntil = now + HOLD_MS;
}

void cpu() {
  uint32_t now = millis();
  gCpuUntil = now + HOLD_MS;
}

void tick(uint32_t now) {
  // Nothing to age: the icons simply stop being drawn when the hold expires.
  (void)now;
}

void draw(Canvas &c, uint32_t now) {
  const float x1 = UiTheme::MARGIN + 5.0f;   // Wi-Fi
  const float x2 = UiTheme::MARGIN + 13.0f;  // chip
  const float y = UiTheme::TOP + UiTheme::HEADER_H * 0.5f;

  float aw = glowAlpha(gWifiUntil, now);
  if (aw > 0.01f) {
    Paint p(UiTheme::ACCENT, aw);
    // three arcs opening upward, and the dot
    c.arc(x1, y + 1.6f, 4.2f, 3.14159265f, 6.28318530f, 0.85f, p);
    c.arc(x1, y + 1.6f, 2.7f, 3.14159265f, 6.28318530f, 0.85f, p);
    c.fillCircle(x1, y + 2.2f, 0.75f, p);
  }

  float ac = glowAlpha(gCpuUntil, now);
  if (ac > 0.01f) {
    Paint p(UiTheme::OK, ac);
    // the chip: a rounded body, a core and four pins
    c.roundRect(x2 - 3.0f, y - 3.0f, 6.0f, 6.0f, 1.0f, 0.8f, p);
    c.fillRect(x2 - 1.4f, y - 1.4f, 2.8f, 2.8f, p);
    c.fillRect(x2 - 2.0f, y - 4.4f, 0.7f, 1.5f, p);
    c.fillRect(x2 + 1.3f, y - 4.4f, 0.7f, 1.5f, p);
    c.fillRect(x2 - 2.0f, y + 2.9f, 0.7f, 1.5f, p);
    c.fillRect(x2 + 1.3f, y + 2.9f, 0.7f, 1.5f, p);
  }
}

}  // namespace NetActivity