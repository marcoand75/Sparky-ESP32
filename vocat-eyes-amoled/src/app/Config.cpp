#include "Config.h"

#include <SD_MMC.h>
#include <Preferences.h>

namespace Config {
namespace {

// One writer at a time: the glass, the web and the boot all call save(). NVS already
// serialises, but the SD does not, and a rename is two FILE ops.
portMUX_TYPE gMux = portMUX_INITIALIZER_UNLOCKED;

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
};
const int kBoolCount = (int)(sizeof(kBool) / sizeof(kBool[0]));

// The NVS key of each field: the same name as the JSON one, so the migration is a
// straight copy and the web page can show the two side by side.
const char *nvsKey(const char *json) {
  // A tiny map, not a table: the names are the same, only a few differ.
  if (!strcmp(json, "brightness")) return "bright";
  if (!strcmp(json, "wakeWord")) return "wake";
  if (!strcmp(json, "audioEnabled")) return "aud";
  if (!strcmp(json, "mp3Volume")) return "mp3vol";
  return json;
}

}  // namespace

const char *path() { return "/config.json"; }

// ---- JSON <-> struct ----------------------------------------------------------------
void toJson(const Settings &s, JsonObject out) {
  for (int i = 0; i < kNumCount; i++) out[kNum[i].name] = (s.*(kNum[i].u8));
  for (int i = 0; i < kBoolCount; i++) out[kBool[i].name] = (s.*(kBool[i].b));
}

bool fromJson(JsonObject in, Settings &s) {
  if (!in) return false;
  for (int i = 0; i < kNumCount; i++) {
    if (in[kNum[i].name].is<int>()) {
      int v = in[kNum[i].name].as<int>();
      (s.*(kNum[i].u8)) = (uint8_t)constrain(v, 0, 255);
    }
  }
  for (int i = 0; i < kBoolCount; i++)
    if (in[kBool[i].name].is<bool>()) (s.*(kBool[i].b)) = in[kBool[i].name].as<bool>();
  // The two fields with a range of their own (the others are clamped to 0..255 above).
  s.voice = (uint8_t)(s.voice % Settings::VOICE_COUNT);
  s.talkEnd = (uint8_t)(s.talkEnd % Settings::TALK_END_COUNT);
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

bool saveToSd(const Settings &s) {
  portENTER_CRITICAL(&gMux);
  String tmp = String(path()) + ".tmp";
  File f = SD_MMC.open(tmp.c_str(), "w");
  if (!f) {
    portEXIT_CRITICAL(&gMux);
    Serial.printf("config: cannot write %s\n", tmp.c_str());
    return false;
  }
  JsonDocument d;
  JsonObject o = d.to<JsonObject>();
  toJson(s, o);
  String body;
  serializeJsonPretty(d, body);
  size_t n = f.print(body);
  f.close();
  portEXIT_CRITICAL(&gMux);
  if (n != body.length()) {
    Serial.printf("config: short write (%u/%u)\n", (unsigned)n, (unsigned)body.length());
    return false;
  }
  if (!SD_MMC.rename(tmp.c_str(), path())) {
    Serial.println("config: rename failed");
    return false;
  }
  Serial.printf("config: saved %s (%u bytes)\n", path(), (unsigned)body.length());
  return true;
}

// ---- NVS cache ----------------------------------------------------------------------
static void saveNvs(const Settings &s) {
  Preferences p;
  if (!p.begin("cfg", false)) {
    Serial.println("config: NVS open failed");
    return;
  }
  for (int i = 0; i < kNumCount; i++) p.putUChar(nvsKey(kNum[i].name), (s.*(kNum[i].u8)));
  for (int i = 0; i < kBoolCount; i++) p.putBool(nvsKey(kBool[i].name), (s.*(kBool[i].b)));
  p.end();
}

static void loadNvs(Settings &s) {
  Preferences p;
  if (!p.begin("cfg", true)) return;  // nothing saved yet: the defaults stand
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