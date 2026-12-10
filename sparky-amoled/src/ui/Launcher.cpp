#include "Launcher.h"
#include "../core/I18n.h"

#include <Arduino.h>

#include "../app/Registry.h"
#include "UiKit.h"
#include "UiTheme.h"

// =====================================================================================
// THE APP REGISTRY
//
// The list is the one the host registers (kApps in main.cpp): the launcher reads the
// order, the title, the icon and the visibility from it, so adding an app is one row
// there and nothing else. This file only draws and navigates.
// =====================================================================================

// ---------------------------------------------------------------------------------
int Launcher::visibleCount() const {
  int total = 0;
  const App *apps = AppRegistry::all(total);
  int n = 0;
  for (int i = 0; i < total; i++) n += apps[i].hidden ? 0 : 1;
  return n;
}

void Launcher::open() {
  open_ = true;
  drawn_ = false;
  openedAt_ = millis();
  hot_ = -1;
  // Start from the top every time: the launcher is short and the user expects to
  // find it where it was the first time.
  cursor_ = 0;
  scroll_ = 0;
  ensureCursorVisible();
}

void Launcher::move(int d) {
  int n = visibleCount();
  if (n <= 0) return;
  cursor_ = (cursor_ + d + n) % n;
  hot_ = cursor_;
  drawn_ = false;
  ensureCursorVisible();
}

void Launcher::activate() {
  int n = visibleCount();
  if (n <= 0) return;
  int total = 0;
  const App *apps = AppRegistry::all(total);
  int seen = -1;
  for (int i = 0; i < total; i++) {
    if (apps[i].hidden) continue;
    seen++;
    if (seen != cursor_) continue;
    // The launcher is a door: as soon as an entry is chosen it closes, so the
    // screen it opens is what the user sees (and the face comes back on exit).
    open_ = false;
    if (onOpen_) onOpen_(apps[i].id);
    return;
  }
}

int Launcher::rowAt(float x, float y) const {
  if (x < 0.0f || x > UiTheme::W) return -1;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const int rows = visibleCount();
  for (int k = 0; scroll_ + k < rows; k++) {
    // k is the row on the glass, the cursor counts from the first app: after a scroll
    // the two differ, and a tap used to select (and open) the wrong entry.
    float y0 = top + k * pitch;
    if (y0 + UiTheme::ROW_H_LG > UiTheme::LIST_BOTTOM) break;
    if (y >= y0 && y < y0 + UiTheme::ROW_H_LG) return scroll_ + k;
  }
  return -1;
}

void Launcher::ensureCursorVisible() {
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const float room = (UiTheme::LIST_BOTTOM - 2.0f) - top;
  int perPage = (int)(room / pitch);
  if (perPage < 1) perPage = 1;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + perPage) scroll_ = cursor_ - perPage + 1;
}

// ---------------------------------------------------------------------------------
void Launcher::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  if (s.touching) {
    int i = rowAt(s.touchX, s.touchY);
    hot_ = i;
  } else if (s.gesture == G_NONE) {
    // Keep the cursor highlighted when the finger is not on the glass.
    hot_ = cursor_;
  }

  if (s.gesture == G_SWIPE_UP || s.gesture == G_SWIPE_DOWN) {
    if ((uint32_t)(nowMs - lastSwipeMs_) >= UiTheme::SWIPE_COOLDOWN_MS) {
      lastSwipeMs_ = nowMs;
      move(s.gesture == G_SWIPE_UP ? 1 : -1);
    }
    return;
  }

  if (s.gesture == G_TAP) {
    int i = rowAt(s.gestureX, s.gestureY);
    if (i >= 0) {
      cursor_ = i;
      ensureCursorVisible();
      drawn_ = false;
      activate();
    }
  }
}

// ---------------------------------------------------------------------------------
void Launcher::draw(Canvas &c, uint32_t nowMs) {
  (void)nowMs;
  // The page is static except for the cursor: drawing it 20 times a second is
  // wasted work (32 ms of the 48 ms frame). Redraw only when something moves.
  int total = 0;
  const App *apps = AppRegistry::all(total);
  int visible = visibleCount();
  if (drawn_ && dCursor_ == cursor_ && dCount_ == visible && dHot_ == hot_) return;
  drawn_ = true;
  dCursor_ = cursor_;
  dCount_ = visible;
  dHot_ = hot_;
  UiKit::beginPage(c);

  char counter[12];
  snprintf(counter, sizeof(counter), "%d/%d", visible ? cursor_ + 1 : 0, visible);
  UiKit::header(c, "APP", counter);

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;

  int seen = -1;
  for (int i = 0; i < total; i++) {
    if (apps[i].hidden) continue;
    seen++;
    int row = seen - scroll_;
    if (row < 0) continue;
    float y = top + row * pitch;
    if (y > UiTheme::LIST_BOTTOM - UiTheme::ROW_H_LG) break;
    bool selected = (seen == cursor_ || seen == hot_);
    // The row is 19 FU (55 px) and the name is 20 px: the icon is what carries the
    // identity, so it gets the room the text does not need.
    UiKit::listRow(c, x, y, w, UiTheme::ROW_H_LG, appTitle(apps[i].id), nullptr, selected, apps[i].icon,
                   UiTheme::ACCENT, 1.0f, UiTheme::TEXT_MD);
  }

  UiKit::footer(c, "tap: apri");
}