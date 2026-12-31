// BLE Scanner: the BLE radio of the robot, seen from the glass.
// See BleScanner.h for the contract.
#include "BleScanner.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "../app/Registry.h"
#include "../core/I18n.h"
#include "Settings.h"
#include "UiKit.h"
#include "UiTheme.h"

BleScanner bleScanner;

// The settings object is owned by the shell (main.cpp): the page changes the BLE
// switch of the one configuration of the firmware.
extern Settings settings;

namespace {

// The state the tasks share with the loop. The tasks are ours (not NimBLE's): the
// radio work blocks for seconds and the loop must keep drawing.
volatile bool gCtlBusy = false;   // a switch (on/off) is being applied
volatile bool gCtlOk = true;     // the result of the last switch
volatile bool gCtlRestart = false;  // the radio did not fit: a restart was asked for
char gCtlMsg[72] = {0};          // why it failed, in full (the web reads it)
// The footer's left slot is 12 characters wide: the page shows the short form, the web
// the long one, so nothing is cut on the glass and nothing is lost in the API.
char gCtlShort[32] = {0};

volatile bool gInspectBusy = false;   // a device is being inspected
volatile bool gInspectReady = false;  // the result is in gInspectBuf
char gInspectBuf[1536] = {0};

// Turns the radio on or off. Runs in a task: Ble::begin() initializes the NimBLE
// stack (a few hundred ms, and it needs a contiguous block of internal heap) and
// Ble::end() releases it. The flag of the configuration is saved here too, so the
// radio comes back on the next boot when it was left on.
void ctlTask(void *arg) {
  const intptr_t flags = (intptr_t)arg;
  const bool allowRestart = (flags & 1) != 0;  // the glass may restart the device
  const bool wantOn = (flags & 2) != 0;        // the radio must be on
  bool ok = false;
  Serial.printf("ctl: task start (want %s, restart allowed %d)\n", wantOn ? "on" : "off",
                (int)allowRestart);
  if (wantOn) {
    ok = Ble::begin();  // initializes the stack AND starts the advertising
    if (ok) {
      settings.bleEnabled = true;
    } else if (allowRestart) {
      // There is not enough internal heap left next to the web server: the radio
      // starts at the NEXT boot, before WiFi (that is the order of the setup), when
      // the whole heap is free. The flag says so, and the host restarts the device.
      settings.bleEnabled = true;
      snprintf(gCtlMsg, sizeof(gCtlMsg), "riavvio in corso: la radio parte al prossimo avvio");
      snprintf(gCtlShort, sizeof(gCtlShort), "riavvio...");
      gCtlRestart = true;
    } else {
      // The web does not restart the device: the flag is rolled back, so a later
      // boot does not come up in BLE mode behind the user's back.
      settings.bleEnabled = false;
      snprintf(gCtlMsg, sizeof(gCtlMsg), "memoria insufficiente: BLE non avviato");
      snprintf(gCtlShort, sizeof(gCtlShort), "memoria KO");
    }
  } else {
    ok = Ble::end();
    if (ok) {
      settings.bleEnabled = false;
    } else {
      // The radio is still on (a scan is running): the flag must say so.
      settings.bleEnabled = true;
      snprintf(gCtlMsg, sizeof(gCtlMsg), "scansione in corso: aspetta e riprova");
      snprintf(gCtlShort, sizeof(gCtlShort), "scan corso");
    }
  }
  settings.save();
  gCtlOk = ok;
  gCtlBusy = false;   // the loop sees the result: it is the last thing the task does
  Serial.printf("ctl: done (ok %d, restart %d, flag %d)\n", (int)ok, (int)gCtlRestart,
                (int)settings.bleEnabled);
  if (gCtlRestart) {
    // The restart is asked at the top of the loop, where the frame and the web are
    // still alive: the task cannot restart the device by itself.
    AppRegistry::requestRestart();
  }
  vTaskDelete(nullptr);
}

// Connects to a peer and reads its GATT services. It blocks up to ~8 s: it cannot run
// in the loop, and the result is copied in a buffer the loop reads afterwards.
void inspectTask(void *arg) {
  char *addr = (char *)arg;
  char *res = Ble::inspect(addr, 6000);
  if (res && res[0]) {
    snprintf(gInspectBuf, sizeof(gInspectBuf), "%s", res);
  } else {
    snprintf(gInspectBuf, sizeof(gInspectBuf), "nessuna risposta dal dispositivo");
  }
  free(res);
  free(addr);
  gInspectReady = true;
  vTaskDelete(nullptr);
}

}  // namespace

