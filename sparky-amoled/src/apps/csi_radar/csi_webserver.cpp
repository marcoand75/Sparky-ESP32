#include "csi_webserver.h"

#include <ArduinoJson.h>
#include <WebSocketsServer.h>
#include <esp_heap_caps.h>
#include <stdarg.h>
#include <stdio.h>

#include "csi_radar_app.h"

namespace CsiRadar {
namespace RadarWeb {

namespace {

WebServer *gServer = nullptr;
WebSocketsServer *gWs = nullptr;
char *gJsonBuf = nullptr;
constexpr size_t kJsonBufSize = 4096;
uint32_t gLastBroadcastMs = 0;
uint32_t gFrameSeq = 0;
uint8_t gClientCount = 0;

bool ensureJsonBuf() {
  if (gJsonBuf) return true;
  gJsonBuf = (char *)heap_caps_malloc(kJsonBufSize, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!gJsonBuf) {
    gJsonBuf = (char *)malloc(kJsonBufSize);
  }
  return gJsonBuf != nullptr;
}

void appendFmt(char *buf, size_t cap, size_t &off, const char *fmt, ...) {
  if (off >= cap - 1) return;
  va_list ap;
  va_start(ap, fmt);
  int w = vsnprintf(buf + off, cap - off, fmt, ap);
  va_end(ap);
  if (w > 0) {
    size_t add = (size_t)w;
    if (off + add >= cap) off = cap - 1;
    else off += add;
  }
}

// Zero-heap-allocation JSON serializer directly into PSRAM buffer (safe at 8-10 Hz).
size_t formatStateJson(char *buf, size_t cap, bool includeAllSc, bool includeHistory) {
  static RadarSnapshot snap;
  CaptureDiag diag;
  CsiRadarApp::snapshot(snap);
  CsiRadarApp::captureDiag(diag);
  const RadarConfig &cfg = CsiRadarApp::config();

  size_t off = 0;
  appendFmt(buf, cap, off,
            "{\"ts\":%llu,\"state\":\"%s\",\"running\":%s,\"calib_progress\":%u,"
            "\"ws_port\":%u,\"rx_total\":%lu,\"dropped\":%lu,\"pings\":%lu,"
            "\"sensitivity\":%u,\"secondary_ping\":%s,"
            "\"sparky_pos\":{\"floor\":%u,\"x\":%.3f,\"y\":%.3f},\"nodes\":[",
            (unsigned long long)snap.tsMs, stateName(snap.state),
            snap.captureRunning ? "true" : "false", (unsigned)snap.calibProgress,
            (unsigned)kWsPort, (unsigned long)snap.totalRxPackets,
            (unsigned long)snap.droppedRing, (unsigned long)snap.pingSent,
            (unsigned)cfg.sensitivity, cfg.secondaryPing ? "true" : "false",
            (unsigned)cfg.sparkyPos.floor, cfg.sparkyPos.x, cfg.sparkyPos.y);

  for (int i = 0; i < kNodeCount; i++) {
    const NodeConfig &nc = cfg.nodes[i];
    const NodeSnapshot &ns = snap.nodes[i];
    char macStr[18] = {0};
    if (nc.macValid) formatMac(nc.mac, macStr);
    appendFmt(buf, cap, off,
              "%s{\"id\":%u,\"label\":\"%s\",\"name\":\"%s\",\"floor\":%u,"
              "\"x\":%.3f,\"y\":%.3f,\"mac\":\"%s\",\"rssi\":%d,\"pps\":%d,"
              "\"motion\":%.1f,\"threshold\":%.1f,\"baseline_var\":%.4f,\"status\":\"%s\"}",
              i ? "," : "", (unsigned)nc.id, nc.label, nc.name, (unsigned)nc.floor,
              nc.x, nc.y, macStr, (int)ns.rssi, (int)lroundf(ns.pps),
              ns.motion, nc.threshold, ns.baselineVar, statusName(ns.status));
  }

  appendFmt(buf, cap, off,
            "],\"breathing\":{\"node_id\":%u,\"bpm\":%.1f,\"confidence\":%u,"
            "\"wave_sample\":%.3f,\"ready\":%s,\"quiet_sec\":%.1f,\"spectrum\":[",
            (unsigned)snap.breathing.nodeId, snap.breathing.bpm,
            (unsigned)snap.breathing.confidence, snap.breathing.waveSample,
            snap.breathing.ready ? "true" : "false", snap.breathing.quietSec);

  for (int b = 0; b < kBreathSpecBins; b++) {
    appendFmt(buf, cap, off, "%s%u", b ? "," : "", (unsigned)snap.breathing.spectrum[b]);
  }

  int scNode = snap.breathing.nodeId < kNodeCount ? (int)snap.breathing.nodeId : (int)NODE_P1;
  appendFmt(buf, cap, off, "]},\"subcarriers\":[");
  for (int k = 0; k < kUsefulSubcarriers; k++) {
    appendFmt(buf, cap, off, "%s%u", k ? "," : "", (unsigned)snap.nodes[scNode].amplitudes[k]);
  }
  appendFmt(buf, cap, off, "]");

  if (includeAllSc) {
    appendFmt(buf, cap, off, ",\"subcarriers_all\":[");
    for (int i = 0; i < kNodeCount; i++) {
      appendFmt(buf, cap, off, "%s[", i ? "," : "");
      for (int k = 0; k < kUsefulSubcarriers; k++) {
        appendFmt(buf, cap, off, "%s%u", k ? "," : "", (unsigned)snap.nodes[i].amplitudes[k]);
      }
      appendFmt(buf, cap, off, "]");
    }
    appendFmt(buf, cap, off, "]");
  }

  if (includeHistory) {
    appendFmt(buf, cap, off, ",\"history\":[");
    for (int i = 0; i < kNodeCount; i++) {
      appendFmt(buf, cap, off, "%s[", i ? "," : "");
      int cnt = snap.historyCount;
      for (int j = 0; j < cnt; j++) {
        int idx = (snap.historyIdx + kHistoryLen - cnt + j) % kHistoryLen;
        appendFmt(buf, cap, off, "%s%.1f", j ? "," : "", snap.motionHistory[i][idx]);
      }
      appendFmt(buf, cap, off, "]");
    }
    appendFmt(buf, cap, off, "]");
  }

  char gwStr[18] = "";
  char lastStr[18] = "";
  if (diag.gwMacValid) formatMac(diag.gwMac, gwStr);
  formatMac(diag.lastRawMac, lastStr);
  appendFmt(buf, cap, off,
            ",\"diag\":{\"raw_cb\":%lu,\"len_drop\":%lu,\"rssi_drop\":%lu,\"mac_drop\":%lu,"
            "\"last_rssi\":%d,\"last_len\":%u,\"gw_mac\":\"%s\",\"last_mac\":\"%s\","
            "\"heap_free\":%u,\"heap_largest\":%u}}",
            (unsigned long)diag.rawCb, (unsigned long)diag.lenDrop,
            (unsigned long)diag.rssiDrop, (unsigned long)diag.macDrop,
            (int)diag.lastRawRssi, (unsigned)diag.lastRawLen, gwStr, lastStr,
            (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  return off;
}

void sendJson(int code, const char *body, size_t len) {
  if (!gServer) return;
  gServer->client().setNoDelay(true);
  gServer->sendHeader("Access-Control-Allow-Origin", "*");
  gServer->sendHeader("Cache-Control", "no-store");
  gServer->sendHeader("Connection", "close");
  gServer->send_P(code, "application/json", body, len);
}

void sendJsonStr(int code, const String &body) {
  sendJson(code, body.c_str(), body.length());
}

void onWsEvent(uint8_t num, WStype_t type, uint8_t * /*payload*/, size_t /*len*/) {
  if (type == WStype_CONNECTED) {
    if (gWs && gWs->connectedClients() > 3) {
      gWs->disconnect(num);
      return;
    }
    gClientCount = gWs ? (uint8_t)gWs->connectedClients() : 0;
  } else if (type == WStype_DISCONNECTED) {
    gClientCount = gWs ? (uint8_t)gWs->connectedClients() : 0;
  }
}

void handleConfigGet() {
  const RadarConfig &cfg = CsiRadarApp::config();
  JsonDocument doc;
  doc["sensitivity"] = cfg.sensitivity;
  doc["secondary_ping"] = cfg.secondaryPing;
  doc["breath_node_manual"] = cfg.breathNodeManual;
  doc["calib_duration_sec"] = cfg.calibDurationSec;
  doc["lock_gateway_mac"] = cfg.lockGatewayMac;
  doc["ws_port"] = kWsPort;

  JsonObject sp = doc["sparky_pos"].to<JsonObject>();
  sp["floor"] = cfg.sparkyPos.floor;
  sp["x"] = serialized(String(cfg.sparkyPos.x, 3));
  sp["y"] = serialized(String(cfg.sparkyPos.y, 3));

  JsonArray nodes = doc["nodes"].to<JsonArray>();
  for (int i = 0; i < kNodeCount; i++) {
    JsonObject n = nodes.add<JsonObject>();
    n["id"] = cfg.nodes[i].id;
    n["label"] = cfg.nodes[i].label;
    n["name"] = cfg.nodes[i].name;
    n["floor"] = cfg.nodes[i].floor;
    n["x"] = serialized(String(cfg.nodes[i].x, 3));
    n["y"] = serialized(String(cfg.nodes[i].y, 3));
    char macStr[18] = {0};
    if (cfg.nodes[i].macValid) formatMac(cfg.nodes[i].mac, macStr);
    n["mac"] = macStr;
    n["threshold"] = serialized(String(cfg.nodes[i].threshold, 1));
    n["ping_ip"] = cfg.nodes[i].pingIp;
  }

  String out;
  serializeJson(doc, out);
  sendJsonStr(200, out);
}

void handleConfigPost() {
  if (!gServer) return;
  JsonDocument doc;
  if (deserializeJson(doc, gServer->arg("plain"))) {
    sendJsonStr(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }

  RadarConfig cfg = CsiRadarApp::config();
  if (doc["sensitivity"].is<int>()) {
    cfg.sensitivity = (uint8_t)constrain(doc["sensitivity"].as<int>(), 0, 2);
  }
  if (doc["secondary_ping"].is<bool>()) {
    cfg.secondaryPing = doc["secondary_ping"].as<bool>();
  }
  if (doc["breath_node_manual"].is<int>()) {
    int m = doc["breath_node_manual"].as<int>();
    cfg.breathNodeManual = (m >= 0 && m < kNodeCount) ? (uint8_t)m : 255;
  }
  if (doc["calib_duration_sec"].is<int>()) {
    cfg.calibDurationSec = (uint16_t)constrain(doc["calib_duration_sec"].as<int>(), 5, 120);
  }
  if (doc["lock_gateway_mac"].is<bool>()) {
    cfg.lockGatewayMac = doc["lock_gateway_mac"].as<bool>();
  }
  if (doc["sparky_pos"].is<JsonObject>()) {
    JsonObject sp = doc["sparky_pos"].as<JsonObject>();
    if (sp["floor"].is<int>()) cfg.sparkyPos.floor = (uint8_t)constrain(sp["floor"].as<int>(), 0, 2);
    if (sp["x"].is<float>() || sp["x"].is<double>()) {
      cfg.sparkyPos.x = constrain(sp["x"].as<float>(), 0.05f, 0.95f);
    }
    if (sp["y"].is<float>() || sp["y"].is<double>()) {
      cfg.sparkyPos.y = constrain(sp["y"].as<float>(), 0.05f, 0.95f);
    }
  }
  if (doc["nodes"].is<JsonArray>()) {
    for (JsonObject n : doc["nodes"].as<JsonArray>()) {
      int id = n["id"] | -1;
      if (id < 0 || id >= kNodeCount) continue;
      NodeConfig &dst = cfg.nodes[id];
      if (n["name"].is<const char *>()) strlcpy(dst.name, n["name"].as<const char *>(), sizeof(dst.name));
      if (n["floor"].is<int>()) dst.floor = (uint8_t)constrain(n["floor"].as<int>(), 0, 2);
      if (n["x"].is<float>() || n["x"].is<double>()) dst.x = constrain(n["x"].as<float>(), 0.05f, 0.95f);
      if (n["y"].is<float>() || n["y"].is<double>()) dst.y = constrain(n["y"].as<float>(), 0.05f, 0.95f);
      if (n["threshold"].is<float>() || n["threshold"].is<double>() || n["threshold"].is<int>()) {
        dst.threshold = constrain(n["threshold"].as<float>(), 5.0f, 95.0f);
      }
      if (n["ping_ip"].is<const char *>()) {
        strlcpy(dst.pingIp, n["ping_ip"].as<const char *>(), sizeof(dst.pingIp));
      }
      if (n["mac"].is<const char *>()) {
        const char *ms = n["mac"].as<const char *>();
        if (!ms || !ms[0]) {
          memset(dst.mac, 0, 6);
          dst.macValid = false;
        } else {
          uint8_t parsed[6];
          if (parseMac(ms, parsed)) {
            memcpy(dst.mac, parsed, 6);
            dst.macValid = true;
          }
        }
      }
    }
  }

  bool ok = CsiRadarApp::applyConfig(cfg, true);
  sendJsonStr(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"nvs save failed\"}");
}

void handleCalibrate() {
  uint16_t dur = 30;
  if (gServer && gServer->arg("plain").length()) {
    JsonDocument doc;
    if (!deserializeJson(doc, gServer->arg("plain")) && doc["duration_sec"].is<int>()) {
      dur = (uint16_t)constrain(doc["duration_sec"].as<int>(), 5, 120);
    }
  }
  if (!CsiRadarApp::running() && !CsiRadarApp::startCapture()) {
    sendJsonStr(503, "{\"ok\":false,\"error\":\"capture start failed (wifi or heap)\"}");
    return;
  }
  CsiRadarApp::calibrate(dur);
  sendJsonStr(200, String("{\"ok\":true,\"duration_sec\":") + dur + "}");
}

void handleScan() {
  ScanApInfo list[24];
  int n = CsiRadarApp::scanBssids(list, 24);
  JsonDocument doc;
  doc["ok"] = true;
  doc["count"] = n;
  JsonArray arr = doc["aps"].to<JsonArray>();
  for (int i = 0; i < n; i++) {
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = list[i].ssid;
    o["bssid"] = list[i].bssid;
    o["rssi"] = list[i].rssi;
    o["channel"] = list[i].channel;
  }
  String out;
  serializeJson(doc, out);
  sendJsonStr(200, out);
}

void handleState() {
  if (!ensureJsonBuf()) {
    sendJsonStr(500, "{\"ok\":false,\"error\":\"oom\"}");
    return;
  }
  size_t len = formatStateJson(gJsonBuf, kJsonBufSize, true, true);
  sendJson(200, gJsonBuf, len);
}

void handleControl() {
  if (!gServer) return;
  JsonDocument doc;
  if (deserializeJson(doc, gServer->arg("plain"))) {
    sendJsonStr(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  String act = doc["action"] | "";
  bool ok = true;
  if (act == "start") {
    ok = CsiRadarApp::startCapture();
  } else if (act == "stop") {
    CsiRadarApp::stopCapture();
  } else if (act == "pause") {
    CsiRadarApp::setPaused(true);
  } else if (act == "resume") {
    CsiRadarApp::setPaused(false);
  } else if (act == "toggle_pause") {
    CsiRadarApp::setPaused(!CsiRadarApp::paused());
  } else {
    sendJsonStr(400, "{\"ok\":false,\"error\":\"unknown action\"}");
    return;
  }
  sendJsonStr(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"failed\"}");
}

void handleExportCsv() {
  if (!gServer) return;
  CsvRecord *rows = (CsvRecord *)heap_caps_malloc(sizeof(CsvRecord) * kCsvRingCap,
                                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!rows) {
    sendJsonStr(500, "{\"ok\":false,\"error\":\"out of memory\"}");
    return;
  }
  int n = CsiRadarApp::copyCsvHistory(rows, kCsvRingCap);
  const RadarConfig &cfg = CsiRadarApp::config();

  gServer->client().setNoDelay(true);
  gServer->sendHeader("Access-Control-Allow-Origin", "*");
  gServer->sendHeader("Content-Disposition", "attachment; filename=\"sparky_csi_radar.csv\"");
  gServer->sendHeader("Connection", "close");
  gServer->setContentLength(CONTENT_LENGTH_UNKNOWN);
  gServer->send(200, "text/csv; charset=utf-8", "");

  String header = "ts_ms,level,bssid,rssi,pps,motion,status";
  for (int k = 0; k < kUsefulSubcarriers; k++) {
    header += ",sc";
    header += k;
  }
  header += "\n";
  gServer->sendContent(header);

  char line[320];
  for (int i = 0; i < n; i++) {
    const CsvRecord &r = rows[i];
    const NodeConfig &nc = cfg.nodes[r.nodeId % kNodeCount];
    char macStr[18] = "00:00:00:00:00:00";
    if (nc.macValid) formatMac(nc.mac, macStr);
    int off = snprintf(line, sizeof(line), "%lu,%s,%s,%d,%.1f,%.2f,%s",
                       (unsigned long)r.tsMs, nc.label, macStr, (int)r.rssi,
                       r.pps, r.motion, statusName((ZoneStatus)r.status));
    for (int k = 0; k < kUsefulSubcarriers && off < (int)sizeof(line) - 6; k++) {
      off += snprintf(line + off, sizeof(line) - off, ",%u", (unsigned)r.amps[k]);
    }
    if (off < (int)sizeof(line) - 2) {
      line[off++] = '\n';
      line[off] = 0;
    }
    gServer->sendContent(line);
  }
  gServer->sendContent("");
  heap_caps_free(rows);
}

}  // namespace

void buildStateJson(JsonObject out, bool includeHistory) {
  static RadarSnapshot snap;
  CsiRadarApp::snapshot(snap);
  const RadarConfig &cfg = CsiRadarApp::config();

  out["ts"] = (uint64_t)snap.tsMs;
  out["state"] = stateName(snap.state);
  out["running"] = snap.captureRunning;
  out["calib_progress"] = snap.calibProgress;
  out["ws_port"] = kWsPort;
  out["rx_total"] = snap.totalRxPackets;
  out["dropped"] = snap.droppedRing;
  out["pings"] = snap.pingSent;
  out["sensitivity"] = cfg.sensitivity;
  out["secondary_ping"] = cfg.secondaryPing;

  JsonObject sp = out["sparky_pos"].to<JsonObject>();
  sp["floor"] = cfg.sparkyPos.floor;
  sp["x"] = serialized(String(cfg.sparkyPos.x, 3));
  sp["y"] = serialized(String(cfg.sparkyPos.y, 3));

  JsonArray nodes = out["nodes"].to<JsonArray>();
  for (int i = 0; i < kNodeCount; i++) {
    JsonObject o = nodes.add<JsonObject>();
    const NodeConfig &nc = cfg.nodes[i];
    const NodeSnapshot &ns = snap.nodes[i];
    o["id"] = nc.id;
    o["label"] = nc.label;
    o["name"] = nc.name;
    o["floor"] = nc.floor;
    o["x"] = serialized(String(nc.x, 3));
    o["y"] = serialized(String(nc.y, 3));
    char macStr[18] = {0};
    if (nc.macValid) formatMac(nc.mac, macStr);
    o["mac"] = macStr;
    o["rssi"] = (int)ns.rssi;
    o["pps"] = (int)lroundf(ns.pps);
    o["motion"] = serialized(String(ns.motion, 1));
    o["threshold"] = serialized(String(nc.threshold, 1));
    o["baseline_var"] = serialized(String(ns.baselineVar, 4));
    o["status"] = statusName(ns.status);
  }
  (void)includeHistory;
}

void registerRoutes(WebServer &server) {
  gServer = &server;
  ensureJsonBuf();
  server.on("/api/radar/config", HTTP_GET, handleConfigGet);
  server.on("/api/radar/config", HTTP_POST, handleConfigPost);
  server.on("/api/radar/calibrate", HTTP_POST, handleCalibrate);
  server.on("/api/radar/scan", HTTP_GET, handleScan);
  server.on("/api/radar/state", HTTP_GET, handleState);
  server.on("/api/radar/control", HTTP_POST, handleControl);
  server.on("/api/radar/export", HTTP_GET, handleExportCsv);
  // WebSocketsServer is started LAZILY when Radar capture starts to save ~15 KB internal SRAM at boot.
  Serial.printf("csi_radar: web routes ready (/radar, /api/radar/*, lazy ws://:%u/ws/radar)\n",
                (unsigned)kWsPort);
}

void beginWs() {
  if (gWs) return;
  if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < 20000) {
    Serial.printf("csi_radar: skip WS start (low internal SRAM: %u)\n",
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    return;
  }
  ensureJsonBuf();
  gWs = new WebSocketsServer(kWsPort);
  if (!gWs) return;
  gWs->begin();
  gWs->onEvent(onWsEvent);
  Serial.printf("csi_radar: WS server started on :%u (heap=%u)\n",
                (unsigned)kWsPort, (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

void stopWs() {
  if (!gWs) return;
  gWs->close();
  delete gWs;
  gWs = nullptr;
  gClientCount = 0;
  Serial.printf("csi_radar: WS server stopped (heap=%u)\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

uint8_t wsClientCount() { return gClientCount; }

void poll(uint32_t nowMs) {
  if (!gWs) return;
  gWs->loop();
  gClientCount = (uint8_t)gWs->connectedClients();
  if (gClientCount == 0) return;

  // Throttled 8 Hz broadcast (125 ms) using zero-alloc PSRAM JSON buffer.
  if ((uint32_t)(nowMs - gLastBroadcastMs) < 125) return;
  gLastBroadcastMs = nowMs;

  if (!ensureJsonBuf()) return;
  bool sendAllSc = ((gFrameSeq++ & 1) == 0);
  size_t len = formatStateJson(gJsonBuf, kJsonBufSize, sendAllSc, false);
  if (len > 0) {
    gWs->broadcastTXT((uint8_t *)gJsonBuf, len);
  }
}

}  // namespace RadarWeb
}  // namespace CsiRadar
