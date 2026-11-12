#include "Launcher.h"

#include <Arduino.h>

#include "UiKit.h"
#include "UiTheme.h"

// =====================================================================================
// THE APP REGISTRY
//
// Add an app: add one row here. The launcher reads the order, the title, the icon and
// the visibility from this table, so no other file has to change (except the host,
// which maps AppId to a screen the first time a new id appears).
// =====================================================================================
static const Launcher::Entry kRegistry[] = {
    {Launcher::APP_MUSIC, "MP3 player", UiKit::ICON_MUSIC, true},
    {Launcher::APP_GALLERY, "Foto", UiKit::ICON_PHOTO, true},
    {Launcher::APP_INFO, "Informazioni", UiKit::ICON_INFO, true},
    {Launcher::APP_SETTINGS, "Impostazioni", UiKit::ICON_SETTINGS, true},
    {Launcher::APP_ASSISTANT, "Assistente AI", UiKit::ICON_ASSISTANT, true},
    {Launcher::APP_DIAGNOSTICS, "Verifica globale", UiKit::ICON_CHECK, true},
};
static const int kRegistryCount = (int)(sizeof(kRegistry) / sizeof(kRegistry[0]));

const Launcher::Entry *Launcher::entries(int &count) {
  count = kRegistryCount;
  return kRegistry;
}

// ---------------------------------------------------------------------------------
int Launcher::visibleCount() const {
  int n = 0;
  for (int i = 0; i < kRegistryCount; i++)
    if (kRegistry[i].visible) n++;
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
  int seen = -1;
  for (int i = 0; i < kRegistryCount; i++) {
    if (!kRegistry[i].visible) continue;
    seen++;
    if (seen != cursor_) continue;
    // The launcher is a door: as soon as an entry is chosen it closes, so the
    // screen it opens is what the user sees (and the face comes back on exit).
    open_ = false;
    if (onOpen_) onOpen_(kRegistry[i].id);
    return;
  }
}

int Launcher::rowAt(float x, float y) const {
  if (x < 0.0f || x > UiTheme::W) return -1;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const int rows = visibleCount();
  for (int i = 0; i < rows; i++) {
    float y0 = top + (i - scroll_) * pitch;
    if (y >= y0 && y < y0 + UiTheme::ROW_H_LG) return i;
  }
  return -1;
}

void Launcher::ensureCursorVisible() {
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const float room = (UiTheme::BOTTOM - 2.0f) - top;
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
  int total = visibleCount();
  if (drawn_ && dCursor_ == cursor_ && dCount_ == total) return;
  drawn_ = true;
  dCursor_ = cursor_;
  dCount_ = total;
  UiKit::beginPage(c);

  
  char counter[12];
  snprintf(counter, sizeof(counter), "%d/%d", total ? cursor_ + 1 : 0, total);
  UiKit::header(c, "APP", counter);

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;

  int seen = -1;
  for (int i = 0; i < kRegistryCount; i++) {
    if (!kRegistry[i].visible) continue;
    seen++;
    int row = seen - scroll_;
    if (row < 0) continue;
    float y = top + row * pitch;
    if (y > UiTheme::BOTTOM - UiTheme::ROW_H_LG) break;
    bool selected = (seen == cursor_);
    UiKit::listRow(c, x, y, w, UiTheme::ROW_H_LG, kRegistry[i].title, nullptr, selected, kRegistry[i].icon);
  }

  UiKit::footer(c, "tap: apri  -  swipe: scorri");
}