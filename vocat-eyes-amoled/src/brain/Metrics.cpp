#include "Metrics.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <SD_MMC.h>
#include <LittleFS.h>
#include <FS.h>
#include <time.h>
#include <stdio.h>
#include <string.h>
#include <freertos/FreeRTOS.h>
#include <freertos/portmacro.h>

namespace {

const int MAXBUF = 64;
const int LINE_LEN = 96;

struct Ev {
  uint32_t up;  // uptime seconds
  char type[12];
  char detail[28];
  float val;
};

Ev buf_[MAXBUF];
volatile int head_ = 0, tail_ = 0;
portMUX_TYPE mux_;

// ---- in-memory aggregates -----------------------------------------------------------
const int NTYPES = 12;
const char *TYPE_NAMES[NTYPES] = {"face", "act",   "touch", "imu",   "audio", "wifi",
                                  "info", "button", "play", "boot", "error", "other"};
uint32_t counts_[NTYPES];

const int TOPN = 24;
char topName_[TOPN][24];
uint32_t topCount_[TOPN];
int topN_ = 0;

const int NRECENT = 60;
Ev recent_[NRECENT];
int recentHead_ = 0, recentN_ = 0;

bool useSd_ = false;
bool enabled_ = true;    // changed at runtime with 'csv'
uint32_t startMs_ = 0;
uint32_t lastFlush_ = 0;
uint32_t totalLines_ = 0;
bool dirty_ = false;

const char *SD_DIR = "/metrics";
const char *SD_FILE = "/metrics/events.csv";
const char *LFS_FILE = "/metrics.csv";

int typeIndex(const char *t) {
  for (int i = 0; i < NTYPES; i++)
    if (!strcmp(t, TYPE_NAMES[i])) return i;
  return NTYPES - 1;  // other
}

File openLog(bool append) {
  if (useSd_) {
    if (append && !SD_MMC.exists(SD_DIR)) SD_MMC.mkdir(SD_DIR);
    return SD_MMC.open(SD_FILE, append ? FILE_APPEND : FILE_WRITE);
  }
  return LittleFS.open(LFS_FILE, append ? FILE_APPEND : FILE_WRITE);
}

File openLogRead() {
  if (useSd_) return SD_MMC.open(SD_FILE, FILE_READ);
  return LittleFS.open(LFS_FILE, FILE_READ);
}

void topFace(const char *name) {
  for (int i = 0; i < topN_; i++) {
    if (!strcmp(topName_[i], name)) {
      topCount_[i]++;
      return;
    }
  }
  if (topN_ < TOPN) {
    strncpy(topName_[topN_], name, sizeof(topName_[0]) - 1);
    topName_[topN_][sizeof(topName_[0]) - 1] = 0;
    topCount_[topN_] = 1;
    topN_++;
  } else {
    // replace the smallest
    int min = 0;
    for (int i = 1; i < TOPN; i++)
      if (topCount_[i] < topCount_[min]) min = i;
    strncpy(topName_[min], name, sizeof(topName_[0]) - 1);
    topName_[min][sizeof(topName_[0]) - 1] = 0;
    topCount_[min] = 1;
  }
}

void record(const char *type, const char *detail, float val) {
  portENTER_CRITICAL(&mux_);
  int idx = typeIndex(type);
  if (counts_[idx] < 0xFFFFFFFFu) counts_[idx]++;
  if (!strcmp(type, "face")) topFace(detail);
  totalLines_++;

  // recent ring
  Ev &r = recent_[recentHead_];
  r.up = (uint32_t)(millis() / 1000);
  strncpy(r.type, type, sizeof(r.type) - 1);
  r.type[sizeof(r.type) - 1] = 0;
  strncpy(r.detail, detail, sizeof(r.detail) - 1);
  r.detail[sizeof(r.detail) - 1] = 0;
  r.val = val;
  recentHead_ = (recentHead_ + 1) % NRECENT;
  if (recentN_ < NRECENT) recentN_++;

  // The SD queue is optional, the critical section is not: returning from here
  // without portEXIT_CRITICAL() leaves the spinlock taken and interrupts off on
  // this core forever (the tick stops and the interrupt watchdog panics). With
  // the CSV off that happened on the first log() after boot.
  if (enabled_) {
    int next = (head_ + 1) & (MAXBUF - 1);
    if (next != tail_) {
      Ev &e = buf_[head_];
      e.up = r.up;
      strncpy(e.type, r.type, sizeof(e.type));
      strncpy(e.detail, r.detail, sizeof(e.detail));
      e.val = val;
      head_ = next;
      dirty_ = true;
    }
  }
  portEXIT_CRITICAL(&mux_);
}

void flush() {
  // Static (not stack) buffer: flush() runs from setup() on a small stack.
  static char lines[MAXBUF][LINE_LEN];
  static int lens[MAXBUF];
  int n = 0;
  portENTER_CRITICAL(&mux_);
  while (tail_ != head_ && n < MAXBUF) {
    Ev &e = buf_[tail_];
    lens[n] = snprintf(lines[n], LINE_LEN, "%lu,%lu,%s,%s,%.2f\n",
                       (unsigned long)time(nullptr), (unsigned long)e.up, e.type, e.detail, e.val);
    if (lens[n] > 0) n++;
    tail_ = (tail_ + 1) & (MAXBUF - 1);
  }
  portEXIT_CRITICAL(&mux_);
  if (n == 0) return;
  File f = openLog(true);
  if (f) {
    for (int i = 0; i < n; i++) f.write((const uint8_t *)lines[i], lens[i]);
    f.close();
  }
}

void rebuild() {
  File f = openLogRead();
  if (!f) return;
  char line[128];
  int guard = 0;
  while (f.available() && guard++ < 20000) {
    int n = f.readBytesUntil('\n', line, sizeof(line) - 1);
    if (n <= 0) break;
    line[n] = 0;
    // epoch,uptime,type,detail,value
    char *c1 = strchr(line, ',');
    if (!c1) continue;
    char *c2 = strchr(c1 + 1, ',');
    if (!c2) continue;
    char *c3 = strchr(c2 + 1, ',');
    if (!c3) continue;
    char *c4 = strchr(c3 + 1, ',');
    if (!c4) continue;
    *c2 = 0;
    *c3 = 0;
    *c4 = 0;
    const char *type = c2 + 1;
    const char *detail = c3 + 1;
    int idx = typeIndex(type);
    if (counts_[idx] < 0xFFFFFFFFu) counts_[idx]++;
    if (!strcmp(type, "face")) topFace(detail);
    totalLines_++;
  }
  f.close();
}

}  // namespace

