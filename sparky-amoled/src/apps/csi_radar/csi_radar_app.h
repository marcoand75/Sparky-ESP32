// Sparky-CSI Radar application entry point & lifecycle controller.
#ifndef APPS_CSI_RADAR_APP_H
#define APPS_CSI_RADAR_APP_H

#include <Arduino.h>
#include <ArduinoJson.h>

#include "../../app/App.h"
#include "../../brain/Sensors.h"
#include "../../core/Canvas.h"
#include "csi_dsp.h"
#include "csi_radar_config.h"

namespace CsiRadar {

namespace CsiRadarApp {

void begin();
void open();
void close();
bool active();

bool startCapture();
void stopCapture();
bool running();

void calibrate(uint16_t durationSec = 30);
void setPaused(bool paused);
bool paused();

void update(const SensorState &s, uint32_t nowMs);
void draw(Canvas &c, uint32_t nowMs);
bool onKey(AppKey key);
void poll(uint32_t nowMs);

const RadarConfig &config();
bool applyConfig(const RadarConfig &cfg, bool saveNvs = true);
void snapshot(RadarSnapshot &out);
void captureDiag(CaptureDiag &out);
int scanBssids(ScanApInfo *out, int maxItems);
int copyCsvHistory(CsvRecord *out, int maxRows);

// Sparky shell integration hooks (/api/app/radar)
void json(JsonObject out);
bool handleCommand(const char *cmd, const String &arg, String &result);

}  // namespace CsiRadarApp

}  // namespace CsiRadar

#endif
