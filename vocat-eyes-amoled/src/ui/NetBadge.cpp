#include "NetBadge.h"

#include <math.h>

#include "UiTheme.h"

namespace NetBadge {
namespace {

// The arcs: three, opening upward, the same shape as the Wi-Fi glyph.
const float ARC_R[3] = {1.5f, 3.0f, 4.5f};

// 24-bit colours (Rgb): a uint16_t here would truncate them (0x35E07A -> 0xE07A).
Rgb stateColor() {
  switch (Net::state()) {
    case NetState::CONNECTED: return 0x35E07A;  // green
    case NetState::CONNECTING: return 0xF5A524;  // amber
    case NetState::SCANNING: return 0x4C9AFF;    // blue
    case NetState::FAILED: return 0xE5484D;      // red
    default: return UiTheme::MUTED;            // no credentials
  }
}

}  // namespace

Rgb color() { return stateColor(); }

void draw(Canvas &c, float right, float top, uint32_t nowMs) {
  const float cx = right - 4.5f;   // the glyph is 9 face units wide
  const float cy = top + 4.6f;     // the dot of the fan
  uint16_t col = stateColor();
  NetState st = Net::state();

  if (st == NetState::FAILED) {
    // A cross, no arcs: the attempts are over.
    Paint p(col);
    c.thickLine(cx - 3.0f, top + 1.0f, cx + 3.0f, top + 7.0f, 1.0f, p);
    c.thickLine(cx - 3.0f, top + 7.0f, cx + 3.0f, top + 1.0f, 1.0f, p);
    return;
  }

  if (st == NetState::IDLE) {
    // No credentials: a dim fan, so the user knows the radio has nothing to join.
    Paint p(UiTheme::MUTED);
    for (int k = 0; k < 3; k++) {
      float r = ARC_R[k];
      c.arc(cx, cy, r, -125, -55, 0.7f, p);
    }
    c.fillCircle(cx, cy, 0.7f, p);
    return;
  }

  if (st == NetState::CONNECTED) {
    Paint p(col);
    for (int k = 0; k < 3; k++) {
      float r = ARC_R[k];
      c.arc(cx, cy, r, -125, -55, 0.8f, p);
    }
    c.fillCircle(cx, cy, 0.9f, p);
    return;
  }

  if (st == NetState::SCANNING) {
    // The arcs appear one by one, then a dot runs along them: it reads as "searching".
    uint32_t phase = (nowMs / 220) % 4;
    Paint dim(UiTheme::MUTED);
    for (int k = 0; k < 3; k++) {
      float r = ARC_R[k];
      c.arc(cx, cy, r, -125, -55, 0.7f, (uint32_t)k < phase ? Paint(col) : dim);
    }
    c.fillCircle(cx, cy, 0.7f, Paint(col, (phase >= 3) ? 1.0f : 0.4f));
    return;
  }

  // CONNECTING: the arcs fill up one by one, over and over.
  uint32_t phase = (nowMs / 260) % 4;
  Paint dim(UiTheme::MUTED);
  for (int k = 0; k < 3; k++) {
    float r = ARC_R[k];
    c.arc(cx, cy, r, -125, -55, 0.8f, (uint32_t)k < phase ? Paint(col) : dim);
  }
  c.fillCircle(cx, cy, 0.9f, Paint(col, (phase >= 3) ? 1.0f : 0.5f));
}

}  // namespace NetBadge