namespace Metrics {

bool onSd() { return useSd_; }

void begin() {
  portMUX_INITIALIZE(&mux_);
  startMs_ = millis();
  useSd_ = SD_MMC.cardSize() > 0;
  if (useSd_ && !SD_MMC.exists(SD_DIR)) SD_MMC.mkdir(SD_DIR);
  rebuild();
  log("boot", "start", 0);
  flush();
  Serial.printf("metrics: %s (%s), %lu events loaded\n", useSd_ ? SD_FILE : LFS_FILE,
                useSd_ ? "SD" : "LFS", (unsigned long)totalLines_);
}

void loop(uint32_t nowMs) {
  if (!enabled_) return;  // nothing to flush: the CSV is off
  int used = (head_ - tail_) & (MAXBUF - 1);
  if (used == 0) return;
  // Flush every 5 s, or sooner when the buffer is nearly full.
  if (used < MAXBUF - 4 && (nowMs - lastFlush_) < 5000) return;
  lastFlush_ = nowMs;
  flush();
  dirty_ = false;
}

void setEnabled(bool on) { enabled_ = on; }
bool enabled() { return enabled_; }

void log(const char *type, const char *detail, float value) { record(type, detail, value); }

String statsJson() {
  JsonDocument doc;
  doc["uptime"] = (uint32_t)((millis() - startMs_) / 1000);
  doc["heap"] = ESP.getFreeHeap();
  doc["rssi"] = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
  doc["ip"] = WiFi.localIP().toString();
  doc["sd"] = useSd_;
  doc["lines"] = totalLines_;
  JsonArray types = doc["types"].to<JsonArray>();
  for (int i = 0; i < NTYPES; i++) {
    JsonObject o = types.add<JsonObject>();
    o["type"] = TYPE_NAMES[i];
    o["count"] = counts_[i];
  }
  JsonArray top = doc["top"].to<JsonArray>();
  // selection sort a copy (small)
  int order[TOPN];
  for (int i = 0; i < topN_; i++) order[i] = i;
  for (int i = 0; i < topN_; i++)
    for (int j = i + 1; j < topN_; j++)
      if (topCount_[order[j]] > topCount_[order[i]]) {
        int t = order[i];
        order[i] = order[j];
        order[j] = t;
      }
  for (int i = 0; i < topN_ && i < 12; i++) {
    JsonObject o = top.add<JsonObject>();
    o["name"] = topName_[order[i]];
    o["count"] = topCount_[order[i]];
  }
  JsonArray recent = doc["recent"].to<JsonArray>();
  for (int k = 0; k < recentN_; k++) {
    int i = (recentHead_ - 1 - k + NRECENT * 2) % NRECENT;
    JsonObject o = recent.add<JsonObject>();
    o["up"] = recent_[i].up;
    o["type"] = recent_[i].type;
    o["detail"] = recent_[i].detail;
    o["value"] = recent_[i].val;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

String historyCsv() {
  File f = openLogRead();
  if (!f) return "";
  String s;
  s.reserve(1024);
  uint8_t buf[512];
  while (f.available() && s.length() < 300000) {
    size_t n = f.read(buf, sizeof(buf));
    if (!n) break;
    for (size_t i = 0; i < n; i++) s += (char)buf[i];
  }
  f.close();
  return s;
}

}  // namespace Metrics