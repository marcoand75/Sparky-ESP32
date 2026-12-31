// Bruce apps sub-menu: a launcher entry that contains every Bruce app.
// See BruceAppsScreen.h for the contract.
#include "BruceAppsScreen.h"

#include <Arduino.h>

#include "../app/Registry.h"
#include "../core/I18n.h"
#include "UiKit.h"
#include "UiTheme.h"

// ---------------------------------------------------------------------------------
const BruceAppEntry kBruceApps[] = {
    {APP_BLE_SCANNER, "BLE Scanner", "ble", UiKit::ICON_NETWORK},
#if CSI_RADAR_ENABLE
    {APP_CSI_RADAR, "CSI Radar", "radar", UiKit::ICON_RADAR},
#endif
    // The Wi-Fi setup is a hidden app (the settings open it): from here it is one tap
    // away, next to the BLE scanner. Both are the tools of the radio.
    {APP_WIFI, "Wi-Fi", "wifi", UiKit::ICON_NETWORK},
    // Add more Bruce apps here as they are implemented.
};
const int kBruceAppCount = (int)(sizeof(kBruceApps) / sizeof(kBruceApps[0]));

BruceAppsScreen::BruceAppsScreen() {}

void BruceAppsScreen::begin(OpenFn onOpen) { onOpen_ = onOpen; }

void BruceAppsScreen::open() {
  open_ = true;
  drawn_ = false;
  openedAt_ = millis();
  hot_ = -1;
  cursor_ = 0;
  scroll_ = 0;
  ensureCursorVisible();
}

int BruceAppsScreen::visibleCount() const { return kBruceAppCount; }

int BruceAppsScreen::rowAt(float x, float y) const {
  if (x < 0.0f || x > UiTheme::W) return -1;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const int rows = visibleCount();
  for (int k = 0; scroll_ + k < rows; k++) {
    float y0 = top + k * pitch;
    if (y0 + UiTheme::ROW_H_LG > UiTheme::LIST_BOTTOM) break;
    if (y >= y0 && y < y0 + UiTheme::ROW_H_LG) return scroll_ + k;
  }
  return -1;
}

void BruceAppsScreen::ensureCursorVisible() {
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const float room = (UiTheme::LIST_BOTTOM - 2.0f) - top;
  int perPage = (int)(room / pitch);
  if (perPage < 1) perPage = 1;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + perPage) scroll_ = cursor_ - perPage + 1;
}

void BruceAppsScreen::move(int d) {
  int n = visibleCount();
  if (n <= 0) return;
  cursor_ = (cursor_ + d + n) % n;
  hot_ = cursor_;
  drawn_ = false;
  ensureCursorVisible();
}

void BruceAppsScreen::activate() {
  int n = visibleCount();
  if (n <= 0) return;
  const BruceAppEntry &e = kBruceApps[cursor_];
  const App *cur = AppRegistry::active();
  if (cur && cur->id == e.id) {
    // The app is already active: close the sub-menu (back to the launcher).
    close();
    return;
  }
  open_ = false;
  if (onOpen_) onOpen_(e.id);
}

void BruceAppsScreen::back() { close(); }

void BruceAppsScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  if (s.touching) {
    int i = rowAt(s.touchX, s.touchY);
    hot_ = i;
  } else if (s.gesture == G_NONE) {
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

void BruceAppsScreen::draw(Canvas &c, uint32_t /*nowMs*/) {
  const BruceAppEntry *entries = kBruceApps;
  int visible = visibleCount();
  if (drawn_ && dCursor_ == cursor_ && dCount_ == visible) return;
  drawn_ = true;
  dCursor_ = cursor_;
  dCount_ = visible;
  UiKit::beginPage(c);

  char counter[12];
  snprintf(counter, sizeof(counter), "%d/%d", visible ? cursor_ + 1 : 0, visible);
  UiKit::header(c, T(Str::TITLE_NET_TOOLS), counter);

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;

  int seen = -1;
  for (int i = 0; i < visible; i++) {
    seen++;
    int row = seen - scroll_;
    if (row < 0) continue;
    float y = top + row * pitch;
    if (y > UiTheme::LIST_BOTTOM - UiTheme::ROW_H_LG) break;
    bool selected = (seen == cursor_);
    const App *cur = AppRegistry::active();
    bool active = (cur && cur->id == entries[i].id);
    // Value text: "attiva" if the app is on the glass, "API" if it has one.
    char value[16] = {0};
    if (active) {
      snprintf(value, sizeof(value), "%s", T(Str::NET_ACTIVE));
    } else if (entries[i].apiPath) {
      snprintf(value, sizeof(value), "API");
    }
    const char *label = appTitle(entries[i].id);
    UiKit::listRow(c, x, y, w, UiTheme::ROW_H_LG, label[0] ? label : entries[i].title,
                   active ? value : (entries[i].apiPath ? value : nullptr), selected,
                   entries[i].icon, active ? 0x00FF88 : UiTheme::ACCENT, 1.0f,
                   UiTheme::TEXT_MD);
  }

  UiKit::footer(c, T(Str::FOOT_OPEN));
}
