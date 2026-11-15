#include "BattBadge.h"

#include <stdio.h>

#include "UiTheme.h"

namespace BattBadge {

void draw(Canvas &c, const BatteryState &b, float x, float y) {
  if (!b.valid) return;

  // The cell: 11 x 5.5 FU, a cap on the right, the fill proportional to the charge.
  // No glyph over the cell: at 17 px a lightning bolt turns into a blob, and the colour
  // (accent while charging) says it better.
  const float w = 11.0f, h = 5.5f;
  Rgb ink = UiTheme::OK;
  if (b.charging) ink = UiTheme::ACCENT;
  else if (b.percent <= 15) ink = UiTheme::ERR;
  else if (b.percent <= 40) ink = UiTheme::WARN;

  c.roundRect(x, y, w, h, 1.3f, 0.9f, Paint(ink, 0.90f));
  c.fillRect(x + w + 0.7f, y + h * 0.32f, 1.2f, h * 0.36f, Paint(ink, 0.90f));
  float fillW = (w - 2.4f) * (b.percent / 100.0f);
  if (fillW > 0.5f) c.fillRect(x + 1.2f, y + 1.2f, fillW, h - 2.4f, Paint(ink, 0.95f));

  // The number, right after the cell.
  char t[8];
  snprintf(t, sizeof(t), "%u%%", (unsigned)b.percent);
  c.text(x + w + 3.2f, y - 0.7f, t, UiTheme::TEXT_MD, Paint(ink, 0.95f));
}

}  // namespace BattBadge
