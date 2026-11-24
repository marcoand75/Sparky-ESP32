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

float wifiLevel(uint32_t now) { return glowAlpha(gWifiUntil, now); }
float cpuLevel(uint32_t now) { return glowAlpha(gCpuUntil, now); }

void drawWifi(Canvas &c, float cx, float cy, uint32_t now) {
  float a = glowAlpha(gWifiUntil, now);
  if (a <= 0.01f) return;
  // Small and dim, like the rest of the band: it is a hint, not an alarm.
  Paint p(UiTheme::ACCENT, a * 0.8f);
  c.arc(cx, cy + 1.2f, 3.0f, 3.14159265f, 6.28318530f, 0.6f, p);
  c.arc(cx, cy + 1.2f, 1.9f, 3.14159265f, 6.28318530f, 0.6f, p);
  c.fillCircle(cx, cy + 1.6f, 0.5f, p);
}

void drawChip(Canvas &c, float cx, float cy, uint32_t now) {
  float a = glowAlpha(gCpuUntil, now);
  if (a <= 0.01f) return;
  Paint p(UiTheme::OK, a * 0.8f);
  c.roundRect(cx - 2.1f, cy - 2.1f, 4.2f, 4.2f, 0.7f, 0.6f, p);
  c.fillRect(cx - 1.0f, cy - 1.0f, 2.0f, 2.0f, p);
  c.fillRect(cx - 1.4f, cy - 3.1f, 0.5f, 1.0f, p);
  c.fillRect(cx + 0.9f, cy - 3.1f, 0.5f, 1.0f, p);
  c.fillRect(cx - 1.4f, cy + 2.1f, 0.5f, 1.0f, p);
  c.fillRect(cx + 0.9f, cy + 2.1f, 0.5f, 1.0f, p);
}

}  // namespace NetActivity
