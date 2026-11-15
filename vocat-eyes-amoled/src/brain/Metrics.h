// Lightweight event/metrics logger. Appends CSV lines to the SD card (or the
// internal LittleFS if no SD), and keeps in-memory counters + a recent-event
// ring for the web dashboard. All logging is thread-safe (spinlock).
#ifndef BRAIN_METRICS_H
#define BRAIN_METRICS_H

#include <Arduino.h>

namespace Metrics {

// The CSV on SD costs an open/write/close every few seconds, which competes
// with the MP3 reads. It is off by default; the counters in RAM always work.
void setEnabled(bool on);
bool enabled();
// Call once after the SD/LittleFS are mounted.
void begin();
// Flush buffered lines periodically; call from the main loop.
void loop(uint32_t nowMs);
// Record one event. `type` is a short tag: face, act, touch, imu, audio, wifi, info,
// button, play, boot, error, power, motion, gallery, assistant. An unknown tag is
// counted as "other", so add new tags to Metrics.cpp's TYPE_NAMES too.
void log(const char *type, const char *detail, float value = 0.0f);
// A power sample (battery, current, USB, charging): one every 10 s and on every
// change. Kept in a ring of its own so the dashboard can draw the last 20 minutes.
void logPower(uint32_t up, int percent, int milliamps, bool usb, bool charging, int millivolts);
// JSON for the dashboard.
String statsJson();
// The same statistics but for a range: the CSV is aggregated in 24 buckets and only
// the lines inside the window are read. `hours` 0 = 24.
String statsRangeJson(uint32_t hours);
// The power history (battery %, mA, USB, charging), oldest first.
String powerJson();
// Raw CSV history (for download).
String historyCsv();
// True when logging to SD (false = LittleFS).
bool onSd();

}  // namespace Metrics

#endif
