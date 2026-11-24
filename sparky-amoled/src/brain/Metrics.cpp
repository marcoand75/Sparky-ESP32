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
// One entry per tag actually passed to Metrics::log(). Anything unknown folds into
// "other", which is why a missing entry is invisible: keep this table in sync with
// the call sites (grep 'Metrics::log("').
const int NTYPES = 16;
const char *TYPE_NAMES[NTYPES] = {"face",  "act",    "touch", "imu",  "audio", "wifi",  "info",
                                  "button", "play", "boot",  "error", "power", "motion", "gallery",
                                  "assistant", "other"};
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

// Power history: 120 samples at 10 s = 20 minutes, enough for a session chart.
// 8 bytes each, 1 KB: nothing.
struct Pwr {
  uint32_t up;
  int16_t ma;
  uint8_t pct;
  uint8_t flags;  // bit0 usb, bit1 charging, bit2 battery valid
};
constexpr int NPWR = 120;
Pwr pwr_[NPWR];
int pwrHead_ = 0, pwrN_ = 0;

// The persistent power series: 12 bytes per sample, appended to one file.
//   up u32 | mA i16 | mV u16 | pct u8 | flags u8 | seq u16
// At 10 s a sample that is 4 MB a year and the dashboard reads only the tail
// (120 records = 1.4 KB), so a 20 MB SD card holds years of history.
const char *PWR_FILE = "/metrics/power.bin";
constexpr int PWR_REC = 12;
uint16_t pwrSeq_ = 0;

void pwrPut16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xff);
  p[1] = (uint8_t)(v >> 8);
}

void pwrPut32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xff);
  p[1] = (uint8_t)((v >> 8) & 0xff);
  p[2] = (uint8_t)((v >> 16) & 0xff);
  p[3] = (uint8_t)((v >> 24) & 0xff);
}

