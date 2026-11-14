#include "UiKit.h"

#include <math.h>
#include <stdio.h>

namespace UiKit {

void beginPage(Canvas &c) {
  c.clear();
  c.fillRect(0.0f, UiTheme::TOP, UiTheme::W, UiTheme::BOTTOM - UiTheme::TOP, Paint(UiTheme::BG));
}

void header(Canvas &c, const char *title, const char *right) {
  const float y = UiTheme::TOP;
  c.fillRect(0.0f, y, UiTheme::W, UiTheme::HEADER_H, Paint(UiTheme::SURFACE));
  c.fillRect(0.0f, y + UiTheme::HEADER_H - 0.7f, UiTheme::W, 0.7f, Paint(UiTheme::ACCENT, 0.85f));
  // Accent tab on the left: the visual "you are here" mark of every page.
  c.fillRoundRect(UiTheme::MARGIN, y + 4.0f, 2.0f, UiTheme::HEADER_H - 8.0f, 1.0f, Paint(UiTheme::ACCENT));

  // The type scale is 2.875 px per dot: TEXT_MD is 20 px tall (17 px per character), so
  // "IMPOSTAZIONI" is already 207 px of the 368 available. TEXT_LG (40 px tall, 34 px per
  // character) is for a two-character word, not for a title: at TEXT_LG the long titles
  // ran off the glass. The title stays at TEXT_MD, and the size comes from the page
  // (the cover, the rows), not from the font.
  const float th = Canvas::textHeight(UiTheme::TEXT_MD);
  const float ty = y + (UiTheme::HEADER_H - th) * 0.5f;
  c.text(UiTheme::MARGIN + 17.0f, ty, title, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  if (right && right[0]) {
    // The right-hand text stops before the badge slot: the network glyph is drawn after
    // the page (pushFrame), so anything here would be hidden behind it.
    float w = Canvas::textWidth(right, UiTheme::TEXT_MD);
    c.text(UiTheme::W - UiTheme::MARGIN - UiTheme::BADGE_W - w, ty, right, UiTheme::TEXT_MD,
           Paint(UiTheme::MUTED));
  }
}

void footer(Canvas &c, const char *hint, float fy) {
  // The same two facts on every page, in the same words: the page's own action and
  // that a long press is home. The gesture wording is the same everywhere, so the
  // glass always teaches the same thing.
  char text[96];
  if (hint && hint[0])
    snprintf(text, sizeof(text), "%s  -  hold: home", hint);
  else
    snprintf(text, sizeof(text), "swipe: scroll  -  hold: home");
  const float y = fy;
  c.fillRect(UiTheme::MARGIN, y - 3.0f, UiTheme::W - 2.0f * UiTheme::MARGIN, 0.4f, Paint(UiTheme::LINE));
  c.textCentered(UiTheme::W * 0.5f, y, text, UiTheme::TEXT_MD, Paint(UiTheme::MUTED, 0.9f));
}

// ---------------------------------------------------------------------------------
void statusDot(Canvas &c, float cx, float cy, float r, Rgb color, float alpha) {
  c.fillCircle(cx, cy, r, Paint(UiTheme::BG, alpha));
  c.fillCircle(cx, cy, r * 0.72f, Paint(color, alpha));
}

void bar(Canvas &c, float x, float y, float w, float h, float fill, Rgb color, float alpha) {
  c.fillRoundRect(x, y, w, h, h * 0.5f, Paint(UiTheme::LINE, alpha));
  float f = UiTheme::clamp01(fill);
  if (f > 0.01f) c.fillRoundRect(x, y, w * f, h, h * 0.5f, Paint(color, alpha));
}

void backHint(Canvas &c, float x, float cy, float size, Rgb color, float alpha) {
  // Two strokes forming a "<".
  c.thickLine(x + size * 0.35f, cy - size * 0.55f, x - size * 0.35f, cy, size * 0.28f, Paint(color, alpha));
  c.thickLine(x - size * 0.35f, cy, x + size * 0.35f, cy + size * 0.55f, size * 0.28f, Paint(color, alpha));
}

// ---------------------------------------------------------------------------------
// Icons: a few primitives each, readable at 9-11 FU across.
void icon(Canvas &c, int icon, float cx, float cy, float r, Rgb color, float alpha) {
  const Paint p(color, alpha);
  switch (icon) {
    case ICON_INFO: {
      c.fillCircle(cx, cy, r, Paint(color, alpha * 0.18f));
      c.ring(cx, cy, r, r * 0.22f, p);
      c.fillCircle(cx, cy - r * 0.42f, r * 0.14f, p);
      c.fillRoundRect(cx - r * 0.13f, cy - r * 0.12f, r * 0.26f, r * 0.58f, r * 0.12f, p);
      break;
    }
    case ICON_SETTINGS: {
      c.ring(cx, cy, r * 0.62f, r * 0.22f, p);
      for (int i = 0; i < 4; i++) {
        float a = i * 1.5707963f;  // 0, 90, 180, 270 degrees
        float co = cosf(a), si = sinf(a);
        c.fillRoundRect(cx + co * r * 0.78f - r * 0.16f, cy + si * r * 0.78f - r * 0.16f, r * 0.32f,
                        r * 0.32f, r * 0.08f, p);
      }
      break;
    }
    case ICON_ASSISTANT: {
      // A small face: the robot itself, reduced to a glyph.
      c.fillRoundRect(cx - r * 0.85f, cy - r * 0.7f, r * 1.7f, r * 1.4f, r * 0.45f, Paint(color, alpha * 0.20f));
      c.ring(cx, cy, r * 0.92f, r * 0.16f, p);
      c.fillCircle(cx - r * 0.34f, cy - r * 0.10f, r * 0.15f, p);
      c.fillCircle(cx + r * 0.34f, cy - r * 0.10f, r * 0.15f, p);
      c.thickLine(cx - r * 0.30f, cy + r * 0.38f, cx + r * 0.30f, cy + r * 0.38f, r * 0.16f, p);
      break;
    }
    case ICON_CHECK: {
      c.fillCircle(cx, cy, r, Paint(color, alpha * 0.18f));
      c.ring(cx, cy, r, r * 0.18f, p);
      c.thickLine(cx - r * 0.42f, cy + r * 0.02f, cx - r * 0.10f, cy + r * 0.36f, r * 0.26f, p);
      c.thickLine(cx - r * 0.10f, cy + r * 0.36f, cx + r * 0.46f, cy - r * 0.34f, r * 0.26f, p);
      break;
    }
    case ICON_ANDROID: {
      c.fillRoundRect(cx - r * 0.7f, cy - r * 0.35f, r * 1.4f, r * 1.05f, r * 0.3f, p);
      c.fillCircle(cx - r * 0.28f, cy - r * 0.05f, r * 0.09f, Paint(UiTheme::BG, alpha));
      c.fillCircle(cx + r * 0.28f, cy - r * 0.05f, r * 0.09f, Paint(UiTheme::BG, alpha));
      c.thickLine(cx - r * 0.5f, cy - r * 0.5f, cx - r * 0.75f, cy - r * 0.95f, r * 0.14f, p);
      c.thickLine(cx + r * 0.5f, cy - r * 0.5f, cx + r * 0.75f, cy - r * 0.95f, r * 0.14f, p);
      break;
    }
    case ICON_MUSIC: {
      // A note: head, stem, flag.
      c.fillEllipse(cx - r * 0.30f, cy + r * 0.42f, r * 0.38f, r * 0.30f, p);
      c.fillRect(cx - r * 0.02f, cy - r * 0.62f, r * 0.16f, r * 1.05f, p);
      c.fillTriangle(cx + r * 0.12f, cy - r * 0.62f, cx + r * 0.72f, cy - r * 0.40f, cx + r * 0.12f, cy - r * 0.18f, p);
      break;
    }
    case ICON_SHUFFLE: {
      // Two crossing arrows.
      c.thickLine(cx - r * 0.70f, cy - r * 0.45f, cx + r * 0.55f, cy + r * 0.45f, r * 0.18f, p);
      c.thickLine(cx - r * 0.70f, cy + r * 0.45f, cx + r * 0.55f, cy - r * 0.45f, r * 0.18f, p);
      c.fillTriangle(cx + r * 0.50f, cy - r * 0.68f, cx + r * 0.86f, cy - r * 0.30f, cx + r * 0.42f, cy - r * 0.24f, p);
      c.fillTriangle(cx + r * 0.50f, cy + r * 0.68f, cx + r * 0.86f, cy + r * 0.30f, cx + r * 0.42f, cy + r * 0.24f, p);
      break;
    }
    case ICON_PHOTO: {
      // A frame, a sun and a hill.
      c.fillRoundRect(cx - r * 0.9f, cy - r * 0.7f, r * 1.8f, r * 1.4f, r * 0.18f, Paint(color, alpha * 0.22f));
      c.ring(cx, cy, r * 0.92f, r * 0.12f, p);
      c.fillCircle(cx + r * 0.45f, cy - r * 0.30f, r * 0.16f, p);
      c.fillTriangle(cx - r * 0.65f, cy + r * 0.55f, cx - r * 0.05f, cy - r * 0.25f, cx + r * 0.20f, cy + r * 0.55f,
                     p);
      break;
    }
    case ICON_NETWORK: {
      // Three arcs opening upward and a dot: the same glyph as the status bar.
      for (int i = 0; i < 3; i++) {
        float rr = r * (0.45f + i * 0.28f);
        c.arc(cx, cy + r * 0.55f, rr, 3.14159265f * 1.15f, 3.14159265f * 1.85f, r * 0.13f, p);
      }
      c.fillCircle(cx, cy + r * 0.55f, r * 0.12f, p);
      break;
    }
    default:
      c.fillCircle(cx, cy, r * 0.7f, p);
      break;
  }
}

// ---------------------------------------------------------------------------------
static void rowBase(Canvas &c, float x, float y, float w, float h, bool selected, float alpha) {
  c.fillRoundRect(x, y, w, h, UiTheme::ROW_R, Paint(selected ? UiTheme::ROW_SEL : UiTheme::ROW, alpha));
  if (selected) {
    c.fillRoundRect(x + 0.6f, y + 2.0f, 1.5f, h - 4.0f, 0.75f, Paint(UiTheme::ACCENT, alpha));
  }
}

void listRow(Canvas &c, float x, float y, float w, float h, const char *title, const char *value, bool selected,
             int iconId, Rgb valueColor, float alpha, int textScale) {
  rowBase(c, x, y, w, h, selected, alpha);
  const float cy = y + h * 0.5f;
  const float r = h * 0.30f;
  const float iconCx = x + 5.5f + r;
  icon(c, iconId, iconCx, cy, r, selected ? UiTheme::ACCENT : UiTheme::MUTED, alpha);

  const float th = Canvas::textHeight(textScale);
  const float ty = cy - th * 0.5f;
  // The title is centred on the row: at TEXT_LG it is 14 px tall in a 19 FU row and the
  // old "cy - h/2" would put its feet below the card.
  const float tx = iconCx + r + 3.5f;
  c.text(tx, ty, title, textScale, Paint(UiTheme::TEXT, alpha));

  if (value && value[0]) {
    float vw = Canvas::textWidth(value, UiTheme::TEXT_MD);
    float vh = Canvas::textHeight(UiTheme::TEXT_MD);
    c.text(x + w - 4.0f - vw, cy - vh * 0.5f, value, UiTheme::TEXT_MD, Paint(valueColor, alpha));
  }
}

void statusRow(Canvas &c, float x, float y, float w, float h, const char *title, const char *value, Rgb dotColor,
               bool selected, float alpha) {
  rowBase(c, x, y, w, h, selected, alpha);
  const float cy = y + h * 0.5f;
  statusDot(c, x + 6.5f, cy, h * 0.16f, dotColor, alpha);

  const float th = Canvas::textHeight(UiTheme::TEXT_MD);
  const float ty = cy - th * 0.5f;
  c.text(x + 11.0f, ty, title, UiTheme::TEXT_MD, Paint(UiTheme::TEXT, alpha));
  if (value && value[0]) {
    float vw = Canvas::textWidth(value, UiTheme::TEXT_MD);
    c.text(x + w - 4.0f - vw, ty, value, UiTheme::TEXT_MD, Paint(dotColor, alpha));
  }
}

}  // namespace UiKit