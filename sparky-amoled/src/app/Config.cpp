#include "Config.h"

#include <LittleFS.h>
#include <Preferences.h>
#include <SD_MMC.h>
#include <esp_heap_caps.h>
#include <stdlib.h>

namespace Config {
namespace {

// One writer at a time: the pages, the web handlers and the boot all write one group or
// another, and the Arduino file API is not re-entrant. The lock is taken per file, so a
// save of /streams.json does not wait for a save of /wifi.json.
SemaphoreHandle_t gSaveMutex = nullptr;

bool lockSave() {
  if (!gSaveMutex) gSaveMutex = xSemaphoreCreateMutex();
  if (!gSaveMutex) return false;
  return xSemaphoreTake(gSaveMutex, pdMS_TO_TICKS(3000)) == pdTRUE;
}

void unlockSave() {
  if (gSaveMutex) xSemaphoreGive(gSaveMutex);
}

// The scalars, in the same order as the JSON keys. They are the only group that is always
// in RAM, because the loop, the face and the audio read them on every frame.
struct Key {
  const char *name;
  uint8_t Settings::*u8;
  bool Settings::*b;
};

const Key kNum[] = {
    {"volume", &Settings::volume, nullptr},
    {"brightness", &Settings::brightness, nullptr},
    {"voice", &Settings::voice, nullptr},
    {"talkEnd", &Settings::talkEnd, nullptr},
    {"pttMax", &Settings::pttMax, nullptr},
    {"mp3Volume", &Settings::mp3Volume, nullptr},
    {"idleDim", &Settings::idleDim, nullptr},
    {"idleOff", &Settings::idleOff, nullptr},
    {"wifiOff", &Settings::wifiOff, nullptr},
    {"battRate", &Settings::battRate, nullptr},
    {"lang", &Settings::lang, nullptr},
    {"webLang", &Settings::webLang, nullptr},
    {"notifyMask", &Settings::notifyMask, nullptr},
    {"proact", &Settings::proact, nullptr},
    {"persona", &Settings::persona, nullptr},
};
const int kNumCount = (int)(sizeof(kNum) / sizeof(kNum[0]));

const Key kBool[] = {
    {"wakeWord", nullptr, &Settings::wakeWord},
    {"sounds", nullptr, &Settings::sounds},
    {"autonomous", nullptr, &Settings::autonomous},
    {"imuEnabled", nullptr, &Settings::imuEnabled},
    {"audioEnabled", nullptr, &Settings::audioEnabled},
    {"csvLog", nullptr, &Settings::csvLog},
    {"bleEnabled", nullptr, &Settings::bleEnabled},
    {"statusBattery", nullptr, &Settings::statusBattery},
    {"statusNet", nullptr, &Settings::statusNet},
    {"statusActivity", nullptr, &Settings::statusActivity},
    {"statusPower", nullptr, &Settings::statusPower},
    {"micAlways", nullptr, &Settings::micAlways},
    {"eco", nullptr, &Settings::eco},
    {"wifiSleep", nullptr, &Settings::wifiSleep},
    {"notifySys", nullptr, &Settings::notifySys},
    {"notifyTts", nullptr, &Settings::notifyTts},
    {"proactTts", nullptr, &Settings::proactTts},
};
const int kBoolCount = (int)(sizeof(kBool) / sizeof(kBool[0]));

// 1 = read and parsed, 0 = no such file, -1 = a file that exists but cannot be parsed.
int readJson(const char *path, JsonDocument &doc) {
  if (!SD_MMC.exists(path)) return 0;
  File f = SD_MMC.open(path, "r");
  if (!f) {
    Serial.printf("config: cannot read %s\n", path);
    return -1;
  }
  String body = f.readString();
  f.close();
  if (!body.length()) {
    Serial.printf("config: %s is empty\n", path);
    return -1;
  }
  if (deserializeJson(doc, body)) {
    Serial.printf("config: %s is not valid JSON\n", path);
    return -1;
  }
  return 1;
}

// "<path>.tmp" + rename: a power loss between the write and the rename leaves the
// previous group in place. If the rename is not supported, the temporary is copied over.
bool writeJson(const char *path, JsonDocument &doc) {
  String body;
  serializeJson(doc, body);
  if (!body.length()) {
    Serial.printf("config: cannot serialize %s\n", path);
    return false;
  }
  if (!lockSave()) {
    Serial.println("config: save busy (another group is being written)");
    return false;
  }
  String tmp = String(path) + ".tmp";
  bool ok = false;
  File f = SD_MMC.open(tmp, "w");
  if (!f) {
    Serial.printf("config: cannot write %s\n", tmp.c_str());
  } else {
    size_t n = f.print(body);
    f.close();
    if (n != body.length()) {
      Serial.printf("config: short write on %s\n", tmp.c_str());
      SD_MMC.remove(tmp);
    } else if (SD_MMC.rename(tmp, path)) {
      ok = true;
    } else {
      File in = SD_MMC.open(tmp, "r");
      File out = SD_MMC.open(path, "w");
      if (in && out) {
        uint8_t chunk[128];
        size_t moved = 0;
        bool copy = true;
        size_t r;
        while ((r = in.read(chunk, sizeof(chunk))) > 0) {
          if (out.write(chunk, r) != r) {
            copy = false;
            break;
          }
          moved += r;
        }
        if (copy && moved == body.length()) ok = true;
      }
      if (in) in.close();
      if (out) out.close();
      SD_MMC.remove(tmp);
      if (!ok) Serial.printf("config: cannot replace %s\n", path);
    }
    if (ok) Serial.printf("config: saved %s (%u bytes)\n", path, (unsigned)body.length());
  }
  unlockSave();
  return ok;
}

void clampSettings(Settings &s) {
  s.volume = (uint8_t)constrain((int)s.volume, 0, 100);
  s.brightness = (uint8_t)constrain((int)s.brightness, 20, 100);
  s.mp3Volume = (uint8_t)constrain((int)s.mp3Volume, 0, 100);
  s.voice = (uint8_t)(s.voice % Settings::VOICE_COUNT);
  s.talkEnd = (uint8_t)(s.talkEnd % Settings::TALK_END_COUNT);
  s.pttMax = (uint8_t)(s.pttMax % Settings::PTT_MAX_COUNT);
  s.idleDim = (uint8_t)(s.idleDim % Settings::IDLE_DIM_COUNT);
  s.idleOff = (uint8_t)(s.idleOff % Settings::IDLE_OFF_COUNT);
  s.wifiOff = (uint8_t)(s.wifiOff % Settings::WIFI_OFF_COUNT);
  s.lang = (uint8_t)(s.lang % 2);     // Lang::COUNT: Italiano / English
  s.webLang = (uint8_t)(s.webLang % 2);
  s.notifyMask = (uint8_t)(s.notifyMask & 0x0F);
}

// ---- the four groups ------------------------------------------------------------------
bool applySystem(JsonObject in, Settings &s) {
  if (!in) return false;
  for (int i = 0; i < kNumCount; i++) {
    if (!in[kNum[i].name].is<int>()) continue;
    (s.*(kNum[i].u8)) = (uint8_t)in[kNum[i].name].as<int>();
  }
  for (int i = 0; i < kBoolCount; i++)
    if (in[kBool[i].name].is<bool>()) (s.*(kBool[i].b)) = in[kBool[i].name].as<bool>();
  clampSettings(s);
  return true;
}

void applyWifi(JsonObject in, NetworkStore &n) {
  if (!in || !in["networks"].is<JsonArray>()) return;
  n.networkCount = 0;
  for (JsonObject e : in["networks"].as<JsonArray>()) {
    if (n.networkCount >= NET_MAX) break;
    const char *ssid = e["ssid"] | "";
    if (!ssid[0]) continue;
    SavedNet &x = n.networks[n.networkCount++];
    snprintf(x.ssid, sizeof(x.ssid), "%.32s", ssid);
    snprintf(x.pass, sizeof(x.pass), "%.64s", (const char *)(e["pass"] | ""));
  }
  if (in["wifiLast"].is<const char *>())
    snprintf(n.wifiLast, sizeof(n.wifiLast), "%.32s", in["wifiLast"].as<const char *>());
  else
    n.wifiLast[0] = 0;
}

void applyFeeds(JsonObject in, FeedStore &f) {
  if (!in || !in["feeds"].is<JsonArray>()) return;
  f.feedCount = 0;
  for (JsonObject e : in["feeds"].as<JsonArray>()) {
    if (f.feedCount >= FEED_MAX) break;
    const char *url = e["url"] | "";
    if (!url[0]) continue;
    FeedSrc &x = f.feeds[f.feedCount++];
    snprintf(x.name, sizeof(x.name), "%.19s", (const char *)(e["name"] | "news"));
    snprintf(x.url, sizeof(x.url), "%.99s", url);
  }
}

void applyStreams(JsonObject in, StreamStore &st) {
  if (!in || !in["streams"].is<JsonArray>()) return;
  st.streamCount = 0;
  for (JsonObject e : in["streams"].as<JsonArray>()) {
    if (st.streamCount >= STREAM_MAX) break;
    const char *url = e["url"] | "";
    if (!url[0]) continue;
    StreamSrc &x = st.streams[st.streamCount++];
    snprintf(x.name, sizeof(x.name), "%.19s", (const char *)(e["name"] | "camera"));
    snprintf(x.url, sizeof(x.url), "%.109s", url);
    snprintf(x.user, sizeof(x.user), "%.23s", (const char *)(e["user"] | ""));
    snprintf(x.pass, sizeof(x.pass), "%.31s", (const char *)(e["pass"] | ""));
  }
}

void defaultFeed(FeedStore &f) {
  if (f.feedCount == 0) {
    snprintf(f.feeds[0].name, sizeof(f.feeds[0].name), "%s", Settings::DEFAULT_FEED_NAME);
    snprintf(f.feeds[0].url, sizeof(f.feeds[0].url), "%s", Settings::DEFAULT_FEED_URL);
    f.feedCount = 1;
  }
}

// ---- one-time migration from the previous layouts -------------------------------------
// The single binary /config.bin of the previous firmware: "VCFG" | version u16 | reserved
// u16 | payload length u32 | payload CRC32 [| revision u32] | payload. It is read once and
// then split into the four JSON files; the original file is renamed, not deleted.
constexpr char kMagic[4] = {'V', 'C', 'F', 'G'};
constexpr size_t kHeaderV1 = 16;
constexpr size_t kHeaderV2 = 20;

// The payload layout of that firmware (the scalars in the order below, then the switches,
// the three counts, wifiLast, the networks, the feeds, the streams).
struct LegacyConfig {
  uint8_t volume, brightness, voice, talkEnd, pttMax, mp3Volume, idleDim, idleOff;
  bool wakeWord, sounds, autonomous, imuEnabled, audioEnabled, csvLog, bleEnabled;
  bool statusBattery, statusNet, statusActivity, statusPower, micAlways, eco, wifiSleep;
  uint8_t networkCount = 0, feedCount = 0, streamCount = 0;
  char wifiLast[33] = {0};
  SavedNet networks[NET_MAX];
  FeedSrc feeds[FEED_MAX];
  StreamSrc streams[STREAM_MAX];
};

uint32_t crc32(const uint8_t *data, size_t length) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < length; i++) {
    crc ^= data[i];
    for (uint8_t bit = 0; bit < 8; bit++)
      crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)(-(int32_t)(crc & 1)));
  }
  return ~crc;
}

