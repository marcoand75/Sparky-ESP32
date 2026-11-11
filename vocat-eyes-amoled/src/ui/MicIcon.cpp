#include "MicIcon.h"

#include <math.h>

#include "../core/MathUtil.h"

namespace MicIcon {

bool hit(float x, float y) {
  float dx = x - X, dy = y - Y;
  return dx * dx + dy * dy <= HIT_R * HIT_R;
}

void draw(Canvas &c, Talk::State state, uint32_t nowMs) {
  float t = nowMs * 0.001f;
  Rgb color = INK_DARK;
  float alpha = 1.0f;
  switch (state) {
    case Talk::OFF: break;
    case Talk::CONNECTING:
      color = INK_SKY;
      alpha = 0.55f + 0.45f * sinf(t * 6.0f);  // blinks while it connects
      break;
    case Talk::LISTENING: color = INK_CYAN; break;
    case Talk::SPEAKING: color = INK_ORANGE; break;
  }
  if (state != Talk::OFF) {
    // Soft breathing halo behind the mic.
    float r = 7.5f + 1.0f * sinf(t * 3.0f);
    c.fillCircle(X, Y, r, Paint(color, 0.18f * alpha));

    // ---- listening visual cue: expanding concentric arcs --------------------
    // Only when actively listening (not speaking): three arcs whose centres
    // march outward from the mic.  Alpha decays with distance so they look
    // like a sonar ping.  When the state is SPEAKING we skip this — the user
    // already sees an orange mic and the face is talking.
    if (state == Talk::LISTENING) {
      const int N_RINGS = 3;
      for (int i = 0; i < N_RINGS; i++) {
        // Phase advances uniformly; each ring starts later than the previous.
        float phase = fmodf(t * 1.4f + (float)i * 0.33f, 1.0f);  // 0..1 per ring period
        float ring_r = 9.0f + phase * 9.0f;                      // 9 .. 18 FU radius
        float ring_a = (1.0f - phase) * 0.22f * alpha;          // fades out as it grows
        if (ring_a < 0.01f) continue;
        // Draw an open arc (skip the bottom so it looks like a signal radiating upward/outward).
        c.arc(X, Y, ring_r, -0.3f, 3.44f, 1.1f, Paint(color, ring_a));
      }
    }
  }
  Paint p(color, alpha);
  // the capsule
  c.fillCircle(X, Y - 3.6f, 1.7f, p);
  c.fillCircle(X, Y - 0.4f, 1.7f, p);
  c.fillRect(X - 1.7f, Y - 3.6f, 3.4f, 3.2f, p);
  // the holder, the stem and the foot
  c.arc(X, Y - 0.6f, 3.3f, 0.0f, 3.14159265f, 0.9f, p);
  c.thickLine(X, Y + 2.7f, X, Y + 4.6f, 0.9f, p);
  c.thickLine(X - 2.0f, Y + 4.7f, X + 2.0f, Y + 4.7f, 0.9f, p);
}

}  // namespace MicIcon