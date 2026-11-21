// BLE Scanner: the BLE radio of the robot, seen from the glass.
//
// The page does what the connectivity page of the web does, with the same data and the
// same rules:
//   - the first row turns the radio on and off. At runtime, when the web is up, the
//     stack needs ~63 KB of internal heap that is not there: the switch saves the flag
//     and asks the shell for a restart — at the boot the radio starts BEFORE the Wi-Fi,
//     and the web stays off until the radio is turned off again. The web's own switch
//     never restarts (the page must stay reachable): it is refused instead;
//   - the second row starts a 5 s scan;
//   - the devices found are listed below and a tap on one reads its GATT services.
//
// The heavy work (turning the radio on, the scan, the connection to a peer) happens in
// tasks of ours: the loop must never wait for them.
//
// API: GET /api/app/ble  -> { "state": "...", "started": bool, "scanning": bool,
//                             "count": N, "devices": [...], "error": "..." }
// API: POST /api/app/ble?cmd=scan|on|off|toggle|inspect[&addr=AA:BB:...]
//
// Control mapping:
//   Physical BOOT short press = up / previous
//   Physical PWR  short press = down / next
//   Glass left / centre / right = previous / confirm / next
//   Long press BOOT/PWR         = close page (shell home), or leave the services view
//   Glass centre on a row       = the row's action (on/off, scan, services)
//
// Save state: the radio switch is persisted (settings.bleEnabled), the scan is not.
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

  // The state machine of the page (the switch, the scan, the inspection). The loop
  // calls it every turn, also when the page is closed: the radio is shared with the
  // web, and a task started by the web must find its result collected.
  void poll();

  // Physical buttons: -1 = up, +1 = down.
  void move(int d);
  // Tap on the cursor, or the on-screen centre button: the row's action.
  void activate();
  // KEY_BACK: leaves the services view. False when there is nothing to leave: the
  // shell then closes the app (the long press is "home").
  bool back();

  int cursor() const { return cursor_; }
  // The number of devices the page is showing (the console prints it: in BLE mode the
  // web server is off and the console is the only way to see what the glass shows).
  int deviceCount() const { return resultCount_; }

  // ---- the web API ---------------------------------------------------------------
  // Fills a JSON object with the radio state, the scan and the results. Called by the
  // host's appJson() for /api/app/ble.
  void json(JsonObject out) const;

  // The actions from the web (the commands of /api/app/ble). They answer false when
  // the action could not be started.
  bool requestScan();
  // `wantOn`: -1 = flip the switch, 0 = off, 1 = on.
  // `allowRestart`: when the radio cannot start next to the web server (there is not
  // enough internal heap left), the switch asks for a restart: at the boot the radio
  // starts BEFORE WiFi, so it fits. The web never asks for it (the page stays
  // reachable): only the glass does.
  bool requestToggle(int wantOn = -1, bool allowRestart = true);
  bool requestInspect(const char *addr);

 private:
  enum Mode : uint8_t {
    MODE_LIST = 0,    // the radio, the scan and the devices
    MODE_SERVICES,    // the GATT services of one device
  };

  int visibleCount() const;
  int rowAt(float x, float y) const;
  void ensureCursorVisible();
  void setStatus(const char *msg);
  // Copies the results of the finished scan into the page.
  void collectScan();
  // Builds the lines of the services view out of the text of the inspection.
  void setServices(const char *device, const char *text);

  bool open_ = false;
  bool drawn_ = false;
  int dCursor_ = -1, dCount_ = -1;
  uint8_t dMode_ = 255;
  int cursor_ = 0;
  int scroll_ = 0;
  int hot_ = -1;
  uint32_t openedAt_ = 0;
  uint32_t lastSwipeMs_ = 0;

  Mode mode_ = MODE_LIST;

  // The radio: the switch is busy while the stack starts or stops (a task of ours).
  bool ctlBusy_ = false;
  bool ctlWantOn_ = false;
  bool ctlOk_ = true;
  bool ctlRestart_ = false;  // the radio did not fit: a restart was asked for

  // The scan.
  bool scanning_ = false;
  bool scanWasBusy_ = false;  // the previous state of the radio's scan (ours or the web's)
  uint32_t scanStartMs_ = 0;

  // Snapshot of the last scan, copied out of Ble::scanResults().
  Ble::ScanResult results_[16];
  int resultCount_ = 0;

  // The services view: the text of the inspection and the offset of each line (the
  // text is copied only once: the list of lines is what is drawn).
  char services_[1536] = {0};
  uint16_t svcOff_[26] = {0};
  int svcLines_ = 0;
  int svcScroll_ = 0;
  char svcDevice_[36] = {0};

  // The last message (an error, or what the radio did), shown in the footer.
  char status_[72] = {0};
  uint32_t statusUntilMs_ = 0;
};

extern BleScanner bleScanner;

#endif
