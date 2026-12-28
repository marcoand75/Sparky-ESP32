// AMOLED 368x448 Touch UI for Sparky-CSI Radar (3 horizontally swipeable screens).
#ifndef APPS_CSI_RADAR_UI_AMOLED_H
#define APPS_CSI_RADAR_UI_AMOLED_H

#include <stdint.h>

#include "../../brain/Sensors.h"
#include "../../core/Canvas.h"
#include "csi_radar_config.h"

namespace CsiRadar {

class CsiUiAmoled {
 public:
  struct Callbacks {
    void (*onCalibrate)() = nullptr;
    void (*onSparkyFloorChanged)(uint8_t floor) = nullptr;
    void (*onSensitivityChanged)(uint8_t sens) = nullptr;
    void (*onSecondaryPingChanged)(bool enabled) = nullptr;
    void (*onExit)() = nullptr;
  };

  void setCallbacks(const Callbacks &cb) { cb_ = cb; }
  void reset();

  void nextScreen();
  void prevScreen();
  uint8_t screenIndex() const { return screen_; }

  void handleUpdate(const SensorState &s, uint32_t nowMs, const RadarConfig &cfg);
  void draw(Canvas &c, uint32_t nowMs, const RadarConfig &cfg, const RadarSnapshot &snap,
            const char *ipStr);

 private:
  void drawTopBar(Canvas &c, const char *ipStr, const RadarSnapshot &snap);
  void drawScreenHome(Canvas &c, const RadarConfig &cfg, const RadarSnapshot &snap);
  void drawScreenOsc(Canvas &c, const RadarConfig &cfg, const RadarSnapshot &snap);
  void drawScreenSettings(Canvas &c, const RadarConfig &cfg, const char *ipStr);
  void drawPageDots(Canvas &c);

  void handleTap(float x, float y, const RadarConfig &cfg);
  void handleHold(float x, float y);

  uint8_t screen_ = 0;         // 0=Home 3-level, 1=Oscilloscope, 2=Settings
  uint8_t focusNode_ = NODE_P1;
  uint32_t lastSwipeMs_ = 0;
  uint32_t lastDrawMs_ = 0;
  bool touchTracked_ = false;
  float touchStartX_ = 0.0f;
  float touchStartY_ = 0.0f;
  float touchLastX_ = 0.0f;
  float touchLastY_ = 0.0f;
  Callbacks cb_;
};

}  // namespace CsiRadar

#endif