BleScanner::BleScanner() {}

void BleScanner::open() {
  open_ = true;
  drawn_ = false;
  openedAt_ = millis();
  hot_ = -1;
  cursor_ = 0;
  scroll_ = 0;
  mode_ = MODE_LIST;
  status_[0] = 0;
  statusUntilMs_ = 0;
  svcLines_ = 0;
  svcScroll_ = 0;
  svcDevice_[0] = 0;
  ensureCursorVisible();
  if (Ble::started()) {
    // A scan may still be running (the radio is shared with the web): the page
    // adopts it instead of starting a second one.
    scanning_ = Ble::scanBusy();
    scanWasBusy_ = scanning_;
    if (!scanning_) requestScan();
  } else {
    scanning_ = false;
    scanWasBusy_ = false;
    setStatus("BT spento");
  }
}

void BleScanner::close() {
  open_ = false;
  scanning_ = false;
  // The radio is NOT stopped: the web may be using it, and the switch is a decision
  // of the user (the page only forgets what it was showing).
  resultCount_ = 0;
  mode_ = MODE_LIST;
  svcLines_ = 0;
}

// The list: the radio, the scan, then the devices found.
int BleScanner::visibleCount() const { return 2 + resultCount_; }

int BleScanner::rowAt(float x, float y) const {
  if (x < 0.0f || x > UiTheme::W) return -1;
  if (mode_ != MODE_LIST) return -1;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;
  const int rows = visibleCount();
  for (int k = 0; scroll_ + k < rows; k++) {
    float y0 = top + k * pitch;
    if (y0 + UiTheme::ROW_H > UiTheme::LIST_BOTTOM) break;
    if (y >= y0 && y < y0 + UiTheme::ROW_H) return scroll_ + k;
  }
  return -1;
}

void BleScanner::ensureCursorVisible() {
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;
  const float room = (UiTheme::LIST_BOTTOM - 2.0f) - top;
  int perPage = (int)(room / pitch);
  if (perPage < 1) perPage = 1;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + perPage) scroll_ = cursor_ - perPage + 1;
  if (scroll_ < 0) scroll_ = 0;
}

void BleScanner::setStatus(const char *msg) {
  if (!msg) {
    status_[0] = 0;
  } else {
    snprintf(status_, sizeof(status_), "%s", msg);
  }
  statusUntilMs_ = millis() + 5000;
  drawn_ = false;
}

void BleScanner::move(int d) {
  if (mode_ == MODE_SERVICES) {
    // In the services view the cursor scrolls the text.
    int maxScroll = svcLines_ > 0 ? svcLines_ - 1 : 0;
    svcScroll_ += d;
    if (svcScroll_ < 0) svcScroll_ = 0;
    if (svcScroll_ > maxScroll) svcScroll_ = maxScroll;
    drawn_ = false;
    return;
  }
  int n = visibleCount();
  if (n <= 0) return;
  cursor_ = (cursor_ + d + n) % n;
  hot_ = cursor_;
  drawn_ = false;
  ensureCursorVisible();
}

void BleScanner::activate() {
  if (mode_ == MODE_SERVICES) {
    // The confirmation leaves the services view.
    mode_ = MODE_LIST;
    svcLines_ = 0;
    drawn_ = false;
    return;
  }
  if (cursor_ == 0) {
    requestToggle();
  } else if (cursor_ == 1) {
    requestScan();
  } else {
    const Ble::ScanResult &r = results_[cursor_ - 2];
    snprintf(svcDevice_, sizeof(svcDevice_), "%s", r.name[0] ? r.name : r.addr);
    requestInspect(r.addr);
  }
}

