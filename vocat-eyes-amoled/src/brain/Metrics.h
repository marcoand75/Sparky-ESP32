// Lightweight event/metrics logger. Appends CSV lines to the SD card (or the
// internal LittleFS if no SD), and keeps in-memory counters + a recent-event
// ring for the web dashboard. All logging is thread-safe (spinlock).
#ifndef BRAIN_METRICS_H
#define BRAIN_METRICS_H

#include <Arduino.h>

namespace Metrics {

// Call once after the SD/LittleFS are mounted.
void begin();
// Flush buffered lines periodically; call from the main loop.
void loop(uint32_t nowMs);
// Record one event. `type` is a short tag (face, act, touch, imu, audio, wifi,
// info, button, play, boot, error). `detail` is a short string.
void log(const char *type, const char *detail, float value = 0.0f);
// JSON for the dashboard.
String statsJson();
// Raw CSV history (for download).
String historyCsv();
// True when logging to SD (false = LittleFS).
bool onSd();

}  // namespace Metrics

#endif