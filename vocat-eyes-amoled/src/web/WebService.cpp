#include "WebService.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <LittleFS.h>
#include <FS.h>
#include <SD_MMC.h>
#include <math.h>

#include "../brain/Sensors.h"
#include "../brain/Metrics.h"
#include "../ui/Settings.h"
#include "../audio/AudioIo.h"
#include "../audio/Player.h"

static WebServer *server = nullptr;
static Sensors *sensors_ = nullptr;
static WebService::SettingsApplyFn apply_ = nullptr;

// Defined at the bottom of this file (large PROGMEM page).
extern const char kHtmlPage[];

// ---- audio playback state -----------------------------------------------------------
static File playFile_;
static bool playing_ = false;
static char playingName_[32] = {0};

static void sendJson(int code, const String &body) {
  if (!server) return;
  server->sendHeader("Access-Control-Allow-Origin", "*");
  server->send(code, "application/json", body);
}

// ---- settings ------------------------------------------------------------------------
static Settings readSettings() {
  Preferences p;
  Settings s;
  if (!p.begin("cfg", true)) return s;
  s.volume = p.getUChar("vol", s.volume);
  s.brightness = p.getUChar("bright", s.brightness);
  s.voice = p.getUChar("voice", s.voice) % Settings::VOICE_COUNT;
  s.wakeWord = p.getBool("wake", s.wakeWord);
  s.sounds = p.getBool("sounds", s.sounds);
  s.autonomous = p.getBool("auto", s.autonomous);
  s.talkEnd = p.getUChar("talkend", s.talkEnd) % Settings::TALK_END_COUNT;
  s.imuEnabled = p.getBool("imu", s.imuEnabled);
  s.audioEnabled = p.getBool("aud", s.audioEnabled);
  p.end();
  return s;
}

static void writeNvs(const String &body) {
  if (!server) return;
  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    sendJson(400, "{\"ok\":false,\"error\":\"bad json\"}");
    return;
  }
  Preferences p;
  if (!p.begin("cfg", false)) {
    sendJson(500, "{\"ok\":false,\"error\":\"NVS unavailable\"}");
    return;
  }
  if (doc["volume"].is<int>()) p.putUChar("vol", constrain(doc["volume"].as<int>(), 0, 100));
  if (doc["brightness"].is<int>()) p.putUChar("bright", constrain(doc["brightness"].as<int>(), 20, 100));
  if (doc["voice"].is<const char *>()) {
    for (int i = 0; i < Settings::VOICE_COUNT; i++)
      if (!strcmp(doc["voice"].as<const char *>(), Settings::VOICES[i])) {
        p.putUChar("voice", (uint8_t)i);
        break;
      }
  }
  if (doc["wakeWord"].is<bool>()) p.putBool("wake", doc["wakeWord"].as<bool>());
  if (doc["sounds"].is<bool>()) p.putBool("sounds", doc["sounds"].as<bool>());
  if (doc["autonomous"].is<bool>()) p.putBool("auto", doc["autonomous"].as<bool>());
  if (doc["talkEnd"].is<int>())
    p.putUChar("talkend", (uint8_t)constrain(doc["talkEnd"].as<int>(), 0, Settings::TALK_END_COUNT - 1));
  if (doc["imuEnabled"].is<bool>()) p.putBool("imu", doc["imuEnabled"].as<bool>());
  if (doc["audioEnabled"].is<bool>()) p.putBool("aud", doc["audioEnabled"].as<bool>());
  p.end();
  if (apply_) {
    Settings cur = readSettings();
    apply_(cur);
  }
  sendJson(200, "{\"ok\":true}");
}

// ---- audio helpers -------------------------------------------------------------------
static String cleanName(const String &in) {
  String out;
  for (size_t i = 0; i < in.length() && out.length() < 24; i++) {
    char c = in[i];
    if (isalnum((unsigned char)c) || c == '-' || c == '_') out += c;
  }
  if (!out.length()) out = "clip";
  return out;
}

static String queryName() {
  if (!server) return "";
  String v = server->arg("name");  // query parameter ?name=...
  if (!v.length()) return "";
  return cleanName(v);
}