bool decodeLegacy(const uint8_t *p, size_t length, LegacyConfig &c) {
  if (length < 1024) return false;
  size_t pos = 0;
  auto u8 = [&](uint8_t *v) {
    if (pos >= length) return false;
    *v = p[pos++];
    return true;
  };
  auto bytes = [&](void *dst, size_t n) {
    if (pos + n > length) return false;
    memcpy(dst, p + pos, n);
    pos += n;
    return true;
  };
  if (!u8(&c.volume) || !u8(&c.brightness) || !u8(&c.voice) || !u8(&c.talkEnd) || !u8(&c.pttMax) ||
      !u8(&c.mp3Volume) || !u8(&c.idleDim) || !u8(&c.idleOff))
    return false;
  uint8_t b;
  if (!u8(&b)) return false;
  c.wakeWord = b;
  if (!u8(&b)) return false;
  c.sounds = b;
  if (!u8(&b)) return false;
  c.autonomous = b;
  if (!u8(&b)) return false;
  c.imuEnabled = b;
  if (!u8(&b)) return false;
  c.audioEnabled = b;
  if (!u8(&b)) return false;
  c.csvLog = b;
  if (!u8(&b)) return false;
  c.bleEnabled = b;
  if (!u8(&b)) return false;
  c.statusBattery = b;
  if (!u8(&b)) return false;
  c.statusNet = b;
  if (!u8(&b)) return false;
  c.statusActivity = b;
  if (!u8(&b)) return false;
  c.statusPower = b;
  if (!u8(&b)) return false;
  c.micAlways = b;
  if (!u8(&b)) return false;
  c.eco = b;
  if (!u8(&b)) return false;
  c.wifiSleep = b;
  if (!u8(&c.networkCount) || !u8(&c.feedCount) || !u8(&c.streamCount)) return false;
  if (!bytes(c.wifiLast, sizeof(c.wifiLast))) return false;
  for (int i = 0; i < NET_MAX; i++)
    if (!bytes(c.networks[i].ssid, sizeof(c.networks[i].ssid)) ||
        !bytes(c.networks[i].pass, sizeof(c.networks[i].pass)))
      return false;
  for (int i = 0; i < FEED_MAX; i++)
    if (!bytes(c.feeds[i].name, sizeof(c.feeds[i].name)) || !bytes(c.feeds[i].url, sizeof(c.feeds[i].url)))
      return false;
  for (int i = 0; i < STREAM_MAX; i++)
    if (!bytes(c.streams[i].name, sizeof(c.streams[i].name)) ||
        !bytes(c.streams[i].url, sizeof(c.streams[i].url)) || !bytes(c.streams[i].user, sizeof(c.streams[i].user)) ||
        !bytes(c.streams[i].pass, sizeof(c.streams[i].pass)))
      return false;
  return true;
}

