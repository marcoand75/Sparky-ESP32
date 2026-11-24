// The one configuration of the robot, in four small JSON files on the SD card:
//
//   /system.json   the scalars and the switches (always in RAM)
//   /wifi.json     the saved networks (Net owns one while it runs)
//   /feeds.json    the news sources (loaded when the News page opens)
//   /streams.json  the cameras (loaded when the Stream page opens)
//
// One file per group keeps every write small (a few hundred bytes): a new camera does not
// rewrite the Wi-Fi passwords, and a page that needs one group does not have to hold the
// other three in RAM. A group that is not in use is simply not allocated.
//
// The old single /config.json, and the single binary /config.bin of the firmware that
// replaced it, are read once by migrateLegacy() and then split into the four files.
#ifndef APP_CONFIG_H
#define APP_CONFIG_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <stddef.h>

#include "../ui/Settings.h"

namespace Config {

// The four files.
const char *systemPath();   // "/system.json"
const char *wifiPath();     // "/wifi.json"
const char *feedPath();     // "/feeds.json"
const char *streamPath();   // "/streams.json"

// Loads one group, starting from the defaults in the struct: a missing file (a fresh
// card) or a missing key keeps the default, so a partial file is still usable.
// Returns false only when the file exists but cannot be parsed: it is reported on the
// serial and the defaults are used.
bool loadSystem(Settings &s);
bool loadWifi(NetworkStore &n);
bool loadFeeds(FeedStore &f);
bool loadStreams(StreamStore &st);

// Writes one group to "<name>.tmp" and renames it: a power loss between the two steps
// leaves the previous file in place. Returns false when nothing was written.
bool saveSystem(const Settings &s);
bool saveWifi(const NetworkStore &n);
bool saveFeeds(const FeedStore &f);
bool saveStreams(const StreamStore &st);

// The stores are 0.5-3 KB: the callers (the pages, the web handlers) keep them in PSRAM,
// so the internal heap stays free for the TLS buffers and the screen. Returns nullptr when
// even PSRAM is exhausted.
void *allocStore(size_t bytes);

// One-time migration from the previous layouts (the single binary /config.bin, the old
// /config.json, the NVS keys of the oldest firmware). Returns true when there was
// something to migrate; the old files are then renamed to "*.old" (never deleted).
bool migrateLegacy();

// Applies the scalar keys of a JSON object to `s` (the web settings form, which posts a
// partial document: the lists have their own endpoints). Returns false when the document
// has no known scalar key at all, so the caller can refuse it without touching the object.
bool applySystemJson(JsonObject in, Settings &s);

// Compatibility export for the web (read-only): the system settings plus the lists that
// are given. includeSecrets=false replaces the passwords with "hasPassword".
void toJson(const Settings &s, const NetworkStore *wifi, const FeedStore *feeds,
            const StreamStore *streams, JsonObject out, bool includeSecrets = false);

}  // namespace Config

#endif