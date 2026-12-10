#include "StatusBar.h"

#include <stdio.h>

#include "NetActivity.h"
#include "NetBadge.h"
#include "UiTheme.h"

extern bool gLowPower;      // owned by the shell (main.cpp)
extern Settings settings;   // the one configuration of the firmware

namespace StatusBar {
namespace {

// Everything is laid out from the band centre: items of different shapes still line up.
const float kGap = 4.0f;

void drawBattery(Canvas &c, const BatteryState &b, float x, float cy) {
  if (!b.valid) return;
  const float w = 11.0f, h = 5.8f;
  Rgb ink = UiTheme::OK;
  if (b.charging) ink = UiTheme::ACCENT;
  else if (b.percent <= 15) ink = UiTheme::ERR;
  else if (b.percent <= 40) ink = UiTheme::WARN;
  // Transparent on purpose: the bar is information, not an alarm.
  const float a = 0.62f;

  float y = cy - h * 0.5f;
  c.roundRect(x, y, w, h, 1.3f, 0.8f, Paint(ink, a));
  c.fillRect(x + w + 0.6f, y + h * 0.33f, 1.1f, h * 0.34f, Paint(ink, a));
  float fillW = (w - 2.2f) * (b.percent / 100.0f);
  if (fillW > 0.5f) c.fillRect(x + 1.1f, y + 1.1f, fillW, h - 2.2f, Paint(ink, a + 0.10f));

  char t[8];
  snprintf(t, sizeof(t), "%u%%", (unsigned)b.percent);
  // 2 px per font pixel instead of 3 (TEXT_MD): the percentage is 10x14 px and stays next
  // to the icon without stealing the band. 7 rows * 2 px = 14 px = 4.9 FU, so the top is
  // 2.45 FU above the centre to keep it vertically centred.
  float tx = c.textDot(x + w + 3.0f, cy - 2.45f, t, 2, Paint(ink, a));
  // The estimated time left, right after the percentage, only when the pack is really
  // running the robot (no USB, not charging) and only if the bar shows the battery.
  // Dimmer than the percentage: it is a hint ("~"), the charge is the number that counts.
  int eta = batteryEtaMin(b);
  if (eta > 0) {
    char e[12];
    if (eta >= 60) snprintf(e, sizeof(e), "%uh%02u", (unsigned)(eta / 60), (unsigned)(eta % 60));
    else snprintf(e, sizeof(e), "%um", (unsigned)eta);
    c.textDot(tx + 1.6f, cy - 2.45f, e, 2, Paint(ink, a * 0.72f));
  }
}

// A leaf: the low-power state. Two arcs make the blade, a line the stem.
void drawLeaf(Canvas &c, float x, float cy, uint32_t nowMs) {
  // A slow breath while the robot saves power: it says "alive, but resting".
  float a = 0.55f + 0.15f * (float)((nowMs / 700) % 2);
  c.arc(x, cy + 1.6f, 3.4f, 3.14159265f * 1.10f, 3.14159265f * 1.95f, 0.9f,
        Paint(UiTheme::OK, a));
  c.arc(x - 0.4f, cy + 1.6f, 2.2f, 3.14159265f * 1.10f, 3.14159265f * 1.85f, 0.8f,
        Paint(UiTheme::OK, a * 0.8f));
  c.thickLine(x + 1.0f, cy - 1.2f, x - 1.2f, cy + 2.2f, 0.8f, Paint(UiTheme::OK, a));
}

}  // namespace

void draw(Canvas &c, const BatteryState &b, bool full, uint32_t nowMs) {
  const Settings &s = settings;
  const float cy = UiTheme::TOP + UiTheme::HEADER_H * 0.5f;
  const float right = UiTheme::W - UiTheme::MARGIN;

  // ---- the right cluster, built from the right edge to the left ------------------
  // Everything here is small and dim like the battery: the band is information, not a
  // dashboard of alarms (the fan is 6.9 FU wide, the activity icons are 6 and 5).
  float x = right;
  if (s.statusNet) {
    NetBadge::draw(c, x, UiTheme::TOP + (UiTheme::HEADER_H - 6.9f) * 0.5f, nowMs);
    x -= 6.9f + kGap;
  }
  if (s.statusActivity) {
    float ac = NetActivity::wifiLevel(nowMs);
    if (ac > 0.01f) {
      NetActivity::drawWifi(c, x - 3.0f, cy - 0.9f, nowMs);
      x -= 6.0f + kGap * 0.5f;
    }
    float cc = NetActivity::cpuLevel(nowMs);
    if (cc > 0.01f) {
      NetActivity::drawChip(c, x - 2.1f, cy, nowMs);
      x -= 4.4f + kGap * 0.5f;
    }
  }
  if (s.statusPower && gLowPower) {
    drawLeaf(c, x - 2.4f, cy, nowMs);
    x -= 5.4f;
  }

  // ---- the battery, top left (home only: a page has its title there) -------------
  if (full && s.statusBattery) drawBattery(c, b, UiTheme::MARGIN, cy);
}

}  // namespace StatusBar
