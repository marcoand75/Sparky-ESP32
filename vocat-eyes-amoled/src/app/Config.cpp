#include "Config.h"

#include <SD_MMC.h>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <stdlib.h>

#if !defined(EMULATOR)
#include <LittleFS.h>
#endif

namespace Config {
namespace {

// One writer at a time: the glass, the web and the boot all call save(), and a save is two
// file writes (the internal flash, then the SD mirror). The Arduino file APIs are not
// re-entrant, so the lock covers the whole operation, not only the SD part.
SemaphoreHandle_t gSaveMutex = nullptr;

bool lockSave() {
  if (!gSaveMutex) gSaveMutex = xSemaphoreCreateMutex();
  if (!gSaveMutex) return false;
  return xSemaphoreTake(gSaveMutex, pdMS_TO_TICKS(4000)) == pdTRUE;
}

void unlockSave() {
  if (gSaveMutex) xSemaphoreGive(gSaveMutex);
}

// The JSON keys, in the same order as the struct. They are still used for the one-time
// migration from the old config.json and for the read-only compatibility export.
struct Key {
  const char *name;
  uint8_t Settings::*u8;
  bool Settings::*b;
  uint8_t u8Default;
  bool bDefault;
};

const Key kNum[] = {
    {"volume", &Settings::volume, nullptr, SPEAKER_VOLUME, false},
    {"brightness", &Settings::brightness, nullptr, 100, false},
    {"voice", &Settings::voice, nullptr, 0, false},
    {"talkEnd", &Settings::talkEnd, nullptr, 1, false},
    {"mp3Volume", &Settings::mp3Volume, nullptr, 60, false},
    {"idleDim", &Settings::idleDim, nullptr, 2, false},
    {"idleOff", &Settings::idleOff, nullptr, 0, false},
};
const int kNumCount = (int)(sizeof(kNum) / sizeof(kNum[0]));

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
  return json;
}

// ---- the binary format ----------------------------------------------------------------
// The canonical store is a versioned binary blob in a FILE on the internal flash
// (LittleFS, the "spiffs" partition). The SD card keeps the same bytes as a mirror/export.
//
//   file:  "VCFG" | version u16 | reserved u16 | payload length u32 | payload CRC32 |
//          revision u32 | payload
//
// The payload is a fixed layout (the same since the first version), so a file written by an
// older firmware stays readable: version 1 has no revision field, version 2 has it.
//
// Why a file and not the NVS: the NVS stores a blob as one chunk per 4 KB page, and this
// payload is 4297 bytes, so it needs two pages. The "nvs" partition is 0x5000 (20 KB, 630
// entries): after a few saves the free entries are fragmented and putBytes() fails with
// ESP_ERR_NVS_NOT_ENOUGH_SPACE. The SD copy still worked, so the web answered "saved" while
// the setting was lost at the next boot (the NVS was authoritative and still held the old
// bytes). Measured on the device: "NVS write FAILED (4297 bytes, entries 464/630 used)".
// A file has no page limit and no garbage collector, so any future setting fits.
//
// The revision makes a partial save harmless: both copies carry it, and the boot loads the
// highest one. If the flash write fails but the SD write succeeds, the SD copy (newer) wins
// and the flash one is rewritten; if both fail, the previous configuration stays in place.
constexpr char kMagic[4] = {'V', 'C', 'F', 'G'};
constexpr uint16_t kBinaryVersion = 2;
constexpr uint16_t kBinaryVersionV1 = 1;
constexpr size_t kHeaderSizeV1 = 16;  // magic + version + reserved + length + CRC
constexpr size_t kHeaderSize = 20;    // ... + revision (version 2)
constexpr size_t kPayloadSize =
    (size_t)kNumCount + (size_t)kBoolCount + 3u + sizeof(Settings::wifiLast) +
    sizeof(SavedNet) * NET_MAX + sizeof(FeedSrc) * FEED_MAX + sizeof(StreamSrc) * STREAM_MAX;

// The revision of the configuration in RAM. It comes from the copy loaded at boot and is
// bumped by every save, so the two copies can be compared after a partial write.
uint32_t gRevision = 0;

// The old configuration file, read once by the JSON migration and then removed.
const char *legacyPath() { return "/config.json"; }

class Writer {
 public:
  Writer(uint8_t *data, size_t capacity) : data_(data), capacity_(capacity) {}
  bool u8(uint8_t value) {
    if (len_ + 1 > capacity_) return false;
    data_[len_++] = value;
    return true;
  }
  bool bytes(const void *src, size_t count) {
    if (!src || len_ + count > capacity_) return false;
    memcpy(data_ + len_, src, count);
    len_ += count;
    return true;
  }
  bool fixedString(const char *src, size_t count) { return bytes(src, count); }
  size_t length() const { return len_; }