bool BleScanner::back() {
  if (mode_ == MODE_SERVICES) {
    mode_ = MODE_LIST;
    svcLines_ = 0;
    drawn_ = false;
    return true;
  }
  return false;
}

// ---- the actions -----------------------------------------------------------------------

bool BleScanner::requestScan() {
  if (!Ble::started()) {
    setStatus("BT spento");
    return false;
  }
  if (scanning_ || Ble::scanBusy()) {
    setStatus("scan corso");
    return false;
  }
  if (!Ble::scanStart(5000)) {
    setStatus("scan KO");
    return false;
  }
  scanning_ = true;
  scanStartMs_ = millis();
  setStatus("scan 5 s");
  drawn_ = false;
  return true;
}

bool BleScanner::requestToggle(int wantOn, bool allowRestart) {
  if (ctlBusy_ || gCtlBusy) {
    setStatus("cambio");
    return false;
  }
  const bool on = wantOn < 0 ? !Ble::started() : (wantOn != 0);
  if (on == Ble::started()) {
    // Already in that state: nothing to do on the radio. The flag is still aligned
    // with it (the radio can be off while the flag says "BLE mode": the switch has
    // to clear it).
    settings.bleEnabled = on;
    settings.save();
    setStatus(on ? "BT gia' on" : "BT gia' off");
    return true;
  }
  ctlBusy_ = true;
  ctlWantOn_ = on;
  ctlOk_ = true;
  ctlRestart_ = false;
  gCtlRestart = false;
  setStatus(on ? "accensione" : "spegnimento");
  // The task gets the two flags in its argument: bit 0 = a restart is allowed, bit 1
  // = the radio must be on. gCtlBusy is raised BEFORE the task starts: otherwise the
  // loop would read the result of the previous switch (or none at all).
  const intptr_t flags = (allowRestart ? 1 : 0) | (on ? 2 : 0);
  gCtlBusy = true;
  if (xTaskCreate(ctlTask, "ble_ctl", 4096, (void *)flags, 4, nullptr) != pdPASS) {
    gCtlBusy = false;
    ctlBusy_ = false;
    setStatus("task KO");
    return false;
  }
  return true;
}

bool BleScanner::requestInspect(const char *addr) {
  if (!addr || !addr[0]) {
    setStatus("indirizzo KO");
    return false;
  }
  if (!Ble::started()) {
    setStatus("BT spento");
    return false;
  }
  if (gInspectBusy) {
    setStatus("ispezione");
    return false;
  }
  if (Ble::scanBusy()) {
    setStatus("scan corso");
    return false;
  }
  char *copy = (char *)malloc(strlen(addr) + 1);
  if (!copy) {
    setStatus("memoria KO");
    return false;
  }
  strcpy(copy, addr);
  gInspectBusy = true;
  gInspectReady = false;
  setStatus("lettura...");
  if (xTaskCreate(inspectTask, "ble_insp", 6144, copy, 4, nullptr) != pdPASS) {
    free(copy);
    gInspectBusy = false;
    setStatus("task KO");
    return false;
  }
  return true;
}

// Copies the results of the finished scan into the page.
void BleScanner::collectScan() {
  resultCount_ = Ble::scanResults(results_, (int)(sizeof(results_) / sizeof(results_[0])));
  if (resultCount_ < 0) resultCount_ = 0;
  drawn_ = false;
  if (resultCount_ == 0) {
    setStatus("nessuno");
  } else {
    char msg[72];
    snprintf(msg, sizeof(msg), "%d trovati", resultCount_);
    setStatus(msg);
  }
  ensureCursorVisible();
}

