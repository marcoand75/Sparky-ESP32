// Reusable pieces of the on-glass UI: page background, header, footer, list rows,
// icons, status dots and bars. The launcher, the information page, the settings and
// the two new screens are all built from these, so a change here moves everything.
#ifndef UI_UIKIT_H
#define UI_UIKIT_H

#include <stddef.h>
#include <stdint.h>

#include "../core/Canvas.h"
#include "UiTheme.h"

namespace UiKit {

// Icons are drawn with the primitives of Canvas: no font, no asset, no memory.
enum Icon : uint8_t {
  ICON_NONE = 0,
  ICON_INFO,
  ICON_SETTINGS,
  ICON_ASSISTANT,
  ICON_CHECK,
  ICON_ANDROID,
  ICON_MUSIC,
  ICON_SHUFFLE,
  ICON_PHOTO,
  ICON_NETWORK,
  ICON_NEWS,
  ICON_CAMERA,
  ICON_GAME,
  ICON_RADAR,
};

// Black page + a card-coloured surface from the top of the screen to the bottom.
void beginPage(Canvas &c);

// Title bar with a small accent tab; `right` is an optional counter on the right.
// The network badge is drawn by the shell (pushFrame), so no screen draws it itself.
void header(Canvas &c, const char *title, const char *right = nullptr);

// Centred hint at the bottom of the page (what the gestures do here).
// Every page uses the same facts, in the same order, so the glass always teaches the
// same thing: the page's own action, then that a long press is home. `hint` is the
// page-specific part, or null for the default "swipe: scroll". `y` overrides the
// default row (the full-bleed pages, e.g. the gallery, have their own strip).
void footer(Canvas &c, const char *hint = nullptr, float y = UiTheme::FOOTER_Y);

// Cut the END of `s` in place until it fits `maxW` at `scale`, marking the cut with "..".
// The 5x7 font is ASCII only, so a UTF-8 ellipsis is not an option (it prints as "???").
void elideTail(char *s, size_t cap, float maxW, int scale = UiTheme::TEXT_MD);

// Icon centred on (cx, cy) with radius r, in face units.
void icon(Canvas &c, int icon, float cx, float cy, float r, Rgb color, float alpha = 1.0f);

// One row of a list. `selected` paints the cursor; `value` is right-aligned.
// `textScale` is the type scale of the title: TEXT_MD for the dense lists (settings,
// diagnostics), TEXT_LG for the launcher, where there are few entries and the eye wants
// a word, not a line of 7-pixel type.
void listRow(Canvas &c, float x, float y, float w, float h, const char *title, const char *value,
             bool selected, int icon, Rgb valueColor = UiTheme::ACCENT, float alpha = 1.0f,
             int textScale = UiTheme::TEXT_MD);

// Row with a status dot instead of an icon (diagnostics, statuses).
void statusRow(Canvas &c, float x, float y, float w, float h, const char *title, const char *value,
               Rgb dotColor, bool selected, float alpha = 1.0f);

// Filled/unfilled dot.
void statusDot(Canvas &c, float cx, float cy, float r, Rgb color, float alpha = 1.0f);

// Horizontal bar, fill 0..1 (battery, volume).
void bar(Canvas &c, float x, float y, float w, float h, float fill, Rgb color, float alpha = 1.0f);

// A "back" chevron, used in headers of the sub-screens.
void backHint(Canvas &c, float x, float cy, float size, Rgb color, float alpha = 1.0f);

}  // namespace UiKit

#endif