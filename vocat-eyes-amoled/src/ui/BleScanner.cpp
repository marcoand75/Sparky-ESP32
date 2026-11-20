// BLE Scanner: the first Bruce-firmware-inspired network tool.
// See BleScanner.h for the contract.
#include "BleScanner.h"

#include <Arduino.h>
#include <ArduinoJson.h>

#include "../app/Registry.h"
#include "UiKit.h"
#include "UiTheme.h"

BleScanner bleScanner;

BleScanner::BleScanner() {}

void BleScanner::open() {
  open_ = true;
  drawn_ = false;
  openedAt_ = millis();
  hot_ = -1;
  cursor_ = 0;
  scroll_ = 0;
  ensureCursorVisible();
  scanRequested_ = true;  // start a scan as soon as the page opens
}

void BleScanner::close() {
  open_ = false;
  scanRequested_ = false;
  resultCount_ = 0;
}

int BleScanner::visibleCount() const { return resultCount_; }

int BleScanner::rowAt(float x, float y) const {
  if (x < 0.0f || x > UiTheme::W) return -1;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const int rows = visibleCount();
  for (int k = 0; k < rows; k++) {
    float y0 = top + k * pitch;
    if (y >= y0 && y < y0 + UiTheme::ROW_H_LG) return scroll_ + k;
  }
  return -1;
}

void BleScanner::ensureCursorVisible() {
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;
  const float room = (UiTheme::LIST_BOTTOM - 2.0f) - top;
  int perPage = (int)(room / pitch);
  if (perPage < 1) perPage = 1;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + perPage) scroll_ = cursor_ - perPage + 1;
}

void BleScanner::move(int d) {
  int n = visibleCount();
  if (n <= 0) return;
  cursor_ = (cursor_ + d + n) % n;
  hot_ = cursor_;
  drawn_ = false;
  ensureCursorVisible();
}

void BleScanner::activate() {
  // Always restart the scan: it is ephemeral and cheap.
  scanRequested_ = true;
}

void BleScanner::requestScan() { scanRequested_ = true; }

void BleScanner::json(JsonObject out) const {
  const char *st = Ble::started()
                       ? (Ble::scanBusy() ? "scanning" : "idle")
                       : "off";
  out["state"] = st;
  out["count"] = resultCount_;
  if (Ble::started()) {
    JsonArray arr = out.createNestedArray("devices");
    for (int i = 0; i < resultCount_; i++) {
      JsonObject d = arr.createNestedObject();
      d["name"] = results_[i].name;
      d["addr"] = results_[i].addr;
      d["rssi"] = results_[i].rssi;
      d["uuid"] = results_[i].uuid;
      d["connectable"] = results_[i].connectable;
    }
  }
}

void BleScanner::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  // Start / continue a scan when requested.
  if (scanRequested_ && Ble::started() && !Ble::scanBusy()) {
    Ble::scanStart(5000);
    scanStartMs_ = nowMs;
    scanRequested_ = false;
  }
  // Collect results when the scan finishes.
  if (Ble::started() && !Ble::scanBusy() && scanStartMs_ != 0 &&
      (uint32_t)(nowMs - scanStartMs_) >= 5000) {
    resultCount_ = Ble::scanResults(results_, 16);
    scanStartMs_ = 0;
  }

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

void BleScanner::draw(Canvas &c, uint32_t /*nowMs*/) {
  int visible = visibleCount();
  if (drawn_ && dCursor_ == cursor_ && dCount_ == visible) return;
  drawn_ = true;
  dCursor_ = cursor_;
  dCount_ = visible;
  UiKit::beginPage(c);

  const char *st = Ble::started()
                       ? (Ble::scanBusy() ? "scansione…" : "inattivo")
                       : "BLE spento";
  UiKit::header(c, "BLE Scanner", st);

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H_LG + UiTheme::ROW_GAP;

  if (!Ble::started()) {
    UiKit::listRow(c, x, top, w, UiTheme::ROW_H_LG, "BLE non attivo",
                   "attivalo in Impostazioni", false, UiKit::ICON_NONE,
                   UiTheme::TEXT_MD, 1.0f, UiTheme::TEXT_MD);
    UiKit::footer(c, "tap: nuova scansione");
    return;
  }

  int seen = -1;
  for (int i = 0; i < visible; i++) {
    seen++;
    int row = seen - scroll_;
    if (row < 0) continue;
    float y = top + row * pitch;
    if (y > UiTheme::LIST_BOTTOM - UiTheme::ROW_H_LG) break;
    bool selected = (seen == cursor_);
    const Ble::ScanResult &r = results_[i];
    char value[32];
    snprintf(value, sizeof(value), "%s  %d dBm", r.addr, (int)r.rssi);
    UiKit::listRow(c, x, y, w, UiTheme::ROW_H_LG, r.name[0] ? r.name : "?",
                   value, selected, UiKit::ICON_NONE,
                   selected ? 0x00FF88 : UiTheme::ACCENT, 1.0f, UiTheme::TEXT_MD);
  }

  UiKit::footer(c, "tap: nuova scansione");
}
