// Lightweight resident web service: runs on its own FreeRTOS task on core 1.
// Pages served from flash (PROGMEM), JSON API writes to NVS.
// Uses ESP32-core WebServer + project's existing WebSocketsServer.
#ifndef WEB_WEBSERVICE_H
#define WEB_WEBSERVICE_H

#include <stdint.h>

#include "../ui/Settings.h"

class Sensors;  // forward

namespace WebService {

// Start HTTP server (port 80) + WebSocket server (port 80). Blocks until
// WiFi is connected (up to 30 s, then polls once per frame via poll()).
void begin(Sensors *sensors);

// Call once per frame. Drives handleClient() so the HTTP server can serve requests.
// Returns true while at least one WebSocket client is connected.
bool poll(const Sensors &s, uint32_t uptime_ms);

// Read / write current settings from/to NVS. Used by the API handler internally;
// exposed here only for callers that need to synchronise with main().
void readSettings(Settings &out);
void writeSettings(const Settings &in);

}  // namespace WebService

#endif
