#include "csi_radar_app.h"

#include <WiFi.h>

#include "csi_capture.h"
#include "csi_dsp.h"
#include "csi_ui_amoled.h"
#include "csi_webserver.h"

namespace CsiRadar {
namespace CsiRadarApp {

namespace {

RadarConfig gCfg;
CsiCapture gCapture;
CsiDsp gDsp;
CsiUiAmoled gUi;
bool gOpen = false;
bool gInited = false;
void (*gExitHook)() = nullptr;

void cbCalibrate() { calibrate(gCfg.calibDurationSec); }
void cbSparkyFloor(uint8_t floor) {
  if (floor > 2) return;
  gCfg.sparkyPos.floor = floor;
  saveConfig(gCfg);
}
void cbSens(uint8_t sens) {
  if (sens > SENS_HIGH) return;
  gCfg.sensitivity = sens;
  gDsp.updateConfig(gCfg);
  saveConfig(gCfg);
}
void cbSecPing(bool enabled) {
  gCfg.secondaryPing = enabled;
  gCapture.updateConfig(gCfg);
  saveConfig(gCfg);
}
void cbExit() {
  // Closing sets gOpen = false; shell sees !active() and returns cleanly to the face.
  close();
}

}  // namespace

void begin() {
  if (gInited) return;
  gInited = true;
  loadConfig(gCfg);

  CsiUiAmoled::Callbacks cb;
  cb.onCalibrate = cbCalibrate;
  cb.onSparkyFloorChanged = cbSparkyFloor;
  cb.onSensitivityChanged = cbSens;
  cb.onSecondaryPingChanged = cbSecPing;
  cb.onExit = cbExit;
  gUi.setCallbacks(cb);
  Serial.println("csi_radar: initialized (ready)");
}

void open() {
  if (!gInited) begin();
  gOpen = true;
  gUi.reset();
  if (!running()) {
    startCapture();
  }
}

void close() {
  if (!gOpen) return;
  gOpen = false;
  // Keep capture running only if a WebSocket dashboard client is actively watching.
  if (RadarWeb::wsClientCount() == 0) {
    stopCapture();
  }
}

bool active() { return gOpen; }

bool startCapture() {
  if (!gInited) begin();
  if (running()) {
    RadarWeb::beginWs();
    return true;
  }
  if (!gCapture.start(gCfg)) return false;
  if (!gDsp.start(&gCapture, gCfg)) {
    gCapture.stop();
    return false;
  }
  RadarWeb::beginWs();
  return true;
}

void stopCapture() {
  RadarWeb::stopWs();
  gDsp.stop();
  gCapture.stop();
}

bool running() { return gCapture.running(); }

void calibrate(uint16_t durationSec) {
  if (!running()) startCapture();
  gDsp.startCalibration(durationSec);
}

void setPaused(bool paused) { gDsp.setPaused(paused); }
bool paused() { return gDsp.paused(); }

void update(const SensorState &s, uint32_t nowMs) {
  if (!gOpen) return;
  gUi.handleUpdate(s, nowMs, gCfg);
}

void draw(Canvas &c, uint32_t nowMs) {
  if (!gOpen) return;
  static RadarSnapshot snap;
  gDsp.getSnapshot(snap);
  String ip = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : String("");
  gUi.draw(c, nowMs, gCfg, snap, ip.c_str());
}

bool onKey(AppKey key) {
  if (key == KEY_LEFT || key == KEY_UP) {
    gUi.prevScreen();
    return true;
  }
  if (key == KEY_RIGHT || key == KEY_DOWN) {
    gUi.nextScreen();
    return true;
  }
  if (key == KEY_OK) {
    calibrate(gCfg.calibDurationSec);
    return true;
  }
  return false;  // KEY_BACK falls through to shell home
}

void poll(uint32_t nowMs) {
  RadarWeb::poll(nowMs);
}

const RadarConfig &config() { return gCfg; }

bool applyConfig(const RadarConfig &cfg, bool saveNvs) {
  gCfg = cfg;
  gCapture.updateConfig(gCfg);
  gDsp.updateConfig(gCfg);
  if (saveNvs) return saveConfig(gCfg);
  return true;
}

void snapshot(RadarSnapshot &out) { gDsp.getSnapshot(out); }

void captureDiag(CaptureDiag &out) { gCapture.getDiag(out); }

int scanBssids(ScanApInfo *out, int maxItems) { return gCapture.scanNetworks(out, maxItems); }

int copyCsvHistory(CsvRecord *out, int maxRows) { return gDsp.copyCsvHistory(out, maxRows); }

void json(JsonObject out) {
  RadarWeb::buildStateJson(out, false);
  out["page"] = gOpen ? "open" : "closed";
  if (!gOpen && !running()) out["state"] = "closed";
}

bool handleCommand(const char *cmd, const String &arg, String &result) {
  if (!cmd) return false;
  if (strcmp(cmd, "start") == 0) {
    bool ok = startCapture();
    result = ok ? "{\"ok\":true,\"action\":\"start\"}" : "{\"ok\":false,\"error\":\"wifi down or oom\"}";
    return true;
  }
  if (strcmp(cmd, "stop") == 0) {
    stopCapture();
    result = "{\"ok\":true,\"action\":\"stop\"}";
    return true;
  }
  if (strcmp(cmd, "calibrate") == 0) {
    uint16_t dur = arg.length() ? (uint16_t)constrain(arg.toInt(), 5, 120) : 30;
    calibrate(dur);
    result = String("{\"ok\":true,\"action\":\"calibrate\",\"duration_sec\":") + dur + "}";
    return true;
  }
  if (strcmp(cmd, "pause") == 0) {
    setPaused(true);
    result = "{\"ok\":true,\"action\":\"pause\"}";
    return true;
  }
  if (strcmp(cmd, "resume") == 0) {
    setPaused(false);
    result = "{\"ok\":true,\"action\":\"resume\"}";
    return true;
  }
  return false;
}

}  // namespace CsiRadarApp
}  // namespace CsiRadar
