// The one configuration of the robot, in one place.
//
// The canonical store is a compact, versioned binary blob in a file on the internal flash
// (LittleFS). The SD card keeps the same blob as a mirror/export. The internal copy is
// authoritative, so a missing or slow SD card can never lose the configuration.
//
// The old /config.json format is read once for migration and is never written again.
// The web UI uses typed actions (settings, Wi-Fi, streams, feeds), not a raw JSON editor.
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include "../ui/Settings.h"

namespace Config {

struct SaveResult {
  bool flash = false;  // the internal flash copy (canonical)
  bool sd = false;     // the SD mirror
  bool ok() const { return flash || sd; }
};

// The binary mirror on the SD card.
const char *path();  // "/config.bin"

// Reads the canonical configuration into `s`.
void load(Settings &s);

// Writes the configuration to NVS and to the SD mirror. The payload is serialized once.
// NVS is written first and remains authoritative even when the SD write fails.
SaveResult save(const Settings &s);

// Compatibility export/import helpers. The web uses these only for a read-only export;
// normal writes go through typed, scoped mutations.
void toJson(const Settings &s, JsonObject out, bool includeSecrets = false);
bool fromJson(JsonObject in, Settings &s, bool includeLists = true);

}  // namespace Config

#endif