static String resolveClip(const String &name) {
  if (!name.length()) return "";
  for (size_t i = 0; i < name.length(); i++) {
    char c = name[i];
    if (!(isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.')) return "";
  }
  const char *exts[] = {".vok", ".pcm", ".wav", ""};
  for (int i = 0; i < 4; i++) {
    String p = "/audio/" + name + exts[i];
    if (LittleFS.exists(p)) return p;
  }
  return "";
}

static void stopPlayback() {
  if (playFile_) playFile_.close();
  playing_ = false;
  playingName_[0] = 0;
}

static bool startPlayback(const String &name) {
  stopPlayback();
  String p = resolveClip(name);
  if (!p.length()) return false;
  playFile_ = LittleFS.open(p, "r");
  if (!playFile_) return false;
  playing_ = true;
  strncpy(playingName_, name.c_str(), sizeof(playingName_) - 1);
  Metrics::log("play", name.c_str());
  Serial.printf("playback: %s\n", p.c_str());
  return true;
}

// Convert a PCM16 WAV to raw s16le 16 kHz mono. Supports mono/stereo and any rate
// (linear resample). Falls back to a direct copy for the fast path.
static bool convertWavToVok(const String &in, const String &out) {
  File fi = LittleFS.open(in, "r");
  if (!fi) return false;
  uint8_t h[12];
  if (fi.read(h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) {
    fi.close();
    return false;
  }
  uint16_t fmt = 0, ch = 0, bits = 0;
  uint32_t rate = 0, dataOff = 0, dataLen = 0;
  while (fi.position() + 8 <= fi.size()) {
    uint8_t ck[8];
    if (fi.read(ck, 8) != 8) break;
    uint32_t sz = (uint32_t)ck[4] | ((uint32_t)ck[5] << 8) | ((uint32_t)ck[6] << 16) | ((uint32_t)ck[7] << 24);
    uint32_t pos = fi.position();
    if (!memcmp(ck, "fmt ", 4)) {
      uint8_t f[16];
      uint32_t rd = sz < 16 ? sz : 16;
      if (fi.read(f, rd) != rd) break;
      fmt = (uint16_t)f[0] | ((uint16_t)f[1] << 8);
      ch = (uint16_t)f[2] | ((uint16_t)f[3] << 8);
      rate = (uint32_t)f[4] | ((uint32_t)f[5] << 8) | ((uint32_t)f[6] << 16) | ((uint32_t)f[7] << 24);
      bits = (uint16_t)f[14] | ((uint16_t)f[15] << 8);
    } else if (!memcmp(ck, "data", 4)) {
      dataOff = pos;
      dataLen = sz;
      break;
    }
    fi.seek(pos + sz + (sz & 1));
  }
  fi.close();
  if (!dataOff || !rate || !ch || bits != 16 || fmt != 1) return false;

  fi = LittleFS.open(in, "r");
  fi.seek(dataOff);
  uint32_t avail = fi.size() - dataOff;
  uint32_t len = dataLen < avail ? dataLen : avail;
  if (len < 2 || len > 4u * 1024 * 1024) {
    fi.close();
    return false;
  }
  uint8_t *raw = (uint8_t *)malloc(len);
  if (!raw) {
    fi.close();
    return false;
  }
  size_t rd = fi.read(raw, len);
  fi.close();
  if (rd != len) {
    free(raw);
    return false;
  }
  int16_t *samples = (int16_t *)raw;
  uint32_t frames = len / (2 * ch);
  File fo = LittleFS.open(out, "w");
  if (!fo) {
    free(raw);
    return false;
  }
  if (frames < 2 || (rate == 16000 && ch == 1)) {
    fo.write(raw, len);  // already 16 kHz mono (or too short to resample)
  } else {
    float *mono = (float *)malloc(sizeof(float) * frames);
    if (!mono) {
      fo.close();
      free(raw);
      return false;
    }
    for (uint32_t i = 0; i < frames; i++) {
      if (ch == 1) {
        mono[i] = samples[i] / 32768.0f;
      } else {
        float s = 0;
        for (uint16_t c = 0; c < ch; c++) s += samples[i * ch + c];
        mono[i] = s / (ch * 32768.0f);
      }
    }
    double ratio = (double)rate / 16000.0;
    uint32_t outFrames = (uint32_t)((double)frames / ratio);
    if (outFrames == 0) outFrames = 1;
    const int CHUNK = 512;
    int16_t outBuf[CHUNK];
    for (uint32_t j = 0; j < outFrames; j += CHUNK) {
      uint32_t n = (outFrames - j) < CHUNK ? (outFrames - j) : CHUNK;
      for (uint32_t k = 0; k < n; k++) {
        double sp = (double)(j + k) * ratio;
        uint32_t i0 = (uint32_t)sp;
        float frac = (float)(sp - i0);
        if (i0 + 1 >= frames) i0 = frames - 2;
        float v = mono[i0] * (1.0f - frac) + mono[i0 + 1] * frac;
        int iv = (int)(v * 32767.0f);
        if (iv > 32767) iv = 32767;
        if (iv < -32768) iv = -32768;
        outBuf[k] = (int16_t)iv;
      }
      fo.write((uint8_t *)outBuf, n * sizeof(int16_t));
    }
    free(mono);
  }
  fo.close();
  free(raw);
  return true;
}

// Called once the upload is complete: convert (if WAV) and store as /audio/<name>.vok.
static void finalizeUpload(String name) {
  name = cleanName(name);
  const char *tmp = "/audio/_upload.tmp";
  if (!LittleFS.exists(tmp)) {
    sendJson(500, "{\"ok\":false,\"error\":\"no upload data\"}");
    return;
  }
  uint8_t h[4] = {0};
  File fi = LittleFS.open(tmp, "r");
  if (fi) {
    fi.read(h, 4);
    fi.close();
  }
  bool riff = !memcmp(h, "RIFF", 4);
  String out = "/audio/" + name + ".vok";
  if (LittleFS.exists(out)) LittleFS.remove(out);
  bool ok = false;
  if (riff) {
    ok = convertWavToVok(tmp, out);
  } else {
    ok = LittleFS.rename(tmp, out);  // raw s16le 16 kHz mono
  }
  if (!ok) {
    // Last resort: keep the raw bytes so the user still gets the clip.
    if (LittleFS.exists(out)) LittleFS.remove(out);
    ok = LittleFS.rename(tmp, out);
  }
  if (LittleFS.exists(tmp) && ok) LittleFS.remove(tmp);
  if (ok) {
    Serial.printf("audio: stored %s (%s)\n", out.c_str(), riff ? "wav->pcm" : "raw");
    sendJson(200, String("{\"ok\":true,\"name\":\"") + name + "\"}");
  } else {
    sendJson(500, "{\"ok\":false,\"error\":\"store failed\"}");
  }
}

// ---- HTTP handlers -------------------------------------------------------------------
static void handleRoot() {
  if (!server) return;
  server->sendHeader("Access-Control-Allow-Origin", "*");
  server->send_P(200, "text/html", kHtmlPage);
}

static void handleApiInfo() {
  if (!sensors_) {
    sendJson(503, "{\"error\":\"no sensors\"}");
    return;
  }
  const SensorState &s = sensors_->state();
  JsonDocument doc;
  doc["device"] = "voki-esp32s3";
  doc["fw"] = "1.0.0";
  doc["heap"] = ESP.getFreeHeap();
  doc["rtcValid"] = s.rtcValid;
  doc["time"] = String((int)s.clock.hour) + ":" + (s.clock.minute < 10 ? "0" : "") + String((int)s.clock.minute);
  doc["netOk"] = WiFi.status() == WL_CONNECTED;
  doc["ip"] = WiFi.localIP().toString();
  doc["batteryValid"] = s.battery.valid;
  doc["batteryPct"] = s.battery.percent;
  doc["batteryMv"] = s.battery.millivolts;
  doc["charging"] = s.battery.charging;
  String out;
  serializeJson(doc, out);
  sendJson(200, out);
}

static void handleApiStats() {
  sendJson(200, Metrics::statsJson());
}

static void handleApiStatsExport() {
  if (!server) return;
  String csv = Metrics::historyCsv();
  server->sendHeader("Content-Disposition", "attachment; filename=\"metrics.csv\"");
  server->send(200, "text/csv", csv);
}

// ---- SD file manager -----------------------------------------------------------------
static String gFsDir;
static String gFsName;

// Translate a browser path ("/", "/music") to an SD path. SD_MMC is mounted
// with base "/sdcard", so the FS API prepends it automatically.
static String fsPath(const String &p) {
  if (p.length() == 0 || p == "/") return "/";
  if (p.indexOf("..") >= 0) return "";
  if (p[0] != '/') return "";
  return p;
}

static const char *contentTypeFor(const String &name) {
  String n = name;
  n.toLowerCase();
  if (n.endsWith(".mp3")) return "audio/mpeg";
  if (n.endsWith(".wav")) return "audio/wav";
  if (n.endsWith(".vok")) return "audio/L16";
  if (n.endsWith(".txt") || n.endsWith(".csv") || n.endsWith(".log")) return "text/plain";
  if (n.endsWith(".json")) return "application/json";
  if (n.endsWith(".jpg") || n.endsWith(".jpeg")) return "image/jpeg";
  if (n.endsWith(".png")) return "image/png";
  return "application/octet-stream";
}

static void handleFsList() {
  String sp = fsPath(server->arg("path"));
  String out = "[";
  if (!sp.length()) {
    sendJson(400, "{\"error\":\"bad path\"}");
    return;
  }
  File dir = SD_MMC.open(sp);
  if (!dir || !dir.isDirectory()) {
    dir.close();
    sendJson(404, "{\"error\":\"not found\"}");
    return;
  }
  bool first = true;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    String name = f.name();
    int slash = name.lastIndexOf('/');
    String base = slash >= 0 ? name.substring(slash + 1) : name;
    if (base == "_upload.tmp") continue;
    if (!first) out += ",";
    out += "{\"name\":\"" + base + "\",\"dir\":" + (f.isDirectory() ? "true" : "false") +
           ",\"size\":" + String((unsigned long)f.size()) + "}";
    first = false;
  }
  dir.close();
  out += "]";
  sendJson(200, out);
}

static void handleFsUploadChunk() {
  HTTPUpload &up = server->upload();
  if (up.status == UPLOAD_FILE_START) {
    gFsDir = server->arg("path");
    gFsName = up.filename;
    int slash = gFsName.lastIndexOf('/');
    if (slash >= 0) gFsName = gFsName.substring(slash + 1);
    // sanitize
    String clean;
    for (size_t i = 0; i < gFsName.length() && clean.length() < 64; i++) {
      char c = gFsName[i];
      if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.') clean += c;
    }
    if (!clean.length()) clean = "upload.bin";
    gFsName = clean;
    String dir = fsPath(gFsDir);
    if (!dir.length() || !SD_MMC.exists(dir)) SD_MMC.mkdir(dir);
    String tmp = dir + "/_upload.tmp";
    if (SD_MMC.exists(tmp)) SD_MMC.remove(tmp);
    File f = SD_MMC.open(tmp, FILE_WRITE);
    if (f) f.close();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    String tmp = fsPath(gFsDir) + "/_upload.tmp";
    File f = SD_MMC.open(tmp, FILE_APPEND);
    if (f) {
      f.write(up.buf, up.currentSize);
      f.close();
    }
  }
}

static void handleFsUploadDone() {
  String dir = fsPath(gFsDir);
  String tmp = dir + "/_upload.tmp";
  String dst = dir + "/" + gFsName;
  if (!SD_MMC.exists(tmp)) {
    sendJson(500, "{\"ok\":false,\"error\":\"no data\"}");
    return;
  }
  if (SD_MMC.exists(dst)) SD_MMC.remove(dst);
  bool ok = SD_MMC.rename(tmp, dst);
  if (ok) {
    Serial.printf("fs: stored %s\n", dst.c_str());
    sendJson(200, "{\"ok\":true,\"path\":\"" + gFsDir + "/" + gFsName + "\"}");
  } else {
    sendJson(500, "{\"ok\":false,\"error\":\"rename failed\"}");
  }
}

static void handleFsDownload() {
  String sp = fsPath(server->arg("path"));
  if (!sp.length()) {
    sendJson(400, "{\"error\":\"bad path\"}");
    return;
  }
  File f = SD_MMC.open(sp);
  if (!f || f.isDirectory()) {
    if (f) f.close();
    sendJson(404, "{\"error\":\"not found\"}");
    return;
  }
  server->chunkResponseBegin(contentTypeFor(sp));
  uint8_t buf[512];
  while (f.available()) {
    size_t n = f.read(buf, sizeof(buf));
    if (!n) break;
    server->chunkWrite((const char *)buf, n);
  }
  f.close();
  server->chunkResponseEnd();
}

static void handleFsDelete() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["path"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"path required\"}");
    return;
  }
  String sp = fsPath(String(doc["path"].as<const char *>()));
  if (!sp.length() || sp == "/") {
    sendJson(400, "{\"ok\":false,\"error\":\"bad path\"}");
    return;
  }
  bool ok;
  File f = SD_MMC.open(sp);
  if (f && f.isDirectory()) {
    f.close();
    ok = SD_MMC.rmdir(sp);
  } else {
    if (f) f.close();
    ok = SD_MMC.remove(sp);
  }
  sendJson(ok ? 200 : 404, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
}

static void handleFsMkdir() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["path"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"path required\"}");
    return;
  }
  String sp = fsPath(String(doc["path"].as<const char *>()));
  if (!sp.length() || sp == "/") {
    sendJson(400, "{\"ok\":false,\"error\":\"bad path\"}");
    return;
  }
  bool ok = SD_MMC.mkdir(sp);
  sendJson(ok ? 200 : 500, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"mkdir failed\"}");
}