bool readLegacyBlob(fs::FS &fs, const char *path, LegacyConfig &c, uint32_t *revision) {
  File f = fs.open(path, "r");
  if (!f) return false;
  uint8_t h[20];
  size_t got = f.read(h, kHeaderV1);
  bool ok = got == kHeaderV1 && memcmp(h, kMagic, 4) == 0;
  uint16_t version = 0;
  if (ok) {
    memcpy(&version, h + 4, 2);
    ok = version == 1 || version == 2;
  }
  if (ok && version == 2) ok = f.read(h + kHeaderV1, kHeaderV2 - kHeaderV1) == kHeaderV2 - kHeaderV1;
  uint32_t length = 0, crc = 0, rev = 0;
  if (ok) {
    memcpy(&length, h + 8, 4);
    memcpy(&crc, h + 12, 4);
    if (version == 2) memcpy(&rev, h + 16, 4);
  }
  uint8_t *payload = nullptr;
  if (ok && length > 0 && length <= 8192) payload = (uint8_t *)heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  size_t n = 0;
  if (payload) n = f.read(payload, length);
  f.close();
  if (!payload) return false;
  ok = n == length && crc32(payload, length) == crc && decodeLegacy(payload, length, c);
  free(payload);
  if (ok && revision) *revision = rev;
  return ok;
}

