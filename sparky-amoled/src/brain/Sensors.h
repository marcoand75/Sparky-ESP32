// Sensor fusion: touch, microphones, battery, IMU, RTC, light.
// All sensors are polled at frame rate and their state is exposed in a single
// struct that the Brain reads.
#ifndef BRAIN_SENSORS_H
#define BRAIN_SENSORS_H

#include <stdint.h>

#include "../../Config.h"
#include "../hw/Battery.h"
#include "../hw/Imu.h"
#include "../hw/Rtc.h"

// Time from the RTC (PCF85063A) - uses hw/Rtc.h ClockTime
// Battery info from AXP2101 PMU - uses hw/Battery.h BatteryState

// Touch gesture classification.
enum Gesture : uint8_t {
  G_NONE = 0,
  G_TAP,        // short press, no movement
  G_HOLD,       // long press, no movement
  G_STROKE,     // movement while pressed (generic)
  G_SWIPE_DOWN, // net downward finger travel > 20 FU -> scroll up in menus
  G_SWIPE_UP,   // net upward finger travel > 20 FU   -> scroll down in menus
};

// One consolidated sensor snapshot for the Brain.
struct SensorState {
  // Mono microphone envelope (ES8311 I2S RX)
  bool soundDirValid = false;
  float soundDir = 0.0f;    // degrees, + = right of robot
  float soundLevel = 0.0f;  // rms 0..1

  // Derived audio events
  bool sound = false;       // loud sound detected (bang)
  bool voice = false;       // voice detected
  bool wakeWord = false;    // wake word detected
  bool lightEdge = false;   // light level changed

  // Continuous audio level from Listener (RMS 0..1). Updated every poll().
  float audioLevel = 0.0f;        // current frame RMS
  float audioFloor = 0.01f;       // background floor level
  uint32_t audioDirMs_ = 0;       // last direction estimate timestamp (ms)

  // Touch (CST816S/CST820) - coordinates in face units (128x64 stage)
  bool touching = false;
  float touchX = 0.0f, touchY = 0.0f;
  Gesture gesture = G_NONE;
  float gestureX = 0.0f, gestureY = 0.0f;
  float strokeLength = 0.0f;  // cumulative travel during a stroke/swipe (face units)

  // Battery (AXP2101) - uses hw/Battery.h BatteryState
  BatteryState battery;

  // IMU (QMI8658) - uses hw/Imu.h ImuData
  bool imuValid = false;
  float accelX = 0.0f, accelY = 0.0f, accelZ = 0.0f;
  float gyroX = 0.0f, gyroY = 0.0f, gyroZ = 0.0f;

  // Climate (temperature from IMU or dedicated sensor)
  bool climateValid = false;
  float tempC = 20.0f;

  // Light / dark detection (from IMU or time)
  bool dark = false;

  // Clock (PCF85063A RTC) - uses hw/Rtc.h ClockTime
  ClockTime clock;
  bool rtcValid = false;
};

class Sensors {
 public:
  void begin();
  void poll();        // read all sensors immediately (I2C, I2S)
  void update(uint32_t nowMs);  // process, filter, detect gestures

  const SensorState &state() const { return state_; }

   // Called from other modules to inject events
   void noteVoice(float dirDeg, float level);
   void noteNoise(float dirDeg, float level);
   void noteWakeWord(float dirDeg);
   void setClock(const ClockTime &t);
    // Feed Listener's per-frame level/floor/direction into sensors_state_.
    void injectAudioLevel(float rms, float floor, float dirDeg, uint32_t nowMs);
  // A touch injected by the web (a tap on the page, a button simulated): it produces
  // the same SensorState the glass would have produced, so the app under test does not
  // know the difference. Called from the loop, after poll().
  // `holdMs` > 0 keeps the finger down for that long before the release (a synthetic
  // hold of `holdMs` ms, used by the tests to check the 500 ms wake); 0 is a tap.
  void injectTap(float x, float y, uint32_t nowMs, uint32_t holdMs = 0);
  // A short/long press of a side button, injected: the loop reads these latches
  // together with the hardware ones, so the injection is invisible to the app.
  void injectSide(bool boot, bool longPress);
  bool rtcValid() const { return state_.rtcValid; }
  // Applies the injected touch/side latches to state_ (called by the loop after update).
  void pollInjected(uint32_t nowMs);

 private:
  SensorState state_;
  uint32_t lastPollMs_ = 0;
  uint32_t lastPwrMs_ = 0;   // the PMU is polled at PWR_PERIOD_MS, not per frame

  // Latches filled by the audio task (Listener) and consumed by poll() in the
  // main task. Without these the per-frame "clear" in poll() erased the events
  // before the Brain ever saw them, so the robot never reacted to sound.
  volatile bool latchNoise_ = false;
  volatile bool latchVoice_ = false;
  volatile bool latchWake_ = false;
  volatile float latchDir_ = 0.0f;
  volatile float latchLevel_ = 0.0f;

  // touch gesture detection
  uint32_t touchDownMs_ = 0;
  float touchStartX_ = 0, touchStartY_ = 0;
  float strokeLen_ = 0.0f;      // cumulative travel while finger is down
  float lastTouchX_ = 0, lastTouchY_ = 0;  // previous touch pos for per-frame delta
  bool touchWasDown_ = false;

  // Latches for the side buttons injected by the web: the loop reads them together
  // with the hardware flags, so an injected press is indistinguishable from a real one.
  volatile bool latchBootShort_ = false, latchBootLong_ = false;
  volatile bool latchPwrShort_ = false, latchPwrLong_ = false;

  // The touch injected by the web: applied after update() (which clears the gesture).
  volatile bool injTap_ = false;
  float injTapX_ = 0.0f, injTapY_ = 0.0f;
  uint32_t injTapMs_ = 0;
  uint32_t injHoldUntil_ = 0;  // a synthetic hold in progress (0 = none)
  uint32_t injHoldMs_ = 0;     // how long it was asked to last (picks G_TAP / G_HOLD)

 public:
  // Consumed by the loop: true when the web injected a press for that button.
  bool takeInjected(bool boot, bool &longPress);
};

#endif