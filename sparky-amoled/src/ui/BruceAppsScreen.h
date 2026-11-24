// Bruce-firmware-inspired network tools: a single launcher entry ("Strumenti di
// rete") that opens a sub-menu containing every Bruce app. Only one Bruce app can
// be open at a time, like every other screen.
//
// Compiled only when BRUCE_APPS_ENABLE != 0 in platformio.ini.
//
// Control mapping:
//   Physical BOOT short press = up / previous
//   Physical PWR  short press = down / next
//   Glass left / centre / right = previous / confirm / next
//   Long press BOOT/PWR         = close page (shell home)
//
// Each row lists a Bruce app. Tapping a row opens that app. A row whose app is
// already active shows it as "active" and tapping it again closes the sub-menu
// (back to the launcher).
//
// API: every Bruce app exposes its own endpoints under /api/app/<apiPath>.
// See BleScanner.cpp for the first example (/api/app/ble).
#ifndef UI_BRUCEAPPSSCREEN_H
#define UI_BRUCEAPPSSCREEN_H

#include <stdint.h>

#include "../app/AppId.h"
#include "../brain/Sensors.h"
#include "../core/Canvas.h"

// One Bruce app row: id, title, icon, api path (for /api/app/<apiPath>).
struct BruceAppEntry {
  AppId id;
  const char *title;   // shown in the sub-menu
  const char *apiPath; // /api/app/<apiPath>, or nullptr if no API
  uint8_t icon;        // one of the UiKit icons
};

class BruceAppsScreen {
 public:
  typedef void (*OpenFn)(AppId id);

  BruceAppsScreen();

  void begin(OpenFn onOpen);
  void open();
  void close() { open_ = false; }
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // Physical buttons: -1 = up, +1 = down. The list wraps at both ends.
  void move(int d);
  // Tap on the cursor, or the on-screen right button.
  void activate();
  // Close the sub-menu and go back to the launcher (called by the shell on BACK).
  void back();

  int cursor() const { return cursor_; }

 private:
  int visibleCount() const;
  int rowAt(float x, float y) const;  // visible row index under a point, -1 = none
  void ensureCursorVisible();

  OpenFn onOpen_ = nullptr;
  bool open_ = false;
  int cursor_ = 0;
  int scroll_ = 0;
  int hot_ = -1;
  uint32_t openedAt_ = 0;
  bool drawn_ = false;
  int dCursor_ = -1, dCount_ = -1;
  uint32_t lastSwipeMs_ = 0;
};

// The entries: one row per Bruce app. Add a row here when a new Bruce app is added.
extern const BruceAppEntry kBruceApps[];
extern const int kBruceAppCount;

#endif