bool loadLegacyBinary(LegacyConfig &c, uint32_t *revision) {
  // The internal flash was the canonical copy of that firmware, then the SD card, then the
  // NVS blob (the one that could not be rewritten reliably).
  if (readLegacyBlob(LittleFS, "/config.bin", c, revision)) return true;
  if (readLegacyBlob(SD_MMC, "/config.bin", c, revision)) return true;
  Preferences p;
  if (!p.begin("cfg", true)) return false;
  size_t length = p.getBytesLength("bin");
  if (!length || length > 8192) {
    p.end();
    return false;
  }
  uint8_t *payload = (uint8_t *)heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!payload) {
    p.end();
    return false;
  }
  size_t n = p.getBytes("bin", payload, length);
  p.end();
  bool ok = n == length && decodeLegacy(payload, length, c);
  free(payload);
  if (ok && revision) *revision = 0;
  return ok;
}

// The old single /config.json, or the NVS "json" key of the oldest firmware: both hold the
// scalars plus the three lists.
bool loadLegacyJson(Settings &s, NetworkStore &w, FeedStore &f, StreamStore &st) {
  bool found = false;
  JsonDocument doc;
  int r = readJson("/config.json", doc);
  if (r == 1) {
    applySystem(doc.as<JsonObject>(), s);
    applyWifi(doc.as<JsonObject>(), w);
    applyFeeds(doc.as<JsonObject>(), f);
    applyStreams(doc.as<JsonObject>(), st);
    found = true;
  }
  Preferences p;
  if (p.begin("cfg", true)) {
    String blob = p.getString("json", "");
    p.end();
    if (blob.length()) {
      JsonDocument d;
      if (!deserializeJson(d, blob) && d.is<JsonObject>()) {
        applySystem(d.as<JsonObject>(), s);
        applyWifi(d.as<JsonObject>(), w);
        applyFeeds(d.as<JsonObject>(), f);
        applyStreams(d.as<JsonObject>(), st);
        found = true;
      }
    }
  }
  return found;
}

