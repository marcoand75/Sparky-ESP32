#include "Config.h"

#include <SD_MMC.h>
#include <Preferences.h>

namespace Config {
namespace {

// One writer at a time: the glass, the web and the boot all call save(), and a save is
// three SD operations (write the temp file, close, rename).
//
// A MUTEX, not a critical section. With portENTER_CRITICAL the interrupts stayed off
// for the whole write (tens of ms on a slow card): the radio, the audio and the loop
// were frozen with it, and three volume clicks in a row (three saves) took the board
// down. A mutex only serialises the writers, and a slow card is slow for the caller,
// not for the system.
SemaphoreHandle_t gSdMutex = nullptr;

bool lockSd() {
  if (!gSdMutex) gSdMutex = xSemaphoreCreateMutex();
  if (!gSdMutex) return false;
  return xSemaphoreTake(gSdMutex, pdMS_TO_TICKS(4000)) == pdTRUE;
}

void unlockSd() {
  if (gSdMutex) xSemaphoreGive(gSdMutex);
}

// The JSON keys, in the same order as the struct. One table is what keeps the file,
// the glass and the web page from drifting: add a field, add a row here.
struct Key {
  const char *name;
  uint8_t Settings::*u8;   // numeric fields (volume, brightness, voice, talkEnd, mp3Volume)
  bool Settings::*b;       // boolean fields
  uint8_t u8Default;
  bool bDefault;
};

// Numeric fields: volume, brightness, voice, talkEnd, mp3Volume.
const Key kNum[] = {
    {"volume", &Settings::volume, nullptr, SPEAKER_VOLUME, false},
    {"brightness", &Settings::brightness, nullptr, 100, false},
    {"voice", &Settings::voice, nullptr, 0, false},
    {"talkEnd", &Settings::talkEnd, nullptr, 1, false},
    {"mp3Volume", &Settings::mp3Volume, nullptr, 60, false},
    {"idleDim", &Settings::idleDim, nullptr, 2, false},    // minutes of inactivity -> low power
    {"idleOff", &Settings::idleOff, nullptr, 0, false},    // minutes of inactivity -> screen off
};
const int kNumCount = (int)(sizeof(kNum) / sizeof(kNum[0]));

// Boolean fields: wakeWord, sounds, autonomous, imuEnabled, audioEnabled, csvLog.
const Key kBool[] = {
    {"wakeWord", nullptr, &Settings::wakeWord, false, true},
    {"sounds", nullptr, &Settings::sounds, false, true},
    {"autonomous", nullptr, &Settings::autonomous, false, true},
    {"imuEnabled", nullptr, &Settings::imuEnabled, false, false},
    {"audioEnabled", nullptr, &Settings::audioEnabled, false, true},
    {"csvLog", nullptr, &Settings::csvLog, false, false},
    {"bleEnabled", nullptr, &Settings::bleEnabled, false, false},
    {"statusBattery", nullptr, &Settings::statusBattery, true, false},
    {"statusNet", nullptr, &Settings::statusNet, true, false},
    {"statusActivity", nullptr, &Settings::statusActivity, true, false},
    {"statusPower", nullptr, &Settings::statusPower, true, false},
    {"micAlways", nullptr, &Settings::micAlways, false, false},
    {"eco", nullptr, &Settings::eco, false, false},
    {"wifiSleep", nullptr, &Settings::wifiSleep, true, false},
};
const int kBoolCount = (int)(sizeof(kBool) / sizeof(kBool[0]));

// The NVS key of each field. They are NOT all the same as the JSON name: the old
// NVS layout (see Settings.cpp before this module) used short keys, and a wrong
// mapping would silently reset that setting on the first boot after the migration.
// Keep this table complete: a field missing here reads/writes the JSON name, which
// is a different key from the one the previous firmware wrote.
const char *nvsKey(const char *json) {
  if (!strcmp(json, "volume")) return "vol";
  if (!strcmp(json, "brightness")) return "bright";
  if (!strcmp(json, "wakeWord")) return "wake";
  if (!strcmp(json, "autonomous")) return "auto";
  if (!strcmp(json, "talkEnd")) return "talkend";
  if (!strcmp(json, "imuEnabled")) return "imu";
  if (!strcmp(json, "audioEnabled")) return "aud";
  if (!strcmp(json, "mp3Volume")) return "mp3vol";
  if (!strcmp(json, "csvLog")) return "csv";
  return json;  // voice, sounds: the same name in both layouts
}

}  // namespace

const char *path() { return "/config.json"; }

// ---- JSON <-> struct ----------------------------------------------------------------
void toJson(const Settings &s, JsonObject out) {
  for (int i = 0; i < kNumCount; i++) out[kNum[i].name] = (s.*(kNum[i].u8));
  for (int i = 0; i < kBoolCount; i++) out[kBool[i].name] = (s.*(kBool[i].b));

  // The Wi-Fi networks are settings too: they belong in the same file, so a single
  // document on the card is everything the robot needs. "wifiLast" is the one that
  // connected last (tried first at the next boot).
  JsonArray nets = out["networks"].to<JsonArray>();
  int n = s.networkCount > NET_MAX ? NET_MAX : s.networkCount;
  for (int i = 0; i < n; i++) {
    JsonObject e = nets.add<JsonObject>();
    e["ssid"] = s.networks[i].ssid;
    e["pass"] = s.networks[i].pass;
  }
  out["wifiLast"] = s.wifiLast;

  // The news sources of the News page.
  JsonArray feeds = out["feeds"].to<JsonArray>();
  int f = s.feedCount > FEED_MAX ? FEED_MAX : s.feedCount;
  for (int i = 0; i < f; i++) {
    JsonObject e = feeds.add<JsonObject>();
    e["name"] = s.feeds[i].name;
    e["url"] = s.feeds[i].url;
  }

  // The camera streams: name, url and the optional basic credentials.
  JsonArray streams = out["streams"].to<JsonArray>();
  int st = s.streamCount > STREAM_MAX ? STREAM_MAX : s.streamCount;
  for (int i = 0; i < st; i++) {
    JsonObject e = streams.add<JsonObject>();
    e["name"] = s.streams[i].name;
    e["url"] = s.streams[i].url;
    e["user"] = s.streams[i].user;
    e["pass"] = s.streams[i].pass;
  }
}

bool fromJson(JsonObject in, Settings &s) {
  if (!in) return false;
  // The numeric fields have a range of their own: a hand-edited file (or a web client)
  // must not be able to push the volume to 255 or the brightness out of 20..100, which
  // the old NVS writer clamped and this path would not.
  for (int i = 0; i < kNumCount; i++) {
    if (in[kNum[i].name].is<const char *>() && !strcmp(kNum[i].name, "voice")) {
      // /api/settings returns the voice as a NAME (the web page shows it), while a
      // hand-written file may use the index. Accept both: a name is resolved here, an
      // index is used as it is.
      const char *name = in["voice"].as<const char *>();
      int idx = -1;
      for (int v = 0; v < Settings::VOICE_COUNT; v++)
        if (!strcmp(name, Settings::VOICES[v])) idx = v;
      if (idx < 0) idx = atoi(name);
      (s.*(kNum[i].u8)) = (uint8_t)(idx < 0 ? 0 : idx % Settings::VOICE_COUNT);
      continue;
    }
    if (!in[kNum[i].name].is<int>()) continue;
    int v = in[kNum[i].name].as<int>();
    if (!strcmp(kNum[i].name, "volume")) v = constrain(v, 0, 100);
    else if (!strcmp(kNum[i].name, "brightness")) v = constrain(v, 20, 100);
    else if (!strcmp(kNum[i].name, "mp3Volume")) v = constrain(v, 0, 100);
    (s.*(kNum[i].u8)) = (uint8_t)v;
  }
  for (int i = 0; i < kBoolCount; i++)
    if (in[kBool[i].name].is<bool>()) (s.*(kBool[i].b)) = in[kBool[i].name].as<bool>();
  // The two fields with a range of their own (the others are clamped above).
  s.voice = (uint8_t)(s.voice % Settings::VOICE_COUNT);
  s.talkEnd = (uint8_t)(s.talkEnd % Settings::TALK_END_COUNT);
  s.idleDim = (uint8_t)(s.idleDim % Settings::IDLE_DIM_COUNT);
  s.idleOff = (uint8_t)(s.idleOff % Settings::IDLE_OFF_COUNT);

  // ---- the lists -----------------------------------------------------------------
  // "networks": [{ssid, pass}]. A file without the key leaves the list untouched (so a
  // partial file does not wipe the credentials).
  if (in["networks"].is<JsonArray>()) {
    s.networkCount = 0;
    for (JsonObject e : in["networks"].as<JsonArray>()) {
      if (s.networkCount >= NET_MAX) break;
      const char *ssid = e["ssid"] | "";
      if (!ssid[0]) continue;
      SavedNet &n = s.networks[s.networkCount++];
      snprintf(n.ssid, sizeof(n.ssid), "%.32s", ssid);
      snprintf(n.pass, sizeof(n.pass), "%.64s", (const char *)(e["pass"] | ""));
    }
  }
  if (in["wifiLast"].is<const char *>())
    snprintf(s.wifiLast, sizeof(s.wifiLast), "%.32s", in["wifiLast"].as<const char *>());

  // "feeds": [{name, url}]. Same rule: absent means "leave what is there".
  if (in["feeds"].is<JsonArray>()) {
    s.feedCount = 0;
    for (JsonObject e : in["feeds"].as<JsonArray>()) {
      if (s.feedCount >= FEED_MAX) break;
      const char *url = e["url"] | "";
      if (!url[0]) continue;
      FeedSrc &f = s.feeds[s.feedCount++];
      snprintf(f.name, sizeof(f.name), "%.19s", (const char *)(e["name"] | "news"));
      snprintf(f.url, sizeof(f.url), "%.99s", url);
    }
  }

  // "streams": [{name, url, user, pass}].
  if (in["streams"].is<JsonArray>()) {
    s.streamCount = 0;
    for (JsonObject e : in["streams"].as<JsonArray>()) {
      if (s.streamCount >= STREAM_MAX) break;
      const char *url = e["url"] | "";
      if (!url[0]) continue;
      StreamSrc &x = s.streams[s.streamCount++];
      snprintf(x.name, sizeof(x.name), "%.19s", (const char *)(e["name"] | "camera"));
      snprintf(x.url, sizeof(x.url), "%.109s", url);
      snprintf(x.user, sizeof(x.user), "%.23s", (const char *)(e["user"] | ""));
      snprintf(x.pass, sizeof(x.pass), "%.31s", (const char *)(e["pass"] | ""));
    }
  }
  return true;
}

// ---- SD -----------------------------------------------------------------------------
bool loadFromSd(Settings &s) {
  if (!SD_MMC.exists(path())) return false;
  File f = SD_MMC.open(path());
  if (!f) return false;
  String body = f.readString();
  f.close();
  if (!body.length()) return false;
  JsonDocument d;
  if (deserializeJson(d, body)) {
    Serial.printf("config: %s is not valid JSON (%s)\n", path(), body.substring(0, 40).c_str());
    return false;
  }
  if (!d.is<JsonObject>()) return false;
  if (!fromJson(d.as<JsonObject>(), s)) return false;
  Serial.printf("config: loaded %s (%u bytes)\n", path(), (unsigned)body.length());
  return true;
}

// Replaces path() with the contents of tmp, then drops tmp.
//
// SD_MMC::rename() does not work on this core (the FAT VFS has no rename: it returns
// false on every card), so the "atomic tmp+rename" of the plan is not available here:
// a save that could not replace the file would leave the old JSON forever — the NVS
// cache would still be right, but the editable file would be frozen (which is what
// happened: config.json.tmp stayed on the card and config.json never changed).
// The fallback is the copy: same bytes, one extra file op, and the window in which
// config.json is truncated is covered by the NVS cache (the boot reads that first).
static bool replaceFile(const char *tmp, const char *dst, size_t expect) {
  if (SD_MMC.rename(tmp, dst)) return true;
  File in = SD_MMC.open(tmp);
  if (!in) return false;
  File out = SD_MMC.open(dst, "w");
  if (!out) {
    in.close();
    return false;
  }
  uint8_t chunk[128];
  size_t moved = 0;
  size_t n;
  while ((n = in.read(chunk, sizeof(chunk))) > 0) {
    out.write(chunk, n);
    moved += n;
  }
  in.close();
  out.close();
  bool ok = (moved == expect);
  SD_MMC.remove(tmp);  // either way: the next save rewrites it
  return ok;
}

// The whole configuration as the JSON text that goes on the card (and into the NVS
// cache): ONE document, so every setting — networks and feeds included — has a single
// representation.
static String jsonOf(const Settings &s) {
  JsonDocument d;
  JsonObject o = d.to<JsonObject>();
  toJson(s, o);
  String body;
  serializeJsonPretty(d, body);
  return body;
}

bool saveToSd(const Settings &s) {
  if (!lockSd()) {
    Serial.println("config: sd busy (another save is running)");
    return false;
  }
  String body = jsonOf(s);
  String tmp = String(path()) + ".tmp";
  bool ok = false;
  File f = SD_MMC.open(tmp.c_str(), "w");
  if (!f) {
    Serial.printf("config: cannot write %s\n", tmp.c_str());
  } else {
    size_t n = f.print(body);
    f.close();
    if (n != body.length()) {
      Serial.printf("config: short write (%u/%u)\n", (unsigned)n, (unsigned)body.length());
    } else if (!replaceFile(tmp.c_str(), path(), body.length())) {
      Serial.println("config: cannot replace the file");
    } else {
      ok = true;
      Serial.printf("config: saved %s (%u bytes)\n", path(), (unsigned)body.length());
    }
  }
  unlockSd();
  return ok;
}

// ---- NVS cache ----------------------------------------------------------------------
// The cache is the same JSON text under one key ("json"). The scalar keys of the
// previous firmware are still written (so a downgrade keeps the numbers) and still read
// when "json" is missing (the migration of an existing robot).
static void saveNvs(const Settings &s) {
  Preferences p;
  if (!p.begin("cfg", false)) {
    Serial.println("config: NVS open failed");
    return;
  }
  p.putString("json", jsonOf(s));
  for (int i = 0; i < kNumCount; i++) p.putUChar(nvsKey(kNum[i].name), (s.*(kNum[i].u8)));
  for (int i = 0; i < kBoolCount; i++) p.putBool(nvsKey(kBool[i].name), (s.*(kBool[i].b)));
  p.end();
}

static void loadNvs(Settings &s) {
  Preferences p;
  if (!p.begin("cfg", true)) return;  // nothing saved yet: the defaults stand
  String blob = p.getString("json", "");
  if (blob.length()) {
    JsonDocument d;
    if (!deserializeJson(d, blob) && d.is<JsonObject>()) {
      fromJson(d.as<JsonObject>(), s);
      p.end();
      return;
    }
  }
  // Older installs: the scalar keys only (networks and feeds come from the SD file, or
  // from the legacy "wifi" NVS, which Net migrates once).
  for (int i = 0; i < kNumCount; i++)
    (s.*(kNum[i].u8)) = p.getUChar(nvsKey(kNum[i].name), (s.*(kNum[i].u8)));
  for (int i = 0; i < kBoolCount; i++)
    (s.*(kBool[i].b)) = p.getBool(nvsKey(kBool[i].name), (s.*(kBool[i].b)));
  p.end();
}

// ---- boot / save --------------------------------------------------------------------
void load(Settings &s) {
  loadNvs(s);       // the always-present cache
  loadFromSd(s);    // the editable copy wins, when the card is there
}

bool save(const Settings &s) {
  saveNvs(s);   // immediate: survives a card pull
  bool sd = saveToSd(s);  // the human-editable copy
  Settings::touch();      // the web service's RAM cache re-reads on the next request
  return sd;
}

}  // namespace Config