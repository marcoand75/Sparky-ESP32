// The configuration on the desktop.
//
// The firmware keeps its settings in four JSON files on the SD card. The ArduinoJson
// mock of the emulator cannot parse a document, so the system group is kept in a plain
// "key=value" file (sdcard/system.cfg) with the same fields: the emulator has to
// remember the volume and the brightness between two runs, and nothing else.
//
// The three lists (wifi, feeds, streams) are not persisted: they are only used by the
// web service and by the network-backed screens, that on the desktop are stubs.
#include <Arduino.h>

#include <stddef.h>
#include <string.h>
#include <stdlib.h>

#include "../src/app/Config.h"

namespace {

struct Field {
  const char *name;
  size_t offset;
};

#define FIELD(n) {#n, offsetof(Settings, n)}
const Field kFields[] = {
    FIELD(volume), FIELD(brightness), FIELD(voice), FIELD(wakeWord), FIELD(sounds),
    FIELD(autonomous), FIELD(talkEnd), FIELD(pttMax), FIELD(imuEnabled), FIELD(audioEnabled),
    FIELD(mp3Volume), FIELD(csvLog), FIELD(bleEnabled), FIELD(eco), FIELD(wifiSleep),
    FIELD(idleDim), FIELD(idleOff), FIELD(wifiOff), FIELD(battRate), FIELD(lang), FIELD(webLang),
    FIELD(notifySys), FIELD(notifyTts), FIELD(notifyMask), FIELD(proact), FIELD(proactTts),
    FIELD(persona), FIELD(statusBattery), FIELD(statusNet), FIELD(statusActivity),
    FIELD(statusPower), FIELD(micAlways),
};
#undef FIELD
const int kFieldCount = (int)(sizeof(kFields) / sizeof(kFields[0]));

const char *kSystemCfg = "/system.cfg";

}  // namespace

namespace Config {

const char *systemPath() { return "/system.json"; }
const char *wifiPath() { return "/wifi.json"; }
const char *feedPath() { return "/feeds.json"; }
const char *streamPath() { return "/streams.json"; }

bool loadSystem(Settings &s) {
  fs::File f = SD_MMC.open(String(kSystemCfg), "r");
  if (!f) return false;
  const size_t len = f.size();
  if (!len) {
    f.close();
    return false;
  }
  char *buf = (char *)malloc(len + 1);
  if (!buf) {
    f.close();
    return false;
  }
  const size_t got = f.read((uint8_t *)buf, len);
  f.close();
  buf[got] = '\0';

  char *line = buf;
  while (line && *line) {
    char *eol = strchr(line, '\n');
    if (eol) *eol = '\0';
    char *eq = strchr(line, '=');
    if (eq) {
      *eq = '\0';
      const int v = atoi(eq + 1);
      for (int i = 0; i < kFieldCount; i++) {
        if (strcmp(kFields[i].name, line) == 0) {
          uint8_t *dst = (uint8_t *)&s + kFields[i].offset;
          *dst = (uint8_t)v;
          break;
        }
      }
    }
    line = eol ? eol + 1 : nullptr;
  }
  free(buf);
  return true;
}

bool saveSystem(const Settings &s) {
  String out;
  for (int i = 0; i < kFieldCount; i++) {
    uint8_t v = 0;
    memcpy(&v, ((const uint8_t *)&s) + kFields[i].offset, 1);
    out += kFields[i].name;
    out += '=';
    out += (int)v;
    out += '\n';
  }
  fs::File f = SD_MMC.open(String(kSystemCfg), "w");
  if (!f) return false;
  const size_t n = out.length();
  f.write((const uint8_t *)out.c_str(), n);
  f.close();
  return true;
}

bool loadWifi(NetworkStore &n) {
  (void)n;
  return false;
}
bool loadFeeds(FeedStore &f) {
  (void)f;
  return false;
}
bool loadStreams(StreamStore &st) {
  (void)st;
  return false;
}
bool saveWifi(const NetworkStore &n) {
  (void)n;
  return true;
}
bool saveFeeds(const FeedStore &f) {
  (void)f;
  return true;
}
bool saveStreams(const StreamStore &st) {
  (void)st;
  return true;
}

void *allocStore(size_t bytes) { return calloc(1, bytes); }

bool migrateLegacy() { return false; }

bool applySystemJson(JsonObject in, Settings &s) {
  (void)in;
  (void)s;
  return false;
}

void toJson(const Settings &s, const NetworkStore *wifi, const FeedStore *feeds,
            const StreamStore *streams, JsonObject out, bool includeSecrets) {
  (void)s;
  (void)wifi;
  (void)feeds;
  (void)streams;
  (void)out;
  (void)includeSecrets;
}

}  // namespace Config