static String settingsJson() {
  Settings s = readSettings();
  JsonDocument doc;
  doc["volume"] = s.volume;
  doc["brightness"] = s.brightness;
  doc["voice"] = s.voiceName();
  doc["wakeWord"] = s.wakeWord;
  doc["sounds"] = s.sounds;
  doc["autonomous"] = s.autonomous;
  doc["talkEnd"] = (int)s.talkEnd;
  doc["imuEnabled"] = s.imuEnabled;
  doc["audioEnabled"] = s.audioEnabled;
  String out;
  serializeJson(doc, out);
  return out;
}

static void handleApiSettingsGet() {
  sendJson(200, settingsJson());
}

static void handleApiSettingsPost() {
  writeNvs(server->arg("plain"));
}

static void handleApiAudioList() {
  String out = "[";
  File root = LittleFS.open("/audio");
  if (root) {
    bool first = true;
    for (File f = root.openNextFile(); f; f = root.openNextFile()) {
      String n = f.name();
      int slash = n.lastIndexOf('/');
      if (slash >= 0) n = n.substring(slash + 1);
      if (n == "_upload.tmp") continue;
      if (!first) out += ",";
      out += "\"" + n + "\"";
      first = false;
    }
  }
  out += "]";
  sendJson(200, out);
}

static void handleApiAudioPlay() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["name"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"name required\"}");
    return;
  }
  bool ok = startPlayback(String(doc["name"].as<const char *>()));
  sendJson(ok ? 200 : 404, ok ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
}

