// The one configuration of the robot, in one place.
//
// WHY THIS EXISTS
// The settings used to live in NVS, written by three different places with three
// different key sets: Settings::save() ("cfg"), the web service's readSettings()
// (the same keys, re-read on every request), and the assistant profiles ("assist").
// Adding a setting meant touching the struct, the glass screen, the web page and
// the NVS layer, and the three could drift apart.
//
// Now every value lives in one struct (Settings) with one schema:
//
//   defaults (compiled, Config.h)
//        <  NVS "cfg"              (the fast, always-present cache)
//        <  /config.json on the SD (the editable, human-readable copy)
//
// /config.json is written on every save (atomic: tmp + rename) and read at boot
// together with the NVS cache. Editing the file from a PC is enough: the next boot
// picks it up, and the web UI can GET/PUT the same JSON at /api/config.
//
// The SD is optional: without a card the NVS cache still holds everything, so a
// missing card never blocks the boot.
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include "../ui/Settings.h"

namespace Config {

// The file on the SD card (root: easy to find from a PC).
const char *path();  // "/config.json"

// Reads the JSON from the SD into `s` (it does not touch the NVS).
// Returns true when a file was read and parsed.
bool loadFromSd(Settings &s);

// Writes `s` to the SD, atomically (config.json.tmp -> rename).
// Returns true on success. A missing or full card is not fatal: it just returns false.
bool saveToSd(const Settings &s);

// Fills `out` with the whole configuration as JSON (the same document as the file).
void toJson(const Settings &s, JsonObject out);

// Applies a JSON document to `s`. Unknown keys are ignored, so an older file still
// loads. Returns false only when the document is not an object.
bool fromJson(JsonObject in, Settings &s);

// Full boot sequence: NVS cache first (always available), then the SD file if it is
// newer/present. The caller gets the resulting Settings and is responsible for
// applying it (the side effects live in the host).
void load(Settings &s);

// Writes the settings everywhere they belong: SD (atomic) and NVS (cache).
// Called by the host after a change; the glass and the web both go through here.
// Returns true when the SD copy was written (the NVS cache is best-effort).
bool save(const Settings &s);

}  // namespace Config

#endif