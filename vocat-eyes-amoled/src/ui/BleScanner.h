// BLE Scanner: a Bruce-firmware-inspired network tool. Scans for BLE devices and
// shows them in a list. Compiled only when BRUCE_APPS_ENABLE != 0.
//
// API: GET /api/app/ble  -> { "state": "idle|scanning", "count": N, "devices": [...] }
// API: POST /api/app/ble/scan  -> starts a new scan
//
// Control mapping:
//   Physical BOOT short press = up / previous
//   Physical PWR  short press = down / next
//   Glass left / centre / right = previous / confirm / next
//   Long press BOOT/PWR         = close page (shell home)
//   Glass centre on a row       -> nothing special (rows are read-only for now)
//
// Save state: none (the scan is ephemeral).
#ifndef UI_BLESCANNER_H
#define UI_BLESCANNER_H

#include <stdint.h>

#include <ArduinoJson.h>

#include "../app/AppId.h"
#include "../brain/Sensors.h"
#include "../core/Canvas.h"
#include "../ble/BleManager.h"

class BleScanner {
 public:
  BleScanner();

  void open();
  void close();
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // Physical buttons: -1 = up, +1 = down.
  void move(int d);
  // Tap on the cursor, or the on-screen right button: starts a new scan.
  void activate();

  int cursor() const { return cursor_; }

  // ---- the web API ---------------------------------------------------------------
  // Fills a JSON object with the scan state and the results. Called by the host's
  // appJson() for /api/app/ble.
  void json(JsonObject out) const;

  // Starts a new scan (called by the web API).
  void requestScan();

 private:
  int visibleCount() const;
  int rowAt(float x, float y) const;
  void ensureCursorVisible();

  bool open_ = false;
  bool drawn_ = false;
  int dCursor_ = -1, dCount_ = -1;
  int cursor_ = 0;
  int scroll_ = 0;
  int hot_ = -1;
  uint32_t openedAt_ = 0;
  uint32_t lastSwipeMs_ = 0;
  uint32_t scanStartMs_ = 0;
  bool scanRequested_ = false;

  // Snapshot of the last scan, copied out of Ble::scanResults().
  Ble::ScanResult results_[16];
  int resultCount_ = 0;
};

extern BleScanner bleScanner;

#endif