// Splits the text of the inspection in lines (the offsets are kept: the text is
// copied only once, the list of lines is what is drawn).
void BleScanner::setServices(const char *device, const char *text) {
  snprintf(svcDevice_, sizeof(svcDevice_), "%s", device ? device : "");
  snprintf(services_, sizeof(services_), "%s", text ? text : "");
  svcLines_ = 0;
  svcOff_[0] = 0;
  const char *p = services_;
  while (*p && svcLines_ < (int)(sizeof(svcOff_) / sizeof(svcOff_[0])) - 1) {
    const char *nl = strchr(p, '\n');
    size_t len = nl ? (size_t)(nl - p) : strlen(p);
    if (len > sizeof(services_) - 1) len = sizeof(services_) - 1;
    if (!nl && len + 1 >= sizeof(services_)) break;
    // The line is terminated in place (the text is ours: a copy).
    services_[p - services_ + len] = '\0';
    svcLines_++;
    svcOff_[svcLines_] = (uint16_t)(p - services_ + len + 1);
    if (!nl) break;
    p = nl + 1;
  }
  svcScroll_ = 0;
  mode_ = MODE_SERVICES;
  drawn_ = false;
}

// ---- the loop ---------------------------------------------------------------------------

// The state machine: the switch, the scan and the inspection. It is called by the
// loop every turn (also when the page is closed: the radio is shared with the web and
// a task started from the web must find its result collected).
void BleScanner::poll() {
  // The switch finished (the task did it).
  if (ctlBusy_ && !gCtlBusy) {
    ctlBusy_ = false;
    ctlOk_ = gCtlOk;
    ctlRestart_ = gCtlRestart;
    drawn_ = false;
    if (ctlOk_) {
      if (ctlWantOn_) {
        setStatus("BT acceso");
        requestScan();  // the radio is on: look for something
      } else {
        setStatus("BT spento");
        resultCount_ = 0;
        mode_ = MODE_LIST;
      }
    } else if (ctlRestart_) {
      // The radio did not fit next to the web server: the device is restarting and
      // the radio will be up at the next boot.
      setStatus("riavvio...");
    } else {
      setStatus(gCtlShort);
    }
  }

  // The scan finished (ours or the web's): take the results.
  const bool busy = Ble::scanBusy();
  if (scanWasBusy_ && !busy) {
    scanWasBusy_ = false;
    scanning_ = false;
    collectScan();
  } else {
    scanWasBusy_ = busy;
    // The web may have started the scan: the page shows it too.
    if (busy) scanning_ = true;
  }

  // The inspection finished: open the services view.
  if (gInspectReady) {
    gInspectReady = false;
    setServices(svcDevice_, gInspectBuf);
    gInspectBusy = false;
    drawn_ = false;
  }
}

void BleScanner::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  poll();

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

// ---- the page ---------------------------------------------------------------------------

