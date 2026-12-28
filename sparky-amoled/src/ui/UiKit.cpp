#include "UiKit.h"

#include <math.h>
#include <stdio.h>
#include <cstring>

namespace UiKit {

namespace {

// The 5x7 font is ASCII only: Canvas::text() turns every byte outside 0x20..0x7E
// into '?', so a UTF-8 ellipsis would print as three question marks and be measured
// three cells wide. Every cut in this file is therefore marked with two dots.
//
// fitTail() shortens the END of a string, fitHead() keeps the end (right-aligned
// values such as "12 MB" keep the unit).
void fitTail(char *s, size_t cap, float maxW, int scale) {
  if (maxW <= 0.0f || Canvas::textWidth(s, scale) <= maxW) return;
  size_t n = strlen(s);
  char t[96];
  while (n > 1) {
    snprintf(t, sizeof(t), "%.*s..", (int)(n - 1), s);
    if (Canvas::textWidth(t, scale) <= maxW) {
      snprintf(s, cap, "%s", t);
      return;
    }
    n--;
  }
  s[0] = 0;
}

void fitHead(char *s, size_t cap, float maxW, int scale) {
  if (maxW <= 0.0f || Canvas::textWidth(s, scale) <= maxW) return;
  size_t n = strlen(s);
  char t[96];
  while (n > 1) {
    snprintf(t, sizeof(t), "..%s", s + (strlen(s) - (n - 1)));
    if (Canvas::textWidth(t, scale) <= maxW) {
      snprintf(s, cap, "%s", t);
      return;
    }
    n--;
  }
  s[0] = 0;
}

}  // namespace

void beginPage(Canvas &c) {
  c.clear();
  c.fillRect(0.0f, UiTheme::TOP, UiTheme::W, UiTheme::BOTTOM - UiTheme::TOP, Paint(UiTheme::BG));
}

void header(Canvas &c, const char *title, const char *right) {
  const float y = UiTheme::TOP;
  c.fillRect(0.0f, y, UiTheme::W, UiTheme::HEADER_H, Paint(UiTheme::SURFACE));
  c.fillRect(0.0f, y + UiTheme::HEADER_H - 0.5f, UiTheme::W, 0.5f, Paint(UiTheme::LINE));
  // Accent pill on the left: the visual "you are here" mark of every page.
  c.fillRoundRect(UiTheme::MARGIN, y + 3.5f, 2.2f, UiTheme::HEADER_H - 7.0f, 1.1f, Paint(UiTheme::ACCENT));

  const float th = Canvas::textHeight(UiTheme::TEXT_MD);
  const float ty = y + (UiTheme::HEADER_H - th) * 0.5f;
  const float titleX = UiTheme::MARGIN + 6.0f;
  const char *drawTitle = title;
  char titleFit[48];
  if (right && right[0]) {
    // The right-hand text stops before the badge slot: the network glyph is drawn after
    // the page (pushFrame), so anything here would be hidden behind it.
    float w = Canvas::textWidth(right, UiTheme::TEXT_MD);
    float rx = UiTheme::W - UiTheme::MARGIN - UiTheme::STATUS_RESERVE - w;
    c.fillRoundRect(rx - 2.5f, ty - 1.5f, w + 5.0f, th + 3.0f, 2.5f, Paint(UiTheme::ROW, 0.9f));
    c.text(rx, ty, right, UiTheme::TEXT_MD, Paint(UiTheme::ACCENT, 0.9f));
    float titleMax = rx - 4.0f - titleX;
    if (Canvas::textWidth(title, UiTheme::TEXT_MD) > titleMax) {
      snprintf(titleFit, sizeof(titleFit), "%s", title);
      fitTail(titleFit, sizeof(titleFit), titleMax, UiTheme::TEXT_MD);
      drawTitle = titleFit;
    }
  }
  c.text(titleX, ty, drawTitle, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
}

void elideTail(char *s, size_t cap, float maxW, int scale) { fitTail(s, cap, maxW, scale); }

void footer(Canvas &c, const char *hint, float fy) {
  // Two facts, always in the same place: the page's own action on the left, and the
  // gesture that goes home on the right. They live on separate sides because the
  // one-line version ("tap: apri  -  hold: home", 24 characters) is wider than the
  // glass and every page ended up showing a cut word. Splitting them means the page
  // hint can be cut on its own and the gesture is never lost.
  const float y = fy;
  c.fillRect(UiTheme::MARGIN, y - 3.0f, UiTheme::W - 2.0f * UiTheme::MARGIN, 0.4f, Paint(UiTheme::LINE));

  // Right: "hold" and a small house (roof over the walls), the same on every page.
  const char *hold = "hold";
  const float holdW = Canvas::textWidth(hold, UiTheme::TEXT_MD);
  const float gw = 6.4f, gap = 2.0f;
  const float glyphX = UiTheme::W - UiTheme::MARGIN - gw;
  const float holdX = glyphX - gap - holdW;
  const Rgb ink = UiTheme::MUTED;
  c.text(holdX, y, hold, UiTheme::TEXT_MD, Paint(ink, 0.85f));
  const float gy = y + 3.6f;
  c.fillTriangle(glyphX, gy, glyphX + gw * 0.5f, gy - 3.6f, glyphX + gw, gy, Paint(ink, 0.85f));
  c.fillRect(glyphX + gw * 0.17f, gy - 0.6f, gw * 0.66f, 3.8f, Paint(ink, 0.85f));

  // Left: the page's own action, cut with ".." when the label is long. A page that
  // says nothing gets the generic one; an empty string means "no hint".
  if (!hint) hint = "swipe: rows";  // fits the left slot at 1x; "scroll" did not
  if (hint[0]) {
    float maxW = holdX - 6.0f - UiTheme::MARGIN;
    char text[64];
    snprintf(text, sizeof(text), "%s", hint);
    fitTail(text, sizeof(text), maxW, UiTheme::TEXT_MD);
    c.text(UiTheme::MARGIN, y, text, UiTheme::TEXT_MD, Paint(ink, 0.95f));
  }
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
    case ICON_CAMERA: {
      // A camera: the body, the lens and the flash.
      c.fillRoundRect(cx - r * 0.80f, cy - r * 0.50f, r * 1.60f, r * 1.05f, r * 0.22f, p);
      c.fillRect(cx - r * 0.30f, cy - r * 0.66f, r * 0.60f, r * 0.20f, p);
      c.fillCircle(cx, cy, r * 0.34f, Paint(UiTheme::BG, alpha));
      c.fillCircle(cx, cy, r * 0.20f, p);
      c.fillCircle(cx + r * 0.55f, cy - r * 0.30f, r * 0.07f, Paint(UiTheme::BG, alpha));
      break;
    }
    case ICON_NEWS: {
      // A newspaper: the sheet with a headline block and three text lines.
      c.fillRoundRect(cx - r * 0.75f, cy - r * 0.62f, r * 1.5f, r * 1.30f, r * 0.18f, p);
      c.fillRect(cx - r * 0.55f, cy - r * 0.44f, r * 0.55f, r * 0.34f, Paint(UiTheme::BG, alpha));
      c.fillRect(cx - r * 0.55f, cy - r * 0.02f, r * 1.10f, r * 0.12f, Paint(UiTheme::BG, alpha));
      c.fillRect(cx - r * 0.55f, cy + r * 0.16f, r * 1.10f, r * 0.12f, Paint(UiTheme::BG, alpha));
      c.fillRect(cx - r * 0.55f, cy + r * 0.34f, r * 0.70f, r * 0.12f, Paint(UiTheme::BG, alpha));
      break;
    }
    case ICON_GAME: {
      // A handheld console: the body, the small screen, the cross and the two buttons.
      c.fillRoundRect(cx - r * 0.72f, cy - r * 0.92f, r * 1.44f, r * 1.84f, r * 0.26f, p);
      c.fillRect(cx - r * 0.44f, cy - r * 0.72f, r * 0.88f, r * 0.56f, Paint(UiTheme::BG, alpha));
      c.fillRect(cx - r * 0.52f, cy + r * 0.10f, r * 0.62f, r * 0.16f, Paint(UiTheme::BG, alpha));
      c.fillRect(cx - r * 0.31f, cy - r * 0.11f, r * 0.16f, r * 0.62f, Paint(UiTheme::BG, alpha));
      c.fillCircle(cx + r * 0.34f, cy + r * 0.20f, r * 0.09f, Paint(UiTheme::BG, alpha));
      c.fillCircle(cx + r * 0.55f, cy + r * 0.38f, r * 0.09f, Paint(UiTheme::BG, alpha));
      break;
    }
    case ICON_RADAR: {
      // Concentric radar rings, sweep line and target blip.
      c.ring(cx, cy, r * 0.92f, r * 0.14f, p);
      c.ring(cx, cy, r * 0.52f, r * 0.12f, Paint(color, alpha * 0.7f));
      c.thickLine(cx, cy, cx + r * 0.65f, cy - r * 0.58f, r * 0.15f, p);
      c.fillCircle(cx, cy, r * 0.14f, p);
      c.fillCircle(cx + r * 0.36f, cy - r * 0.32f, r * 0.13f, p);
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
  c.roundRect(x, y, w, h, UiTheme::ROW_R, 0.45f,
              Paint(selected ? UiTheme::ACCENT : UiTheme::LINE, alpha * (selected ? 0.55f : 0.45f)));
  if (selected) {
    c.fillRoundRect(x + 1.0f, y + 2.4f, 1.6f, h - 4.8f, 0.8f, Paint(UiTheme::ACCENT, alpha));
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

  // The value gets whatever room is left after the title, and the title whatever is
  // left after the value: neither may run into the other. A value that cannot fit is
  // cut at the end ("gemini-2.0-flash-exp" -> "gemini.."), never pushed off the card
  // (it used to start at negative x and land on top of the label).
  const float rightEdge = x + w - 4.0f;
  const char *drawValue = value;
  char valueFit[40];
  float valueW = 0.0f;
  if (value && value[0]) {
    valueW = Canvas::textWidth(value, UiTheme::TEXT_MD);
    float maxValue = rightEdge - tx - Canvas::textWidth(title, textScale) - 2.0f;
    if (maxValue < 26.0f) maxValue = 26.0f;  // keep at least a few characters
    if (valueW > maxValue) {
      snprintf(valueFit, sizeof(valueFit), "%s", value);
      fitTail(valueFit, sizeof(valueFit), maxValue, UiTheme::TEXT_MD);
      drawValue = valueFit;
      valueW = Canvas::textWidth(valueFit, UiTheme::TEXT_MD);
    }
  }
  float valueX = rightEdge - valueW;

  float titleMax = valueX - tx - 2.0f;
  if (titleMax < 4.0f) titleMax = 4.0f;
  const char *drawTitle = title;
  char titleFit[48];
  if (Canvas::textWidth(title, textScale) > titleMax) {
    snprintf(titleFit, sizeof(titleFit), "%s", title);
    fitTail(titleFit, sizeof(titleFit), titleMax, textScale);
    drawTitle = titleFit;
  }

  c.text(tx, ty, drawTitle, textScale, Paint(UiTheme::TEXT, alpha));

  if (drawValue && drawValue[0]) {
    float vh = Canvas::textHeight(UiTheme::TEXT_MD);
    c.text(valueX, cy - vh * 0.5f, drawValue, UiTheme::TEXT_MD, Paint(valueColor, alpha));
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
    float vh = Canvas::textHeight(UiTheme::TEXT_MD);
    float valueX = x + w - 4.0f - vw;

    // Never let the value overwrite the label: if there is no room, cut the value
    // from the left and mark it with "..".
    float labelW = Canvas::textWidth(title, UiTheme::TEXT_MD);
    float labelRight = x + 11.0f + labelW;
    const char *drawValue = value;
    char valueFit[32];
    if (valueX < labelRight + 2.0f) {
      float avail = (x + w - 4.0f) - (labelRight + 2.0f);
      if (avail > 12.0f) {
        snprintf(valueFit, sizeof(valueFit), "%s", value);
        fitHead(valueFit, sizeof(valueFit), avail, UiTheme::TEXT_MD);
        drawValue = valueFit;
        vw = Canvas::textWidth(drawValue, UiTheme::TEXT_MD);
        valueX = x + w - 4.0f - vw;
      }
    }
    c.text(valueX, ty, drawValue, UiTheme::TEXT_MD, Paint(dotColor, alpha));
  }
}

}  // namespace UiKit