void renameOld(const char *path) {
  if (!SD_MMC.exists(path)) return;
  String dst = String(path) + ".old";
  if (SD_MMC.exists(dst)) SD_MMC.remove(dst);
  SD_MMC.rename(path, dst);
}

}  // namespace

const char *systemPath() { return "/system.json"; }
const char *wifiPath() { return "/wifi.json"; }
const char *feedPath() { return "/feeds.json"; }
const char *streamPath() { return "/streams.json"; }

void *allocStore(size_t bytes) {
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(bytes);
  return p;
}

// Applies the scalar keys of a JSON object (the web settings form, which posts a partial
// document: the lists have their own endpoints). Returns false when the document has no
// known scalar key at all, so a wrong file is refused before anything is written.
bool applySystemJson(JsonObject in, Settings &s) {
  if (!in) return false;
  bool any = false;
  for (int i = 0; i < kNumCount; i++)
    if (in[kNum[i].name].is<int>()) {
      (s.*(kNum[i].u8)) = (uint8_t)in[kNum[i].name].as<int>();
      any = true;
    }
  for (int i = 0; i < kBoolCount; i++)
    if (in[kBool[i].name].is<bool>()) {
      (s.*(kBool[i].b)) = in[kBool[i].name].as<bool>();
      any = true;
    }
  if (any) clampSettings(s);
  return any;
}

bool loadSystem(Settings &s) {
  JsonDocument doc;
  int r = readJson(systemPath(), doc);
  if (r < 0) return false;
  if (r == 0) return true;  // a fresh card: the defaults stay
  return applySystem(doc.as<JsonObject>(), s);
}