static void handleApiAudioDelete() {
  JsonDocument doc;
  if (deserializeJson(doc, server->arg("plain")) || !doc["name"].is<const char *>()) {
    sendJson(400, "{\"ok\":false,\"error\":\"name required\"}");
    return;
  }
  String name = cleanName(doc["name"].as<const char *>());
  if (playing_ && !strcmp(playingName_, name.c_str())) stopPlayback();
  bool removed = false;
  const char *exts[] = {".vok", ".pcm", ".wav", ""};
  for (int i = 0; i < 4; i++) {
    String p = "/audio/" + name + exts[i];
    if (LittleFS.exists(p)) {
      LittleFS.remove(p);
      removed = true;
    }
  }
  sendJson(removed ? 200 : 404, removed ? "{\"ok\":true}" : "{\"ok\":false,\"error\":\"not found\"}");
}

// Multipart upload: stream the file to a temp path. The handler is void(); the
// current chunk is read from server->upload().
static void handleAudioUpload() {
  HTTPUpload &up = server->upload();
  if (up.status == UPLOAD_FILE_START) {
    if (!LittleFS.exists("/audio")) LittleFS.mkdir("/audio");
    File f = LittleFS.open("/audio/_upload.tmp", "w");
    if (f) f.close();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    File f = LittleFS.open("/audio/_upload.tmp", "a");
    if (f) {
      f.write(up.buf, up.currentSize);
      f.close();
    }
  }
}

