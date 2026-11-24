#include "MicIcon.h"

#include <math.h>

#include "../core/MathUtil.h"

namespace MicIcon {

// The microphone replaces the confirm button on the home page, so it is drawn in
// the middle of the bottom bar: it must be seen and touched without aiming, but it is
// an icon, not a button — a bit smaller than before so it does not dominate the bar.
const float S = 1.7f;  // scale of the capsule drawing

bool hit(float x, float y) {
  float dx = x - X, dy = y - Y;
  return dx * dx + dy * dy <= HIT_R * HIT_R;
}

void draw(Canvas &c, Talk::State state, uint32_t nowMs, bool always, bool recording) {
  float t = nowMs * 0.001f;
  Rgb color = INK_DARK;
  float alpha = 1.0f;
  if (recording) {
    // The push-to-talk: the microphone lights up (red, breathing) while it records, in
    // every assistant mode. It is the same icon: no new one is drawn.
    color = 0xE5484D;  // red
    alpha = 0.55f + 0.45f * sinf(t * 8.0f);
  } else {
    switch (state) {
      case Talk::OFF: break;
      case Talk::CONNECTING:
        color = INK_SKY;
        alpha = 0.55f + 0.45f * sinf(t * 6.0f);  // blinks while it connects
        break;
      case Talk::LISTENING: color = INK_CYAN; break;
      case Talk::SPEAKING: color = INK_ORANGE; break;
    }
  }

  if (state == Talk::OFF && always && !recording) alpha = 0.35f;  // the idle mic, dimmed
  if (state != Talk::OFF || recording) {
    // Soft breathing halo behind the mic.
    float r = 7.5f * S + 1.0f * sinf(t * 3.0f);
    c.fillCircle(X, Y, r, Paint(color, 0.18f * alpha));

    // Listening cue: three arcs marching outward.
    if (state == Talk::LISTENING || recording) {
      const int N_RINGS = 3;
      for (int i = 0; i < N_RINGS; i++) {
        float phase = fmodf(t * 1.4f + (float)i * 0.33f, 1.0f);
        float ring_r = 9.0f * S + phase * 9.0f * S;
        float ring_a = (1.0f - phase) * 0.22f * alpha;
        if (ring_a < 0.01f) continue;
        c.arc(X, Y, ring_r, -0.3f, 3.44f, 1.1f * S, Paint(color, ring_a));
      }
    }
  }

  Paint p(color, alpha);
  // the capsule
  c.fillCircle(X, Y - 3.6f * S, 1.7f * S, p);
  c.fillCircle(X, Y - 0.4f * S, 1.7f * S, p);
  c.fillRect(X - 1.7f * S, Y - 3.6f * S, 3.4f * S, 3.2f * S, p);
  // the holder, the stem and the foot
  c.arc(X, Y - 0.6f * S, 3.3f * S, 0.0f, 3.14159265f, 0.9f * S, p);
  c.thickLine(X, Y + 2.7f * S, X, Y + 4.6f * S, 0.9f * S, p);
  c.thickLine(X - 2.0f * S, Y + 4.7f * S, X + 2.0f * S, Y + 4.7f * S, 0.9f * S, p);
}

}  // namespace MicIcon