void BleScanner::draw(Canvas &c, uint32_t nowMs) {
  if (mode_ == MODE_SERVICES) {
    if (drawn_ && dMode_ == MODE_SERVICES) return;
    drawn_ = true;
    dMode_ = MODE_SERVICES;
    UiKit::beginPage(c);

    char counter[24];
    snprintf(counter, sizeof(counter), "%d/%d", svcScroll_ + 1, svcLines_ ? svcLines_ : 1);
    UiKit::header(c, T(Str::TITLE_BLE_SRV), counter);

    const float x = UiTheme::MARGIN;
    const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
    const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
    const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;

    // The device the services belong to, then the lines of the inspection.
    int row = 0;
    if (svcDevice_[0]) {
      UiKit::listRow(c, x, top, w, UiTheme::ROW_H, svcDevice_, T(Str::BLE_SERVICES), false,
                     UiKit::ICON_NETWORK, UiTheme::ACCENT, 1.0f, UiTheme::TEXT_MD);
      row = 1;
    }
    for (int i = 0; i < svcLines_; i++) {
      const int k = i - svcScroll_ + row;
      if (k < 0) continue;
      float y = top + k * pitch;
      if (y > UiTheme::LIST_BOTTOM - UiTheme::ROW_H) break;
      const char *line = services_ + svcOff_[i];
      char buf[72];
      snprintf(buf, sizeof(buf), "%s", line);
      UiKit::elideTail(buf, sizeof(buf), w - 22.0f, UiTheme::TEXT_MD);
      UiKit::listRow(c, x, y, w, UiTheme::ROW_H, buf, nullptr, false, UiKit::ICON_NONE,
                     UiTheme::TEXT, 1.0f, UiTheme::TEXT_MD);
    }

    UiKit::footer(c, T(Str::FOOT_BACK));
    return;
  }

  const int visible = visibleCount();
  if (drawn_ && dCursor_ == cursor_ && dCount_ == visible) return;
  drawn_ = true;
  dMode_ = MODE_LIST;
  dCursor_ = cursor_;
  dCount_ = visible;

  UiKit::beginPage(c);

  char counter[24];
  snprintf(counter, sizeof(counter), "%d/%d", cursor_ + 1, visible);
  UiKit::header(c, "BLE Scanner", counter);

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;

  // Row 0: the radio.
  {
    const bool on = Ble::started();
    const char *value = ctlBusy_ ? "..." : (on ? "ON" : "OFF");
    const Rgb color = ctlBusy_ ? UiTheme::WARN : (on ? UiTheme::OK : UiTheme::MUTED);
    UiKit::listRow(c, x, top + 0 * pitch, w, UiTheme::ROW_H, "Bluetooth", value,
                   cursor_ == 0, UiKit::ICON_NETWORK, color, 1.0f, UiTheme::TEXT_MD);
  }
  // Row 1: the scan.
  {
    const char *value = scanning_ ? "scan" : (resultCount_ ? "ok" : "5 s");
    UiKit::listRow(c, x, top + 1 * pitch, w, UiTheme::ROW_H, T(Str::BLE_SCAN), value,
                   cursor_ == 1, UiKit::ICON_NETWORK,
                   scanning_ ? UiTheme::WARN : UiTheme::ACCENT, 1.0f, UiTheme::TEXT_MD);
  }
  // The devices found.
  for (int i = 0; i < resultCount_; i++) {
    const int k = i + 2 - scroll_;
    if (k < 0) continue;
    float y = top + k * pitch;
    if (y > UiTheme::LIST_BOTTOM - UiTheme::ROW_H) break;
    const Ble::ScanResult &r = results_[i];
    char value[32];
    snprintf(value, sizeof(value), "%d dBm", (int)r.rssi);
    char title[36];
    snprintf(title, sizeof(title), "%s", r.name[0] ? r.name : "?");
    UiKit::listRow(c, x, y, w, UiTheme::ROW_H, title, value, cursor_ == i + 2,
                   UiKit::ICON_NONE, UiTheme::TEXT, 1.0f, UiTheme::TEXT_MD);
  }

  // The footer carries the last message (or the hint of the page).
  char hint[96];
  if (status_[0] && (int32_t)(nowMs - statusUntilMs_) < 0) {
    snprintf(hint, sizeof(hint), "%s", status_);
  } else {
    snprintf(hint, sizeof(hint), "%s", T(Str::BLE_OK_ACTIVATE));
  }
  UiKit::footer(c, hint);
}

// ---- the web API -----------------------------------------------------------------------

void BleScanner::json(JsonObject out) const {
  const char *st = Ble::started() ? (Ble::scanBusy() ? "scanning" : "idle") : "off";
  out["state"] = st;
  out["started"] = Ble::started();
  out["radioState"] = Ble::stateName();
  out["scanning"] = scanning_;
  out["busy"] = ctlBusy_ || gCtlBusy || gInspectBusy;
  out["restart"] = ctlRestart_;
  out["inspecting"] = gInspectBusy;
  out["count"] = resultCount_;
  out["error"] = status_;
  // The short reason for the glass, the full one for the web.
  if (gCtlMsg[0]) out["detail"] = gCtlMsg;
  out["device"] = svcDevice_;
  out["services"] = services_;
  JsonArray arr = out.createNestedArray("devices");
  for (int i = 0; i < resultCount_; i++) {
    JsonObject d = arr.createNestedObject();
    d["name"] = results_[i].name;
    d["addr"] = results_[i].addr;
    d["address"] = results_[i].addr;
    d["rssi"] = results_[i].rssi;
    d["uuid"] = results_[i].uuid;
    d["connectable"] = results_[i].connectable;
  }
}