 private:
  uint8_t *data_;
  size_t capacity_;
  size_t len_ = 0;
};

class Reader {
 public:
  Reader(const uint8_t *data, size_t length) : data_(data), length_(length) {}
  bool u8(uint8_t *value) {
    if (pos_ + 1 > length_) return false;
    *value = data_[pos_++];
    return true;
  }
  bool bytes(void *dst, size_t count) {
    if (!dst || pos_ + count > length_) return false;
    memcpy(dst, data_ + pos_, count);
    pos_ += count;
    return true;
  }
  bool fixedString(char *dst, size_t count) { return bytes(dst, count); }
  size_t position() const { return pos_; }

 private:
  const uint8_t *data_;
  size_t length_;
  size_t pos_ = 0;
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

uint8_t *allocBuffer(size_t length) {
  void *p = heap_caps_malloc(length, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!p) p = malloc(length);
  return (uint8_t *)p;
}

void clampSettings(Settings &s) {
  s.volume = (uint8_t)constrain((int)s.volume, 0, 100);
  s.brightness = (uint8_t)constrain((int)s.brightness, 20, 100);
  s.mp3Volume = (uint8_t)constrain((int)s.mp3Volume, 0, 100);
  s.voice = (uint8_t)(s.voice % Settings::VOICE_COUNT);
  s.talkEnd = (uint8_t)(s.talkEnd % Settings::TALK_END_COUNT);
  s.idleDim = (uint8_t)(s.idleDim % Settings::IDLE_DIM_COUNT);
  s.idleOff = (uint8_t)(s.idleOff % Settings::IDLE_OFF_COUNT);
  if (s.networkCount > NET_MAX) s.networkCount = NET_MAX;
  if (s.feedCount > FEED_MAX) s.feedCount = FEED_MAX;
  if (s.streamCount > STREAM_MAX) s.streamCount = STREAM_MAX;
}

// Writes the payload into `dst`. No copy of the 4.3 KB Settings object is made: the values
// are clamped and written one by one.
bool encodePayload(const Settings &s, uint8_t *dst, size_t capacity, size_t *outLength) {
  Writer w(dst, capacity);
  uint8_t volume = (uint8_t)constrain((int)s.volume, 0, 100);
  uint8_t brightness = (uint8_t)constrain((int)s.brightness, 20, 100);
  uint8_t mp3Volume = (uint8_t)constrain((int)s.mp3Volume, 0, 100);
  uint8_t voice = (uint8_t)(s.voice % Settings::VOICE_COUNT);
  uint8_t talkEnd = (uint8_t)(s.talkEnd % Settings::TALK_END_COUNT);
  uint8_t idleDim = (uint8_t)(s.idleDim % Settings::IDLE_DIM_COUNT);
  uint8_t idleOff = (uint8_t)(s.idleOff % Settings::IDLE_OFF_COUNT);
  const uint8_t values[] = {volume, brightness, voice, talkEnd, mp3Volume, idleDim, idleOff};
  for (size_t i = 0; i < sizeof(values) / sizeof(values[0]); i++)
    if (!w.u8(values[i])) return false;
  for (int i = 0; i < kBoolCount; i++)
    if (!w.u8((s.*(kBool[i].b)) ? 1 : 0)) return false;
  if (!w.u8(s.networkCount > NET_MAX ? NET_MAX : s.networkCount) ||
      !w.u8(s.feedCount > FEED_MAX ? FEED_MAX : s.feedCount) ||
      !w.u8(s.streamCount > STREAM_MAX ? STREAM_MAX : s.streamCount))
    return false;
  if (!w.fixedString(s.wifiLast, sizeof(s.wifiLast))) return false;
  for (int i = 0; i < NET_MAX; i++) {
    if (!w.fixedString(s.networks[i].ssid, sizeof(s.networks[i].ssid)) ||
        !w.fixedString(s.networks[i].pass, sizeof(s.networks[i].pass)))
      return false;
  }
  for (int i = 0; i < FEED_MAX; i++) {
    if (!w.fixedString(s.feeds[i].name, sizeof(s.feeds[i].name)) ||
        !w.fixedString(s.feeds[i].url, sizeof(s.feeds[i].url)))
      return false;
  }
  for (int i = 0; i < STREAM_MAX; i++) {
    if (!w.fixedString(s.streams[i].name, sizeof(s.streams[i].name)) ||
        !w.fixedString(s.streams[i].url, sizeof(s.streams[i].url)) ||
        !w.fixedString(s.streams[i].user, sizeof(s.streams[i].user)) ||
        !w.fixedString(s.streams[i].pass, sizeof(s.streams[i].pass)))
      return false;
  }
  if (w.length() != kPayloadSize) return false;
  *outLength = w.length();
  return true;
}

bool decodePayload(const uint8_t *data, size_t length, Settings &s) {
  if (!data || length != kPayloadSize) return false;
  Reader r(data, length);
  uint8_t value = 0;
  for (int i = 0; i < kNumCount; i++) {
    if (!r.u8(&value)) return false;
    (s.*(kNum[i].u8)) = value;
  }
  for (int i = 0; i < kBoolCount; i++) {
    if (!r.u8(&value)) return false;
    (s.*(kBool[i].b)) = value != 0;
  }
  if (!r.u8(&s.networkCount) || !r.u8(&s.feedCount) || !r.u8(&s.streamCount)) return false;
  if (!r.fixedString(s.wifiLast, sizeof(s.wifiLast))) return false;
  s.wifiLast[sizeof(s.wifiLast) - 1] = 0;
  for (int i = 0; i < NET_MAX; i++) {
    if (!r.fixedString(s.networks[i].ssid, sizeof(s.networks[i].ssid)) ||
        !r.fixedString(s.networks[i].pass, sizeof(s.networks[i].pass)))
      return false;
    s.networks[i].ssid[sizeof(s.networks[i].ssid) - 1] = 0;
    s.networks[i].pass[sizeof(s.networks[i].pass) - 1] = 0;
  }
  for (int i = 0; i < FEED_MAX; i++) {
    if (!r.fixedString(s.feeds[i].name, sizeof(s.feeds[i].name)) ||
        !r.fixedString(s.feeds[i].url, sizeof(s.feeds[i].url)))
      return false;
    s.feeds[i].name[sizeof(s.feeds[i].name) - 1] = 0;
    s.feeds[i].url[sizeof(s.feeds[i].url) - 1] = 0;
  }
  for (int i = 0; i < STREAM_MAX; i++) {
    if (!r.fixedString(s.streams[i].name, sizeof(s.streams[i].name)) ||
        !r.fixedString(s.streams[i].url, sizeof(s.streams[i].url)) ||
        !r.fixedString(s.streams[i].user, sizeof(s.streams[i].user)) ||
        !r.fixedString(s.streams[i].pass, sizeof(s.streams[i].pass)))
      return false;
    s.streams[i].name[sizeof(s.streams[i].name) - 1] = 0;
    s.streams[i].url[sizeof(s.streams[i].url) - 1] = 0;
    s.streams[i].user[sizeof(s.streams[i].user) - 1] = 0;
    s.streams[i].pass[sizeof(s.streams[i].pass) - 1] = 0;
  }
  clampSettings(s);
  return true;
}

// ---- the header ------------------------------------------------------------------------
void writeHeader(uint8_t *dst, size_t payloadLength, uint32_t revision, uint32_t checksum) {
  uint16_t version = kBinaryVersion;
  uint16_t reserved = 0;
  uint32_t length = (uint32_t)payloadLength;
  memcpy(dst, kMagic, sizeof(kMagic));
  memcpy(dst + 4, &version, sizeof(version));
  memcpy(dst + 6, &reserved, sizeof(reserved));
  memcpy(dst + 8, &length, sizeof(length));
  memcpy(dst + 12, &checksum, sizeof(checksum));
  memcpy(dst + 16, &revision, sizeof(revision));
}

// Accepts both versions: 1 (no revision) and 2 (with it).
bool parseHeader(const uint8_t *h, size_t size, uint16_t *version, uint32_t *payloadLength,
                 uint32_t *checksum, uint32_t *revision) {
  if (!h || size < kHeaderSizeV1) return false;
  if (memcmp(h, kMagic, sizeof(kMagic)) != 0) return false;
  uint16_t v = 0, reserved = 0;
  uint32_t length = 0, crc = 0, rev = 0;
  memcpy(&v, h + 4, sizeof(v));
  memcpy(&reserved, h + 6, sizeof(reserved));
  memcpy(&length, h + 8, sizeof(length));
  memcpy(&crc, h + 12, sizeof(crc));
  if (v != kBinaryVersion && v != kBinaryVersionV1) return false;
  if (v == kBinaryVersion) {
    if (size < kHeaderSize) return false;
    memcpy(&rev, h + 16, sizeof(rev));
  }
  *version = v;
  *payloadLength = length;
  *checksum = crc;
  *revision = rev;
  return true;
}

// ---- the two copies: internal flash (canonical) and SD (mirror) ------------------------
// Both are written as "<name>.tmp" and renamed: a power loss between the write and the
// rename leaves the previous configuration in place. The loader also tries the ".tmp" file,
// so an interrupted rename is not a lost configuration (the CRC and the length still have to
// match, which rejects a half-written file).
bool saveBlob(fs::FS &fs, const char *tmp, const char *dst, const uint8_t *blob, size_t length,
              const char *label) {
  File f = fs.open(tmp, "w");
  if (!f) {
    Serial.printf("config: cannot write %s (%s)\n", tmp, label);
    return false;
  }
  size_t wrote = f.write(blob, length);
  f.close();
  if (wrote != length) {
    Serial.printf("config: short write on %s\n", label);
    fs.remove(tmp);
    return false;
  }
  if (fs.rename(tmp, dst)) {
    Serial.printf("config: saved %s (%s, %u bytes)\n", dst, label, (unsigned)length);
    return true;
  }
  // rename failed (different directories on some FS): copy, then drop the temporary.
  File in = fs.open(tmp, "r");
  if (!in) return false;
  File out = fs.open(dst, "w");
  if (!out) {
    in.close();
    return false;
  }
  uint8_t chunk[128];
  size_t moved = 0;
  bool ok = true;
  size_t n;
  while ((n = in.read(chunk, sizeof(chunk))) > 0) {
    if (out.write(chunk, n) != n) {
      ok = false;
      break;
    }
    moved += n;
  }
  in.close();
  out.close();
  fs.remove(tmp);
  if (!ok || moved != length) {
    Serial.printf("config: cannot replace the %s copy\n", label);
    return false;
  }
  Serial.printf("config: saved %s (%s, %u bytes)\n", dst, label, (unsigned)length);
  return true;
}

bool loadBlob(fs::FS &fs, const char *path, Settings &s, uint32_t *revision, const char *label) {
  File f = fs.open(path, "r");
  if (!f) {
    Serial.printf("config: %s: %s not readable\n", label, path);
    return false;
  }
  uint8_t header[kHeaderSize];
  size_t got = f.read(header, kHeaderSizeV1);
  // The fixed part is read first: it tells the version, and the version tells whether the
  // revision (4 more bytes) is part of the header. Parsing with 16 bytes when the file is a
  // version 2 one fails, so the version is checked before the full parse.
  bool ok = got == kHeaderSizeV1 && memcmp(header, kMagic, sizeof(kMagic)) == 0;
  uint16_t version = 0;
  if (ok) {
    memcpy(&version, header + 4, sizeof(version));
    ok = version == kBinaryVersion || version == kBinaryVersionV1;
  }
  if (ok && version == kBinaryVersion) ok = f.read(header + kHeaderSizeV1, kHeaderSize - kHeaderSizeV1) ==
                                             kHeaderSize - kHeaderSizeV1;
  uint32_t payloadLength = 0, checksum = 0, rev = 0;
  if (ok)
    ok = parseHeader(header, version == kBinaryVersion ? kHeaderSize : kHeaderSizeV1, &version,
                     &payloadLength, &checksum, &rev);
  if (!ok) {
    f.close();
    Serial.printf("config: %s: %s has a bad header (got %u bytes, magic %02X%02X%02X%02X, version %u)\n",
                  label, path, (unsigned)got, header[0], header[1], header[2], header[3],
                  (unsigned)version);
    return false;
  }
  if (payloadLength != kPayloadSize) {
    f.close();
    Serial.printf("config: %s: %s has payload %u bytes, expected %u\n", label, path,
                  (unsigned)payloadLength, (unsigned)kPayloadSize);
    return false;
  }
  uint8_t *payload = allocBuffer(payloadLength);
  if (!payload) {
    f.close();
    Serial.printf("config: %s: out of memory reading %s\n", label, path);
    return false;
  }
  size_t n = f.read(payload, payloadLength);
  f.close();
  bool crcOk = n == payloadLength && crc32(payload, payloadLength) == checksum;
  if (!crcOk) {
    Serial.printf("config: %s: %s failed the CRC check (read %u of %u)\n", label, path, (unsigned)n,
                  (unsigned)payloadLength);
    free(payload);
    return false;
  }
  bool decoded = decodePayload(payload, payloadLength, s);
  free(payload);
  if (!decoded) Serial.printf("config: %s: %s does not decode\n", label, path);
  if (decoded && revision) *revision = rev;
  return decoded;
}

#if !defined(EMULATOR)
const char *flashPath() { return "/config.bin"; }

bool saveFlashBinary(const uint8_t *blob, size_t length) {
  return saveBlob(LittleFS, "/config.bin.tmp", flashPath(), blob, length, "flash");
}

bool loadFlashBinary(Settings &s, uint32_t *revision) {
  if (loadBlob(LittleFS, flashPath(), s, revision, "flash")) return true;
  return loadBlob(LittleFS, "/config.bin.tmp", s, revision, "flash");
}
#else
bool saveFlashBinary(const uint8_t *blob, size_t length) {
  (void)blob;
  (void)length;
  return false;
}
bool loadFlashBinary(Settings &s, uint32_t *revision) {
  (void)s;
  (void)revision;
  return false;
}
#endif

bool saveSdBinary(const uint8_t *blob, size_t length) {
  return saveBlob(SD_MMC, "/config.bin.tmp", "/config.bin", blob, length, "SD");
}

bool loadSdBinary(Settings &s, uint32_t *revision) {
  if (loadBlob(SD_MMC, "/config.bin", s, revision, "SD")) return true;
  return loadBlob(SD_MMC, "/config.bin.tmp", s, revision, "SD");  // interrupted rename
}

// ---- the NVS blob of the previous firmware (read once, then migrated) -------------------
// It has no header: it is the bare fixed payload. It can only be read, never written: the
// NVS cannot hold it reliably (see the note on the binary format).
bool loadNvsLegacy(Settings &s, uint32_t *revision) {
  Preferences p;
  if (!p.begin("cfg", true)) return false;
  size_t length = p.getBytesLength("bin");
  if (!length || length != kPayloadSize) {
    p.end();
    return false;
  }
  uint8_t *payload = allocBuffer(length);
  if (!payload) {
    p.end();
    return false;
  }
  size_t got = p.getBytes("bin", payload, length);
  p.end();
  bool ok = got == length && decodePayload(payload, length, s);
  free(payload);
  if (ok && revision) *revision = 0;
  return ok;
}

void clearNvsLegacy() {
  Preferences p;
  if (!p.begin("cfg", false)) return;
  p.clear();
  p.end();
}

// ---- one-time JSON migration -------------------------------------------------------------
bool loadLegacyNvs(Settings &s) {
  Preferences p;
  if (!p.begin("cfg", true)) return false;
  bool found = false;
  String blob = p.getString("json", "");
  if (blob.length()) {
    JsonDocument d;
    if (!deserializeJson(d, blob) && d.is<JsonObject>()) {
      fromJson(d.as<JsonObject>(), s, true);
      found = true;
    }
  }
  if (!found) {
    for (int i = 0; i < kNumCount; i++)
      (s.*(kNum[i].u8)) = p.getUChar(nvsKey(kNum[i].name), (s.*(kNum[i].u8)));
    for (int i = 0; i < kBoolCount; i++)
      (s.*(kBool[i].b)) = p.getBool(nvsKey(kBool[i].name), (s.*(kBool[i].b)));
  }
  p.end();
  return found;
}

bool loadLegacySd(Settings &s) {
  if (!SD_MMC.exists(legacyPath())) return false;
  File f = SD_MMC.open(legacyPath());
  if (!f) return false;
  String body = f.readString();
  f.close();
  if (!body.length()) return false;
  JsonDocument d;
  if (deserializeJson(d, body) || !d.is<JsonObject>()) return false;
  return fromJson(d.as<JsonObject>(), s, true);
}

}  // namespace

const char *path() { return "/config.bin"; }

// ---- JSON compatibility helpers ----------------------------------------------------------
void toJson(const Settings &s, JsonObject out, bool includeSecrets) {
  for (int i = 0; i < kNumCount; i++) out[kNum[i].name] = (s.*(kNum[i].u8));
  for (int i = 0; i < kBoolCount; i++) out[kBool[i].name] = (s.*(kBool[i].b));

  JsonArray nets = out["networks"].to<JsonArray>();
  int n = s.networkCount > NET_MAX ? NET_MAX : s.networkCount;
  for (int i = 0; i < n; i++) {
    JsonObject e = nets.add<JsonObject>();
    e["ssid"] = s.networks[i].ssid;
    if (includeSecrets)
      e["pass"] = s.networks[i].pass;
    else
      e["hasPassword"] = s.networks[i].pass[0] != 0;
  }
  out["wifiLast"] = s.wifiLast;

  JsonArray feeds = out["feeds"].to<JsonArray>();
  int f = s.feedCount > FEED_MAX ? FEED_MAX : s.feedCount;
  for (int i = 0; i < f; i++) {
    JsonObject e = feeds.add<JsonObject>();
    e["name"] = s.feeds[i].name;
    e["url"] = s.feeds[i].url;
  }

  JsonArray streams = out["streams"].to<JsonArray>();
  int st = s.streamCount > STREAM_MAX ? STREAM_MAX : s.streamCount;
  for (int i = 0; i < st; i++) {
    JsonObject e = streams.add<JsonObject>();
    e["name"] = s.streams[i].name;
    e["url"] = s.streams[i].url;
    e["user"] = s.streams[i].user;
    if (includeSecrets)
      e["pass"] = s.streams[i].pass;
    else
      e["hasPassword"] = s.streams[i].pass[0] != 0;
  }
}

bool fromJson(JsonObject in, Settings &s, bool includeLists) {
  if (!in) return false;
  for (int i = 0; i < kNumCount; i++) {
    if (in[kNum[i].name].is<const char *>() && !strcmp(kNum[i].name, "voice")) {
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
  clampSettings(s);
  if (!includeLists) return true;

  if (in["networks"].is<JsonArray>()) {
    s.networkCount = 0;
    JsonArray networks = in["networks"].as<JsonArray>();
    for (JsonObject e : networks) {
      if (s.networkCount >= NET_MAX) break;
      const char *ssid = e["ssid"] | "";
      if (!ssid[0]) continue;
      SavedNet &n = s.networks[s.networkCount++];
      snprintf(n.ssid, sizeof(n.ssid), "%.32s", ssid);
      snprintf(n.pass, sizeof(n.pass), "%.64s", (const char *)(e["pass"] | ""));
    }
  }
  if (in["wifiLast"].is<const char *>() && !in["wifiLast"].as<const char *>()[0])
    s.wifiLast[0] = 0;
  else if (in["wifiLast"].is<const char *>())
    snprintf(s.wifiLast, sizeof(s.wifiLast), "%.32s", in["wifiLast"].as<const char *>());

  if (in["feeds"].is<JsonArray>()) {
    s.feedCount = 0;
    JsonArray feeds = in["feeds"].as<JsonArray>();
    for (JsonObject e : feeds) {
      if (s.feedCount >= FEED_MAX) break;
      const char *url = e["url"] | "";
      if (!url[0]) continue;
      FeedSrc &f = s.feeds[s.feedCount++];
      snprintf(f.name, sizeof(f.name), "%.19s", (const char *)(e["name"] | "news"));
      snprintf(f.url, sizeof(f.url), "%.99s", url);
    }
  }

  if (in["streams"].is<JsonArray>()) {
    s.streamCount = 0;
    JsonArray streams = in["streams"].as<JsonArray>();
    for (JsonObject e : streams) {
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

// ---- boot / save -------------------------------------------------------------------------
void load(Settings &s) {
  // The flash copy is the canonical one; the SD card is the mirror. Both carry the revision,
  // so the newest valid copy wins even when only one of the two writes of the last save
  // succeeded.
  uint32_t revFlashFile = 0, revSdFile = 0;
  bool haveFlashFile = loadFlashBinary(s, &revFlashFile);
  bool haveSdFile = false;

  // The SD copy is decoded into a temporary buffer (PSRAM): the Settings object is 4.3 KB
  // and two of them do not fit on the boot stack.
  Settings *alt = (Settings *)heap_caps_malloc(sizeof(Settings), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (!alt) alt = (Settings *)malloc(sizeof(Settings));
  if (alt) {
    haveSdFile = loadSdBinary(*alt, &revSdFile);
    if (haveSdFile && (!haveFlashFile || revSdFile > revFlashFile)) memcpy(&s, alt, sizeof(Settings));
    free(alt);
  } else if (!haveFlashFile) {
    // No PSRAM buffer: the SD copy is the only candidate, so it is decoded into the target.
    haveSdFile = loadSdBinary(s, &revSdFile);
  }

  if (haveFlashFile || haveSdFile) {
    bool fromFlash = haveFlashFile && (!haveSdFile || revFlashFile >= revSdFile);
    gRevision = fromFlash ? revFlashFile : revSdFile;
    Serial.printf("config: loaded /config.bin (rev %u, %s)\n", (unsigned)gRevision, fromFlash ? "flash" : "SD");
    // The flash copy must hold the newest bytes: it is missing (the configuration came from
    // the SD) or older than the mirror. Rewriting both copies is cheap and keeps the
    // canonical one authoritative for the next boots.
    if (!haveFlashFile || !fromFlash) save(s);
    return;
  }

  // Last resort: the NVS blob written by the previous firmware (read once).
  uint32_t revNvs = 0;
  if (loadNvsLegacy(s, &revNvs)) {
    gRevision = revNvs;
    SaveResult migrated = save(s);
    if (migrated.ok()) {
      // Cleared only when at least one copy is safely stored: otherwise the blob is the only
      // trace of the configuration and must survive for the next boot.
      clearNvsLegacy();
      Serial.printf("config: migrated from the NVS blob (rev %u, flash=%s, SD=%s)\n",
                    (unsigned)revNvs, migrated.flash ? "yes" : "no", migrated.sd ? "yes" : "no");
    } else {
      Serial.println("config: NVS blob read but NOT stored, keeping it for the next boot");
    }
    return;
  }

  // Migration from the old firmware: read the legacy JSON once, then immediately store the
  // canonical binary form. The old file is removed only after the new copies exist.
  bool found = loadLegacyNvs(s);
  found = loadLegacySd(s) || found;
  if (!found) {
    Serial.println("config: defaults (no saved configuration)");
    return;
  }
  gRevision = 0;
  SaveResult result = save(s);
  Serial.printf("config: migrated JSON -> binary (flash=%s, SD=%s)\n", result.flash ? "yes" : "no",
                result.sd ? "yes" : "no");
  if (result.ok() && SD_MMC.exists(legacyPath())) SD_MMC.remove(legacyPath());
}

SaveResult save(const Settings &s) {
  SaveResult result;
  if (!lockSave()) {
    Serial.println("config: save busy (another write is running)");
    return result;
  }
  uint32_t revision = gRevision + 1;
  size_t capacity = kHeaderSize + kPayloadSize;
  uint8_t *blob = allocBuffer(capacity);
  if (!blob) {
    Serial.println("config: not enough memory for the binary blob");
    unlockSave();
    return result;
  }
  size_t payloadLength = 0;
  if (!encodePayload(s, blob + kHeaderSize, kPayloadSize, &payloadLength)) {
    Serial.println("config: cannot encode the binary blob");
    free(blob);
    unlockSave();
    return result;
  }
  size_t blobLength = kHeaderSize + payloadLength;
  writeHeader(blob, payloadLength, revision, crc32(blob + kHeaderSize, payloadLength));

  // The internal flash is the canonical copy: it is always there, even with no SD card.
  result.flash = saveFlashBinary(blob, blobLength);
  result.sd = saveSdBinary(blob, blobLength);
  free(blob);

  if (result.ok()) {
    gRevision = revision;
    Settings::touch();
  } else {
    Serial.println("config: BOTH copies failed, the previous configuration is still in place");
  }
  unlockSave();
  return result;
}

}  // namespace Config