void pwrAppend(const Pwr &p, int millivolts) {
  if (!useSd_) return;
  File f = SD_MMC.open(PWR_FILE, FILE_APPEND);
  if (!f) return;
  uint8_t b[PWR_REC];
  pwrPut32(b, p.up);
  pwrPut16(b + 4, (uint16_t)p.ma);
  pwrPut16(b + 6, (uint16_t)millivolts);
  b[8] = p.pct;
  b[9] = p.flags;
  pwrPut16(b + 10, pwrSeq_);
  f.write(b, PWR_REC);
  f.close();
  pwrSeq_++;
}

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
  // In PSRAM: 6 KB of internal RAM are worth more than a fast snprintf.
  static char *lines = nullptr;
  static int *lens = nullptr;
  if (!lines) lines = (char *)ps_malloc((size_t)MAXBUF * LINE_LEN);
  if (!lens) lens = (int *)ps_malloc((size_t)MAXBUF * sizeof(int));
  if (!lines || !lens) return;
  int n = 0;
  portENTER_CRITICAL(&mux_);
  while (tail_ != head_ && n < MAXBUF) {
    Ev &e = buf_[tail_];
    lens[n] = snprintf(lines + (size_t)n * LINE_LEN, LINE_LEN, "%lu,%lu,%s,%s,%.2f\n",
                       (unsigned long)time(nullptr), (unsigned long)e.up, e.type, e.detail, e.val);
    if (lens[n] > 0) n++;
    tail_ = (tail_ + 1) & (MAXBUF - 1);
  }
  portEXIT_CRITICAL(&mux_);
  if (n == 0) return;
  File f = openLog(true);
  if (f) {
    for (int i = 0; i < n; i++) f.write((const uint8_t *)(lines + (size_t)i * LINE_LEN), lens[i]);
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

void logPower(uint32_t up, int percent, int milliamps, bool usb, bool charging, int millivolts) {
  Pwr &p = pwr_[pwrHead_];
  p.up = up;
  p.ma = (int16_t)milliamps;
  p.pct = (uint8_t)constrain(percent, 0, 100);
  p.flags = (uint8_t)((usb ? 1 : 0) | (charging ? 2 : 0) | (percent > 0 ? 4 : 0));
  pwrHead_ = (pwrHead_ + 1) % NPWR;
  if (pwrN_ < NPWR) pwrN_++;

  char detail[40];
  snprintf(detail, sizeof(detail), "%.2fV %+dmA %s%s", millivolts / 1000.0f, milliamps, usb ? "usb " : "batt ",
           charging ? "chg" : "-");
  record("power", detail, (float)percent);
  pwrAppend(p, millivolts);
}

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
  // Copy the ring under the lock: record() runs from other tasks (the audio, the
  // web) and the JSON build must never see a half-written entry.
  Ev recentCopy[NRECENT];
  int rn = 0, rh = 0;
  portENTER_CRITICAL(&mux_);
  rn = recentN_;
  rh = recentHead_;
  if (rn > 0) memcpy(recentCopy, recent_, sizeof(Ev) * (size_t)rn);
portEXIT_CRITICAL(&mux_);
  JsonArray recent = doc["recent"].to<JsonArray>();
  for (int k = 0; k < rn; k++) {
    int i = (rh - 1 - k + NRECENT * 2) % NRECENT;
    JsonObject o = recent.add<JsonObject>();
    o["up"] = recentCopy[i].up;
    o["type"] = recentCopy[i].type;
    o["detail"] = recentCopy[i].detail;
    o["value"] = recentCopy[i].val;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

// ---- the statistics of a range -------------------------------------------------------
// The events go to a CSV with an epoch per line, so "last N hours" is a filter on that
// column. The page asks for one window at a time (24 h by default): no history is kept in
// RAM, and the cost is one linear read of the file, done only when the tab asks.
String statsRangeJson(uint32_t hours) {
  if (hours == 0) hours = 24;
  if (hours > 24 * 30) hours = 24 * 30;
  const uint32_t nowS = (uint32_t)time(nullptr);
  const bool clockOk = nowS > 1700000000UL;  // before SNTP the epoch is 1970
  const uint32_t fromS = clockOk ? nowS - hours * 3600UL : 0;

  const int NB = 24;
  uint32_t bucket[NB] = {0};
  uint32_t byType[NTYPES] = {0};
  uint32_t total = 0, firstS = 0, lastS = 0;
  const int TOPT = 10;
  char topN[TOPT][24];
  uint32_t topC[TOPT] = {0};
  int topUsed = 0;

  // ---- where the window starts in the file ----------------------------------------
  // Reading seven days of CSV to answer "last 24 hours" froze the loop for 7 s. The first
  // and last epochs tell how much history the file holds, so the read can start at the
  // approximate offset of the window (a small safety margin covers the line length).
  File probe = openLogRead();
  uint32_t fileSize = 0, firstEp = 0, lastEp = 0;
  if (probe) {
    fileSize = probe.size();
    char l1[128];
    int n = probe.readBytesUntil('\n', l1, sizeof(l1) - 1);
    if (n > 0) { l1[n] = 0; firstEp = (uint32_t)strtoul(l1, nullptr, 10); }
    uint32_t back = fileSize < 1024 ? fileSize : 1024;
    probe.seek(fileSize - back);
    char l2[128];
    int last = -1;
    // scan the tail for the last complete line
    String tail;  // small: at most 1 KB, and only here
    while (probe.available()) {
      int k = probe.readBytesUntil('\n', l2, sizeof(l2) - 1);
      if (k <= 0) break;
      l2[k] = 0;
      last = (int)strtoul(l2, nullptr, 10);
    }
    if (last > 0) lastEp = (uint32_t)last;
    probe.close();
  }
  uint32_t startOff = 0;
  if (clockOk && firstEp && lastEp > firstEp && (hours * 3600UL) < (lastEp - firstEp)) {
    double frac = (double)(hours * 3600UL) / (double)(lastEp - firstEp);
    startOff = (uint32_t)((double)fileSize * (1.0 - frac) * 0.96);
  }

  File f = openLogRead();
  if (f) {
    if (startOff) {
      f.seek(startOff);
      // drop the partial line at the seek point
      while (f.available()) {
        int c = f.read();
        if (c < 0) break;
        if (c == '\n') break;
      }
    }
    // One call per line (readBytesUntil) over 20k lines is 20k syscalls and the web server
    // timed out while the loop sat in the SD. Chunks of 512 bytes, parsed in RAM.
    uint8_t chunk[512];
    char line[128];
    int ln = 0;
    long guardLines = 0;
    auto agg = [&](char *ln2) {
      // epoch,uptime,type,detail,value
      char *c1 = strchr(ln2, ',');
      if (!c1) return;
      char *c2 = strchr(c1 + 1, ',');
      if (!c2) return;
      char *c3 = strchr(c2 + 1, ',');
      if (!c3) return;
      char *c4 = strchr(c3 + 1, ',');
      if (!c4) return;
      *c2 = 0; *c3 = 0; *c4 = 0;
      uint32_t ep = (uint32_t)strtoul(ln2, nullptr, 10);
      if (clockOk && ep && ep < fromS) return;
      const char *type = c2 + 1;
      const char *detail = c3 + 1;
      int idx = typeIndex(type);
      if (idx < 0 || idx >= NTYPES) idx = NTYPES - 1;
      byType[idx]++;
      total++;
      if (ep && (!firstS || ep < firstS)) firstS = ep;
      if (ep > lastS) lastS = ep;
      if (clockOk && ep) {
        uint32_t span = hours * 3600UL;
        uint32_t b = (ep - fromS) / (span / (uint32_t)NB);
        if (b >= (uint32_t)NB) b = NB - 1;
        bucket[b]++;
      } else {
        bucket[NB - 1]++;
      }
      int slot = -1;
      for (int k = 0; k < topUsed; k++)
        if (!strcmp(topN[k], detail)) { slot = k; break; }
      if (slot < 0 && topUsed < TOPT) {
        slot = topUsed++;
        snprintf(topN[slot], sizeof(topN[slot]), "%.23s", detail);
        topC[slot] = 0;
      }
      if (slot >= 0) topC[slot]++;
    };
    while (f.available() && guardLines < 60000) {
      int n = f.read(chunk, sizeof(chunk));
      if (n <= 0) break;
      for (int i = 0; i < n; i++) {
        char ch = (char)chunk[i];
        if (ch == '\n') {
          if (ln) { line[ln] = 0; agg(line); ln = 0; guardLines++; }
        } else if (ln < (int)sizeof(line) - 1) {
          line[ln++] = ch;
        }
      }
    }
    if (ln) { line[ln] = 0; agg(line); }
    f.close();
  }

  JsonDocument doc;
  doc["hours"] = hours;
  doc["clock"] = clockOk;
  doc["total"] = total;
  doc["first"] = firstS;
  doc["last"] = lastS;
  doc["perHour"] = hours ? (total / hours) : 0;
  uint32_t busiest = 0;
  int busiestI = 0;
  for (int i = 0; i < NB; i++)
    if (bucket[i] > busiest) {
      busiest = bucket[i];
      busiestI = i;
    }
  doc["busiest"] = busiest;
  doc["busiestIdx"] = busiestI;
  doc["bucketSec"] = (hours * 3600UL) / (uint32_t)NB;
  JsonArray bk = doc["buckets"].to<JsonArray>();
  for (int i = 0; i < NB; i++) bk.add(bucket[i]);
  JsonArray types = doc["types"].to<JsonArray>();
  for (int i = 0; i < NTYPES; i++) {
    if (!byType[i]) continue;
    JsonObject o = types.add<JsonObject>();
    o["type"] = TYPE_NAMES[i];
    o["count"] = byType[i];
  }
  JsonArray top = doc["top"].to<JsonArray>();
  for (int i = 0; i < topUsed; i++) {
    JsonObject o = top.add<JsonObject>();
    o["name"] = topN[i];
    o["count"] = topC[i];
  }
  String out;
  serializeJson(doc, out);
  return out;
}

String powerJson() {  JsonDocument doc;
  JsonArray a = doc["power"].to<JsonArray>();
  // The tail of the binary file: the history survives the reboots, and reading
  // 1.4 KB is instant (no parse of the CSV).
  bool fromFile = false;
  if (useSd_) {
    File f = SD_MMC.open(PWR_FILE, FILE_READ);
    if (f) {
      const uint32_t sz = f.size();
      const uint32_t total = sz / PWR_REC;
      uint32_t n = total < (uint32_t)NPWR ? total : (uint32_t)NPWR;
      if (n) {
        if (sz > n * PWR_REC) f.seek(sz - n * PWR_REC);
        uint8_t b[PWR_REC];
        for (uint32_t i = 0; i < n && f.read(b, PWR_REC) == PWR_REC; i++) {
          JsonObject o = a.add<JsonObject>();
          o["up"] = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
          o["ma"] = (int16_t)((uint16_t)b[4] | ((uint16_t)b[5] << 8));
          o["mv"] = (uint16_t)((uint16_t)b[6] | ((uint16_t)b[7] << 8));
          o["pct"] = b[8];
          o["usb"] = (b[9] & 1) != 0;
          o["chg"] = (b[9] & 2) != 0;
        }
        fromFile = n > 0;
      }
      f.close();
    }
  }
  if (fromFile) {
    String out;
    serializeJson(doc, out);
    return out;
  }
  // No SD (or no file yet): the live ring (a copy under the lock, like statsJson).
  Pwr pwrCopy[NPWR];
  int pn = 0, ph = 0;
  portENTER_CRITICAL(&mux_);
  pn = pwrN_;
  ph = pwrHead_;
  if (pn > 0) memcpy(pwrCopy, pwr_, sizeof(Pwr) * (size_t)pn);
  portEXIT_CRITICAL(&mux_);
  for (int k = 0; k < pn; k++) {
    int i = (ph - pn + k + NPWR * 2) % NPWR;
    JsonObject o = a.add<JsonObject>();
    o["up"] = pwrCopy[i].up;
    o["pct"] = pwrCopy[i].pct;
    o["ma"] = pwrCopy[i].ma;
    o["usb"] = (pwrCopy[i].flags & 1) != 0;
    o["chg"] = (pwrCopy[i].flags & 2) != 0;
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