bool saveSystem(const Settings &s) {
  JsonDocument doc;
  JsonObject out = doc.to<JsonObject>();
  for (int i = 0; i < kNumCount; i++) out[kNum[i].name] = (s.*(kNum[i].u8));
  for (int i = 0; i < kBoolCount; i++) out[kBool[i].name] = (s.*(kBool[i].b));
  return writeJson(systemPath(), doc);
}

bool loadWifi(NetworkStore &n) {
  JsonDocument doc;
  int r = readJson(wifiPath(), doc);
  if (r < 0) return false;
  if (r == 0) return true;
  applyWifi(doc.as<JsonObject>(), n);
  return true;
}

bool saveWifi(const NetworkStore &n) {
  JsonDocument doc;
  JsonObject out = doc.to<JsonObject>();
  out["wifiLast"] = n.wifiLast;
  JsonArray arr = out["networks"].to<JsonArray>();
  int c = n.networkCount > NET_MAX ? NET_MAX : n.networkCount;
  for (int i = 0; i < c; i++) {
    JsonObject e = arr.add<JsonObject>();
    e["ssid"] = n.networks[i].ssid;
    e["pass"] = n.networks[i].pass;
  }
  return writeJson(wifiPath(), doc);
}

bool loadFeeds(FeedStore &f) {
  JsonDocument doc;
  int r = readJson(feedPath(), doc);
  if (r < 0) return false;
  if (r == 0) {  // a fresh card: at least one source, the default one
    defaultFeed(f);
    return true;
  }
  applyFeeds(doc.as<JsonObject>(), f);
  defaultFeed(f);
  return true;
}

bool saveFeeds(const FeedStore &f) {
  JsonDocument doc;
  JsonObject out = doc.to<JsonObject>();
  JsonArray arr = out["feeds"].to<JsonArray>();
  int c = f.feedCount > FEED_MAX ? FEED_MAX : f.feedCount;
  for (int i = 0; i < c; i++) {
    JsonObject e = arr.add<JsonObject>();
    e["name"] = f.feeds[i].name;
    e["url"] = f.feeds[i].url;
  }
  return writeJson(feedPath(), doc);
}

bool loadStreams(StreamStore &st) {
  JsonDocument doc;
  int r = readJson(streamPath(), doc);
  if (r < 0) return false;
  if (r == 0) return true;
  applyStreams(doc.as<JsonObject>(), st);
  return true;
}

bool saveStreams(const StreamStore &st) {
  JsonDocument doc;
  JsonObject out = doc.to<JsonObject>();
  JsonArray arr = out["streams"].to<JsonArray>();
  int c = st.streamCount > STREAM_MAX ? STREAM_MAX : st.streamCount;
  for (int i = 0; i < c; i++) {
    JsonObject e = arr.add<JsonObject>();
    e["name"] = st.streams[i].name;
    e["url"] = st.streams[i].url;
    e["user"] = st.streams[i].user;
    e["pass"] = st.streams[i].pass;
  }
  return writeJson(streamPath(), doc);
}