static void handleAudioUploadDone() {
  finalizeUpload(queryName());
}

void WebService::begin(Sensors *sensors, SettingsApplyFn apply) {
  sensors_ = sensors;
  apply_ = apply;
  server = new WebServer(80);

  if (!LittleFS.exists("/audio")) LittleFS.mkdir("/audio");

  server->on("/", handleRoot);
  server->on("/api/info", handleApiInfo);
  server->on("/api/stats", handleApiStats);
  server->on("/api/stats/export", handleApiStatsExport);
  server->on("/api/fs/list", handleFsList);
  server->on("/api/fs/upload", HTTP_POST, handleFsUploadDone, handleFsUploadChunk);
  server->on("/api/fs/download", handleFsDownload);
  server->on("/api/fs/delete", HTTP_POST, handleFsDelete);
  server->on("/api/fs/mkdir", HTTP_POST, handleFsMkdir);
  server->on("/api/settings", HTTP_GET, handleApiSettingsGet);
  server->on("/api/settings", HTTP_POST, handleApiSettingsPost);
  server->on("/api/audio/list", handleApiAudioList);
  server->on("/api/audio/play", HTTP_POST, handleApiAudioPlay);
  server->on("/api/audio/delete", HTTP_POST, handleApiAudioDelete);
  server->on("/api/audio", HTTP_POST, handleAudioUploadDone, handleAudioUpload);
  server->onNotFound(handleRoot);
  server->begin();

  Serial.printf("web: ready at http://%s/\n", WiFi.localIP().toString().c_str());
}

void WebService::poll(Sensors *sensors, uint32_t nowMs) {
  (void)nowMs;
  if (server) server->handleClient();
}

void WebService::pollPlayback(Player &player) {
  if (!playing_) return;
  if (!playFile_) {
    playing_ = false;
    return;
  }
  // Queue at most ~1.5 s ahead so we never drop samples and never block the
  // main loop. The Player task drains the ring and enables the PA.
  if (player.queuedSeconds() > 1.5f) return;
  int16_t buf[512];
  size_t got = playFile_.read((uint8_t *)buf, sizeof(buf));
  size_t samples = got / sizeof(int16_t);
  if (samples == 0) {
    playing_ = false;
    playFile_.close();
    playingName_[0] = 0;
    Serial.println("playback: done");
    return;
  }
  player.push16k(buf, samples);
}

bool WebService::isPlaying() { return playing_; }

