// Radar WebServer integration: REST routes on Sparky's port 80 WebServer +
// WebSocket server (/ws/radar) on port 81 @ 10 Hz (up to 3 concurrent clients).
#ifndef APPS_CSI_RADAR_WEBSERVER_H
#define APPS_CSI_RADAR_WEBSERVER_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WebServer.h>

#include "csi_radar_config.h"

namespace CsiRadar {

namespace RadarWeb {

// Mounts /radar and /api/radar/* onto Sparky's existing port 80 WebServer.
void registerRoutes(WebServer &server);

// Starts/polls the WebSocket server on port 81 (throttled @ 10 Hz broadcast).
void beginWs();
void poll(uint32_t nowMs);
void stopWs();
uint8_t wsClientCount();

// Serializes the live state payload matching spec section 7.2.
void buildStateJson(JsonObject out, bool includeHistory = false);

}  // namespace RadarWeb

}  // namespace CsiRadar

#endif
