#include "NetBadge.h"

#include <math.h>

#include "UiTheme.h"

namespace NetBadge {
namespace {

// The arcs: three, opening upward, the same shape as the Wi-Fi glyph.
// They are SMALL and DIM on purpose: the battery is the reference of the band (an icon
// informs, it does not shout), so the fan is drawn with the same visual weight.
const float ARC_R[3] = {1.15f, 2.3f, 3.45f};
const float kAlpha = 0.62f;         // the same as the battery
const float kStroke = 0.55f;        // thin, like the outline of the battery
const float kDot = 0.60f;           // the dot of the fan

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
  const float cx = right - 3.45f;  // the glyph is 6.9 face units wide
  const float cy = top + 3.55f;    // the dot of the fan
  uint16_t col = stateColor();
  NetState st = Net::state();

  if (st == NetState::FAILED) {
    // A cross, no arcs: the attempts are over.
    Paint p(col, kAlpha);
    c.thickLine(cx - 2.3f, top + 0.9f, cx + 2.3f, top + 5.6f, 0.7f, p);
    c.thickLine(cx - 2.3f, top + 5.6f, cx + 2.3f, top + 0.9f, 0.7f, p);
    return;
  }

  if (st == NetState::IDLE) {
    // No credentials: a dim fan, so the user knows the radio has nothing to join.
    Paint p(UiTheme::MUTED, kAlpha * 0.8f);
    for (int k = 0; k < 3; k++) {
      c.arc(cx, cy, ARC_R[k], -125, -55, kStroke, p);
    }
    c.fillCircle(cx, cy, kDot, p);
    return;
  }

  if (st == NetState::CONNECTED) {
    Paint p(col, kAlpha);
    for (int k = 0; k < 3; k++) {
      c.arc(cx, cy, ARC_R[k], -125, -55, kStroke, p);
    }
    c.fillCircle(cx, cy, kDot, p);
    return;
  }

  if (st == NetState::SCANNING) {
    // The arcs appear one by one, then a dot runs along them: it reads as "searching".
    uint32_t phase = (nowMs / 220) % 4;
    Paint dim(UiTheme::MUTED, kAlpha * 0.8f);
    for (int k = 0; k < 3; k++) {
      c.arc(cx, cy, ARC_R[k], -125, -55, kStroke, (uint32_t)k < phase ? Paint(col, kAlpha) : dim);
    }
    c.fillCircle(cx, cy, kDot, Paint(col, (phase >= 3) ? kAlpha : 0.3f));
    return;
  }

  // CONNECTING: the arcs fill up one by one, over and over.
  uint32_t phase = (nowMs / 260) % 4;
  Paint dim(UiTheme::MUTED, kAlpha * 0.8f);
  for (int k = 0; k < 3; k++) {
    c.arc(cx, cy, ARC_R[k], -125, -55, kStroke, (uint32_t)k < phase ? Paint(col, kAlpha) : dim);
  }
  c.fillCircle(cx, cy, kDot, Paint(col, (phase >= 3) ? kAlpha : 0.35f));
}

}  // namespace NetBadge