// ---- HTML ----------------------------------------------------------------------------
const char kHtmlPage[] = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Voki</title>
<style>
:root{color-scheme:dark}
*{box-sizing:border-box}
body{font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:#0f1115;color:#e8edf5;margin:0;padding:16px;line-height:1.5}
h1{font-size:22px;margin:0 0 8px}
h2{font-size:16px;margin:18px 0 8px;color:#9fd0ff}
nav{display:flex;gap:8px;margin:8px 0 16px}
nav button{flex:0 0 auto}
button{cursor:pointer;border:none;border-radius:9px;padding:9px 14px;font-size:14px;background:#2a3242;color:#e8edf5}
button.active{background:#3a7bd5;color:#fff}
button:active{transform:translateY(1px)}
.card{background:#171b23;border:1px solid #232a36;border-radius:14px;padding:14px;max-width:520px}
label{display:block;margin:12px 0 4px;font-size:13px;color:#9fb0c8}
input[type=range]{width:100%}
select,input[type=text]{width:100%;padding:8px;border-radius:8px;background:#0f131a;color:#e8edf5;border:1px solid #2a3242}
.row{display:flex;align-items:center;justify-content:space-between;gap:12px;padding:8px 0;border-bottom:1px solid #1e2530}
.row:last-child{border-bottom:none}
.switch{position:relative;width:46px;height:26px;flex:0 0 auto}
.switch input{opacity:0;width:0;height:0}
.slider{position:absolute;inset:0;background:#333b4a;border-radius:26px;transition:.15s}
.slider:before{content:"";position:absolute;width:20px;height:20px;left:3px;top:3px;background:#fff;border-radius:50%;transition:.15s}
input:checked+.slider{background:#3a7bd5}
input:checked+.slider:before{transform:translateX(20px)}
#saved{position:fixed;left:50%;transform:translateX(-50%);bottom:18px;background:#173a2a;border:1px solid #2e6b4f;color:#9df0c0;padding:8px 16px;border-radius:10px;opacity:0;transition:.2s;pointer-events:none}
#saved.show{opacity:1}
.item{display:flex;align-items:center;justify-content:space-between;gap:8px;padding:8px 0;border-bottom:1px solid #1e2530}
.item:last-child{border-bottom:none}
.item .nm{overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.item .btns{display:flex;gap:6px;flex:0 0 auto}
.item .btns button{padding:6px 10px;font-size:12px;background:#2a3242}
.item .btns button.play{background:#245a3a}
.item .btns button.del{background:#5a2430}
.muted{color:#8fa0b8;font-size:12px}
code{background:#0f131a;padding:2px 6px;border-radius:6px;font-size:12px;word-break:break-all}
.barRow{display:flex;align-items:center;gap:8px;margin:4px 0}
.barWrap{position:relative;flex:1;height:20px;background:#0f131a;border-radius:6px;overflow:hidden}
.bar{height:100%;background:linear-gradient(90deg,#245a3a,#3a7bd5)}
.barLbl{position:absolute;left:8px;top:2px;font-size:12px;color:#e8edf5}
.barVal{flex:0 0 42px;text-align:right;font-size:12px;color:#9fb0c8}
</style>
</head>
<body>
<h1>Voki</h1>
<nav>
  <button id="tab-settings" class="active" onclick="showTab('settings')">Settings</button>
  <button id="tab-tools" onclick="showTab('tools')">Tools</button>
  <button id="tab-stats" onclick="showTab('stats')">Stats</button>
  <button id="tab-files" onclick="showTab('files')">Files</button>
</nav>

<section id="settings">
  <div class="card">
    <label>Volume <span id="volVal">60%</span></label>
    <input id="vol" type="range" min="0" max="100" step="5" value="60">
    <label>Brightness <span id="bVal">100%</span></label>
    <input id="b" type="range" min="20" max="100" step="5" value="100">
    <label>Voice</label>
    <select id="voice"></select>
    <label>Conversation end after</label>
    <select id="talkEnd"></select>
    <div class="row"><span>Wake word (Hi ESP)</span><label class="switch"><input id="wake" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Face sounds</span><label class="switch"><input id="sounds" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>Autonomous</span><label class="switch"><input id="auto" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>React to motion (IMU)</span><label class="switch"><input id="imu" type="checkbox"><span class="slider"></span></label></div>
    <div class="row"><span>React to sound</span><label class="switch"><input id="aud" type="checkbox"><span class="slider"></span></label></div>
    <div style="margin-top:14px"><button onclick="save()">Save settings</button></div>
    <p class="muted">Changes are applied immediately and persist in flash.</p>
  </div>
</section>

<section id="tools" hidden>
  <div class="card">
    <h2>Audio clips</h2>
    <form id="up" onsubmit="return upload(event)">
      <label>File (WAV 16-bit PCM or raw s16le 16 kHz mono)</label>
      <input id="file" name="file" type="file" accept="audio/*,.wav,.pcm">
      <label>Name</label>
      <input id="name" type="text" placeholder="clip" maxlength="24">
      <div style="margin-top:12px"><button type="submit">Upload &amp; play</button></div>
    </form>
    <div id="list"></div>
    <p class="muted">From the network (multipart, works with curl):</p>
    <p><code>curl -F "file=@clip.wav" "http://DEVICE/api/audio?name=clip"</code></p>
    <p><code>curl -X POST -d '{"name":"clip"}' "http://DEVICE/api/audio/play"</code></p>
  </div>
</section>

<section id="stats" hidden>
  <div class="card">
    <h2>Statistics</h2>
    <div class="row"><span>Uptime</span><span id="stUptime">-</span></div>
    <div class="row"><span>Free heap</span><span id="stHeap">-</span></div>
    <div class="row"><span>Wi-Fi RSSI</span><span id="stRssi">-</span></div>
    <div class="row"><span>IP</span><span id="stIp">-</span></div>
    <div class="row"><span>Events logged</span><span id="stLines">-</span></div>
    <h2>Top faces</h2>
    <div id="topFaces"></div>
    <h2>Event counts</h2>
    <div id="typeCounts"></div>
    <h2>Recent events</h2>
    <div id="recent"></div>
    <div style="margin-top:12px"><a href="/api/stats/export"><button type="button">Download full history (CSV)</button></a></div>
  </div>
</section>

<div id="saved">Saved</div>

<section id="files" hidden>
  <div class="card">
    <h2>SD card</h2>
    <div class="row"><span class="nm" id="fsPathLbl">/</span>
      <span class="btns"><button onclick="fsUp()">Up</button><button onclick="loadFs('/')">Root</button></span></div>
    <div id="fsList"></div>
    <h2>Upload</h2>
    <form id="fsUpForm" onsubmit="return fsUpload(event)">
      <input id="fsFile" type="file">
      <div style="margin-top:10px"><button type="submit">Upload here</button></div>
    </form>
    <div style="margin-top:10px"><button onclick="fsMkdir()">New folder</button></div>
    <p class="muted">Browses the microSD card (mounted at /sdcard). Paths are relative to the card root.</p>
  </div>
</section>

<script>
const VOICES=["Puck","Charon","Kore","Fenrir","Aoede","Leda","Orus","Zephyr"];
const TALKEND=[10,20,30,60];
function showTab(t){
  document.getElementById('settings').hidden = t!=='settings';
  document.getElementById('tools').hidden = t!=='tools';
  document.getElementById('stats').hidden = t!=='stats';
  document.getElementById('files').hidden = t!=='files';
  document.getElementById('tab-settings').classList.toggle('active', t==='settings');
  document.getElementById('tab-tools').classList.toggle('active', t==='tools');
  document.getElementById('tab-stats').classList.toggle('active', t==='stats');
  document.getElementById('tab-files').classList.toggle('active', t==='files');
  if(t==='tools') loadList();
  if(t==='stats'){ loadStats(); if(!window._st) window._st=setInterval(loadStats,5000); }
  else { if(window._st){ clearInterval(window._st); window._st=null; } }
  if(t==='files') loadFs(window._fsPath||'/');
}
function flash(){const e=document.getElementById('saved');e.classList.add('show');setTimeout(()=>e.classList.remove('show'),1200);}
async function load(){
  try{
    const r=await fetch('/api/settings'); const d=await r.json();
    document.getElementById('vol').value=d.volume; document.getElementById('volVal').textContent=d.volume+'%';
    document.getElementById('b').value=d.brightness; document.getElementById('bVal').textContent=d.brightness+'%';
    const vs=document.getElementById('voice'); vs.innerHTML='';
    VOICES.forEach(v=>{const o=document.createElement('option');o.value=v;o.textContent=v;vs.appendChild(o);});
    vs.value=d.voice;
    const te=document.getElementById('talkEnd'); te.innerHTML='';
    TALKEND.forEach((s,i)=>{const o=document.createElement('option');o.value=i;o.textContent=s+' s';te.appendChild(o);});
    te.value=d.talkEnd;
    document.getElementById('wake').checked=!!d.wakeWord;
    document.getElementById('sounds').checked=!!d.sounds;
    document.getElementById('auto').checked=!!d.autonomous;
    document.getElementById('imu').checked=!!d.imuEnabled;
    document.getElementById('aud').checked=!!d.audioEnabled;
  }catch(e){console.log(e);}
}
document.getElementById('vol').oninput=e=>document.getElementById('volVal').textContent=e.target.value+'%';
document.getElementById('b').oninput=e=>document.getElementById('bVal').textContent=e.target.value+'%';
async function save(){
  const body={
    volume:+document.getElementById('vol').value,
    brightness:+document.getElementById('b').value,
    voice:document.getElementById('voice').value,
    wakeWord:document.getElementById('wake').checked,
    sounds:document.getElementById('sounds').checked,
    autonomous:document.getElementById('auto').checked,
    talkEnd:+document.getElementById('talkEnd').value,
    imuEnabled:document.getElementById('imu').checked,
    audioEnabled:document.getElementById('aud').checked
  };
  try{await fetch('/api/settings',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)});flash();}catch(e){}
}
async function loadList(){
  const el=document.getElementById('list'); el.innerHTML='<p class="muted">loading…</p>';
  try{
    const r=await fetch('/api/audio/list'); const d=await r.json();
    if(!d.length){el.innerHTML='<p class="muted">No clips yet.</p>';return;}
    el.innerHTML='';
    d.forEach(n=>{
      const row=document.createElement('div');row.className='item';
      row.innerHTML='<span class="nm">'+n+'</span>'+
        '<span class="btns"><button class="play" onclick="play(\''+n+'\')">Play</button>'+
        '<button class="del" onclick="del(\''+n+'\')">Delete</button></span>';
      el.appendChild(row);
    });
  }catch(e){el.innerHTML='<p class="muted">error</p>';}
}
async function play(n){try{await fetch('/api/audio/play',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:n})});flash();}catch(e){}}
async function del(n){if(!confirm('Delete '+n+'?'))return;try{await fetch('/api/audio/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:n})});loadList();}catch(e){}}
async function loadStats(){
  try{
    const d=await (await fetch('/api/stats')).json();
    document.getElementById('stUptime').textContent=d.uptime+' s';
    document.getElementById('stHeap').textContent=d.heap+' B';
    document.getElementById('stRssi').textContent=(d.rssi||0)+' dBm';
    document.getElementById('stIp').textContent=d.ip||'-';
    document.getElementById('stLines').textContent=d.lines;
    const tc=document.getElementById('typeCounts'); tc.innerHTML='';
    d.types.forEach(t=>{ if(t.count>0){ const row=document.createElement('div'); row.className='item'; row.innerHTML='<span class="nm">'+t.type+'</span><span>'+t.count+'</span>'; tc.appendChild(row); }});
    const tp=document.getElementById('topFaces'); tp.innerHTML='';
    const max=d.top.length?d.top[0].count:1;
    d.top.forEach(t=>{ const row=document.createElement('div'); row.className='barRow'; row.innerHTML='<div class="barWrap"><div class="bar" style="width:'+Math.round(100*t.count/max)+'%"></div><span class="barLbl">'+t.name+'</span></div><span class="barVal">'+t.count+'</span>'; tp.appendChild(row); });
    const rc=document.getElementById('recent'); rc.innerHTML='';
    d.recent.forEach(e=>{ const row=document.createElement('div'); row.className='item'; row.innerHTML='<span class="nm">'+e.up+'s '+e.type+' '+e.detail+'</span><span>'+(+e.value).toFixed(2)+'</span>'; rc.appendChild(row); });
  }catch(e){}
}
async function upload(ev){
  ev.preventDefault();
  const f=document.getElementById('file').files[0]; if(!f){alert('Pick a file');return false;}
  const fd=new FormData(); fd.append('file',f);
  const name=document.getElementById('name').value.trim();
  try{
    const r=await fetch('/api/audio'+(name?('?name='+encodeURIComponent(name)):''),{method:'POST',body:fd});
    const d=await r.json();
    if(!d.ok){alert('Upload failed: '+(d.error||'?'));return false;}
    flash();
    if(d.name) await play(d.name);
    loadList();
  }catch(e){alert('Upload error');}
  return false;
}
async function loadFs(path){
  window._fsPath = path || '/';
  const lbl=document.getElementById('fsPathLbl'); if(lbl) lbl.textContent=window._fsPath;
  const el=document.getElementById('fsList'); if(!el) return;
  el.innerHTML='<p class="muted">loading...</p>';
  try{
    const d=await (await fetch('/api/fs/list?path='+encodeURIComponent(window._fsPath))).json();
    if(!Array.isArray(d)){ el.innerHTML='<p class="muted">'+((d&&d.error)||'error')+'</p>'; return; }
    if(!d.length){ el.innerHTML='<p class="muted">empty</p>'; return; }
    el.innerHTML='';
    d.forEach(e=>{
      const row=document.createElement('div'); row.className='item';
      const p = window._fsPath + (window._fsPath==='/'?'':'/') + e.name;
      const left = e.dir ? '<a href="#" onclick="loadFs(\''+p+'\');return false">[dir] '+e.name+'</a>'
                         : '<a href="/api/fs/download?path='+encodeURIComponent(p)+'">'+e.name+'</a>';
      row.innerHTML='<span class="nm">'+left+'</span><span class="btns"><span class="muted">'+(e.dir?'':e.size)+'</span><button class="del" onclick="fsDel(\''+p+'\')">Del</button></span>';
      el.appendChild(row);
    });
  }catch(e){ el.innerHTML='<p class="muted">error</p>'; }
}
function fsUp(){ const p=window._fsPath||'/'; if(p==='/') return; const parts=p.split('/'); parts.pop(); loadFs(parts.join('/')||'/'); }
async function fsDel(p){ if(!confirm('Delete '+p+'?')) return; try{ await fetch('/api/fs/delete',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p})}); loadFs(window._fsPath); }catch(e){} }
async function fsMkdir(){ const n=prompt('Folder name'); if(!n) return; const p=(window._fsPath||'/')+(window._fsPath==='/'?'':'/')+n; try{ await fetch('/api/fs/mkdir',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({path:p})}); loadFs(window._fsPath); }catch(e){} }
async function fsUpload(ev){ ev.preventDefault(); const f=document.getElementById('fsFile').files[0]; if(!f){alert('Pick a file');return false;} const fd=new FormData(); fd.append('file',f); try{ const r=await fetch('/api/fs/upload?path='+encodeURIComponent(window._fsPath||'/'),{method:'POST',body:fd}); const d=await r.json(); if(!d.ok){alert('Upload failed');return false;} flash(); loadFs(window._fsPath); }catch(e){alert('Upload error');} return false; }
load();
if(location.search.indexOf('tools')>=0) showTab('tools');
</script>
</body>
</html>
)rawliteral";