bool migrateLegacy() {
  static bool done = false;
  if (done) return false;
  done = true;
  if (SD_MMC.exists(systemPath())) return false;  // the four files are already in place

  Settings s;
  NetworkStore wifi;
  FeedStore feeds;
  StreamStore streams;
  LegacyConfig lc;
  uint32_t revision = 0;
  bool found = false;

  if (loadLegacyBinary(lc, &revision)) {
    s.volume = lc.volume;
    s.brightness = lc.brightness;
    s.voice = lc.voice;
    s.talkEnd = lc.talkEnd;
    s.pttMax = lc.pttMax;
    s.mp3Volume = lc.mp3Volume;
    s.idleDim = lc.idleDim;
    s.idleOff = lc.idleOff;
    s.wakeWord = lc.wakeWord;
    s.sounds = lc.sounds;
    s.autonomous = lc.autonomous;
    s.imuEnabled = lc.imuEnabled;
    s.audioEnabled = lc.audioEnabled;
    s.csvLog = lc.csvLog;
    s.bleEnabled = lc.bleEnabled;
    s.statusBattery = lc.statusBattery;
    s.statusNet = lc.statusNet;
    s.statusActivity = lc.statusActivity;
    s.statusPower = lc.statusPower;
    s.micAlways = lc.micAlways;
    s.eco = lc.eco;
    s.wifiSleep = lc.wifiSleep;
    clampSettings(s);
    wifi.networkCount = lc.networkCount > NET_MAX ? NET_MAX : lc.networkCount;
    for (int i = 0; i < wifi.networkCount; i++) wifi.networks[i] = lc.networks[i];
    snprintf(wifi.wifiLast, sizeof(wifi.wifiLast), "%.32s", lc.wifiLast);
    feeds.feedCount = lc.feedCount > FEED_MAX ? FEED_MAX : lc.feedCount;
    for (int i = 0; i < feeds.feedCount; i++) feeds.feeds[i] = lc.feeds[i];
    streams.streamCount = lc.streamCount > STREAM_MAX ? STREAM_MAX : lc.streamCount;
    for (int i = 0; i < streams.streamCount; i++) streams.streams[i] = lc.streams[i];
    found = true;
    Serial.printf("config: migrated from the binary /config.bin (rev %u)\n", (unsigned)revision);
  } else if (loadLegacyJson(s, wifi, feeds, streams)) {
    found = true;
    Serial.println("config: migrated from the old /config.json");
  }

  if (!found) {
    Serial.println("config: defaults (no saved configuration)");
    return false;
  }

  defaultFeed(feeds);
  saveSystem(s);
  saveWifi(wifi);
  saveFeeds(feeds);
  saveStreams(streams);
  renameOld("/config.bin");
  renameOld("/config.json");
  Serial.println("config: four JSON files written (system, wifi, feeds, streams)");
  return true;
}

void toJson(const Settings &s, const NetworkStore *wifi, const FeedStore *feeds,
            const StreamStore *streams, JsonObject out, bool includeSecrets) {
  for (int i = 0; i < kNumCount; i++) out[kNum[i].name] = (s.*(kNum[i].u8));
  for (int i = 0; i < kBoolCount; i++) out[kBool[i].name] = (s.*(kBool[i].b));

  if (wifi) {
    JsonArray nets = out["networks"].to<JsonArray>();
    int n = wifi->networkCount > NET_MAX ? NET_MAX : wifi->networkCount;
    for (int i = 0; i < n; i++) {
      JsonObject e = nets.add<JsonObject>();
      e["ssid"] = wifi->networks[i].ssid;
      if (includeSecrets)
        e["pass"] = wifi->networks[i].pass;
      else
        e["hasPassword"] = wifi->networks[i].pass[0] != 0;
    }
    out["wifiLast"] = wifi->wifiLast;
  }

  if (feeds) {
    JsonArray arr = out["feeds"].to<JsonArray>();
    int n = feeds->feedCount > FEED_MAX ? FEED_MAX : feeds->feedCount;
    for (int i = 0; i < n; i++) {
      JsonObject e = arr.add<JsonObject>();
      e["name"] = feeds->feeds[i].name;
      e["url"] = feeds->feeds[i].url;
    }
  }

  if (streams) {
    JsonArray arr = out["streams"].to<JsonArray>();
    int n = streams->streamCount > STREAM_MAX ? STREAM_MAX : streams->streamCount;
    for (int i = 0; i < n; i++) {
      JsonObject e = arr.add<JsonObject>();
      e["name"] = streams->streams[i].name;
      e["url"] = streams->streams[i].url;
      e["user"] = streams->streams[i].user;
      if (includeSecrets)
        e["pass"] = streams->streams[i].pass;
      else
        e["hasPassword"] = streams->streams[i].pass[0] != 0;
    }
  }
}

}  // namespace Config