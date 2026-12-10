#include "Sensors.h"

#include <Arduino.h>
#include <Wire.h>
#include <math.h>

#include "../../Config.h"
#include "../core/Canvas.h"
#include "../hw/Battery.h"
#include "../hw/Imu.h"
#include "../hw/Rtc.h"
#include "Metrics.h"
#include "../hw/Touch.h"

static Battery battery;
static Imu imu;
static Rtc rtc;
static Touch touch;

void Sensors::begin() {
  // I2C already initialized by hwBoardInit()

  battery.begin();
  imu.begin();
  rtc.begin();
  touch.begin();

  // One PMU read at boot: if the fuel gauge answers we see it in the log, if it
  // does not the battery simply stays 'none' (no hang, no retry storm).
  {
    BatteryState bs = battery.read();
    state_.battery = bs;
    batteryEtaObserve(bs, millis());
    Serial.printf("pmu: %s %u%% %umV %d mA %s%s\n", bs.valid ? "ok" : "none", bs.percent, bs.millivolts,
                  bs.milliamps, bs.charging ? "charging" : "-", bs.usbPresent ? " usb" : "");
  }

  // initial clock read
  ClockTime t = rtc.read();
  if (t.valid) {
    state_.clock.hour = t.hour;
    state_.clock.minute = t.minute;
    state_.clock.second = t.second;
    state_.rtcValid = true;
  }
  lastPollMs_ = millis();
}

void Sensors::poll() {
  // Battery and power: the PMU is there (it answers at 0x34) but its ADC is slow
  // and the bus is shared with the touch, so it is read once a second, not on every
  // frame. The five transactions per frame were the "none" of the old comment.
  if ((uint32_t)(millis() - lastPwrMs_) >= PWR_PERIOD_MS) {
    lastPwrMs_ = millis();
    BatteryState bs = battery.read();
    state_.battery = bs;  // read() already sets `low` (not on the cable)
    // The runtime estimate learns from this: one sample per 4 minutes of discharge.
    batteryEtaObserve(bs, lastPwrMs_);
  }

  // IMU
  ImuData imuData;
  if (imu.read(imuData)) {
    state_.imuValid = imuData.valid;
    if (imuData.valid) {
      state_.accelX = imuData.ax;
      state_.accelY = imuData.ay;
      state_.accelZ = imuData.az;
      state_.gyroX = imuData.gx;
      state_.gyroY = imuData.gy;
      state_.gyroZ = imuData.gz;
      // Motion history: the magnitude of the acceleration, once every 5 s (and it
      // is also the value the face uses to notice a shake).
      static uint32_t lastMotionMs = 0;
      uint32_t nowMs = millis();
      if (lastMotionMs == 0 || (uint32_t)(nowMs - lastMotionMs) >= MOTION_PERIOD_MS) {
        lastMotionMs = nowMs;
        float mag = sqrtf(imuData.ax * imuData.ax + imuData.ay * imuData.ay + imuData.az * imuData.az);
        Metrics::log("motion", "g", mag);
      }
    }
  }

  // RTC
  ClockTime rt = rtc.read();
  if (rt.valid) {
    state_.clock.hour = rt.hour;
    state_.clock.minute = rt.minute;
    state_.clock.second = rt.second;
    state_.rtcValid = true;
  }

  // Touch
  TouchPoint tp = touch.read();
  state_.touching = tp.down;
  // Face units, like the original: the Brain, the settings list and the wifi
  // keyboard all work in the 128 x 104 face coordinate system.
  state_.touchX = Canvas::fromPxX((float)tp.x);
  state_.touchY = Canvas::fromPxY((float)tp.y);

  // Dark detection (based on time if no light sensor)
  // Night hours: 23:00 - 07:00
  if (state_.rtcValid) {
    state_.dark = state_.clock.hour >= NIGHT_FROM_HOUR || state_.clock.hour < NIGHT_TO_HOUR;
  }

  // Climate (temperature from IMU)
  state_.climateValid = state_.imuValid;
  state_.tempC = 20.0f;  // placeholder

  // ---- audio events: consume the latches left by the Listener task -------------
  // poll() runs at the top of update(), right before the Brain reads the state, so
  // events raised asynchronously since the last frame are delivered exactly once.
  state_.sound = state_.voice = state_.wakeWord = false;
  if (latchNoise_) {
    latchNoise_ = false;
    state_.sound = true;
    state_.soundDirValid = true;
    state_.soundDir = latchDir_;
    state_.soundLevel = latchLevel_;
    Metrics::log("audio", "bang", latchLevel_);
  }
  if (latchVoice_) {
    latchVoice_ = false;
    state_.voice = true;
    state_.soundDirValid = true;
    state_.soundDir = latchDir_;
    Metrics::log("audio", "voice", latchLevel_);
  }
  if (latchWake_) {
    latchWake_ = false;
    state_.wakeWord = true;
    state_.soundDirValid = true;
    state_.soundDir = latchDir_;
    state_.soundLevel = 1.0f;
    Metrics::log("audio", "wake");
  }
  state_.lightEdge = false;
}

void Sensors::update(uint32_t nowMs) {
  poll();

  // Touch gesture detection
  if (state_.touching && !touchWasDown_) {
    touchWasDown_ = true;
    touchDownMs_ = nowMs;
    touchStartX_ = state_.touchX;
    touchStartY_ = state_.touchY;
    state_.gesture = G_NONE;
    strokeLen_ = 0.0f;
    lastTouchX_ = state_.touchX;
    lastTouchY_ = state_.touchY;
  } else if (state_.touching && touchWasDown_) {
    // Accumulate cumulative travel while finger stays down (for swipe detection).
    float dx = state_.touchX - lastTouchX_;
    float dy = state_.touchY - lastTouchY_;
    strokeLen_ += sqrtf(dx * dx + dy * dy);
    lastTouchX_ = state_.touchX;
    lastTouchY_ = state_.touchY;
  } else if (!state_.touching && touchWasDown_) {
    touchWasDown_ = false;
    uint32_t held = nowMs - touchDownMs_;
    float dx = state_.touchX - touchStartX_;
    float dy = state_.touchY - touchStartY_;
    // MOVE_PX is a distance in pixels, the gesture works in face units
    float limit = MOVE_PX / FU_PX;

    state_.strokeLength = strokeLen_;

    const float dist2 = dx * dx + dy * dy;
    if (held >= HOLD_MS && dist2 <= limit * limit) {
      state_.gesture = G_HOLD;
      state_.gestureX = touchStartX_;
      state_.gestureY = touchStartY_;
    } else if (dist2 > limit * limit) {
      // Distinguish vertical swipes from generic strokes for menu scrolling.
      // Vertical displacement threshold: 20 face units (~58 px).
      // Horizontal must be smaller than vertical so pure up/down scrolls are
      // not misclassified as swipes when the user intended a long drag.
      const float SWIPE_THRESH = 20.0f;
      if (fabsf(dy) >= SWIPE_THRESH && fabsf(dy) > fabsf(dx)) {
        state_.gesture = (dy < 0) ? G_SWIPE_UP : G_SWIPE_DOWN;
      } else {
        state_.gesture = G_STROKE;
      }
      state_.gestureX = touchStartX_;
      state_.gestureY = touchStartY_;
    } else {
      state_.gesture = G_TAP;
      state_.gestureX = touchStartX_;
      state_.gestureY = touchStartY_;
    }
  } else {
    // Finger up — clear the gesture so it is not seen again by the Brain.
    state_.gesture = G_NONE;
  }
}

void Sensors::noteVoice(float dirDeg, float level) {
  latchDir_ = dirDeg;
  latchLevel_ = level;
  latchVoice_ = true;
}

void Sensors::noteNoise(float dirDeg, float level) {
  latchDir_ = dirDeg;
  latchLevel_ = level;
  latchNoise_ = true;
}

void Sensors::noteWakeWord(float dirDeg) {
  latchDir_ = dirDeg;
  latchWake_ = true;
}

void Sensors::setClock(const ClockTime &t) {
  state_.clock = t;
  ClockTime rt = {true, t.hour, t.minute, t.second, 1, 1, 2026};
  rtc.set(rt);
}

void Sensors::injectAudioLevel(float rms, float floor, float dirDeg, uint32_t nowMs) {
  state_.audioLevel = rms;
  state_.audioFloor = floor;
  if (dirDeg != 0.0f) {
    state_.soundDirValid = true;
    state_.soundDir = dirDeg;
    state_.audioDirMs_ = nowMs;
  }
}

// A touch injected by the web. It is latched and applied by the loop after update():
// update() clears the gesture when the finger is up, so writing the state here would
// be erased before the app could read it.
void Sensors::injectTap(float x, float y, uint32_t nowMs, uint32_t holdMs) {
  injTapX_ = x;
  injTapY_ = y;
  // A hold is not also a one-frame tap: leaving the tap latched made a G_TAP fire on
  // the frame after the release (it pressed the row the hold was supposed to leave
  // alone). Only the hold path delivers the gesture.
  injTap_ = (holdMs == 0);
  injTapMs_ = nowMs;
  injHoldMs_ = holdMs;
  injHoldUntil_ = holdMs ? nowMs + holdMs : 0;
}

// A side button injected by the web: the loop reads the same flags it reads from the
// hardware (bootShort/bootLong, pwrShort/pwrLong), so the injection is invisible.
void Sensors::injectSide(bool boot, bool longPress) {
  if (boot) {
    if (longPress) latchBootLong_ = true;
    else latchBootShort_ = true;
  } else {
    if (longPress) latchPwrLong_ = true;
    else latchPwrShort_ = true;
  }
}

bool Sensors::takeInjected(bool boot, bool &longPress) {
  if (boot) {
    if (latchBootLong_) {
      latchBootLong_ = false;
      longPress = true;
      return true;
    }
    if (latchBootShort_) {
      latchBootShort_ = false;
      longPress = false;
      return true;
    }
  } else {
    if (latchPwrLong_) {
      latchPwrLong_ = false;
      longPress = true;
      return true;
    }
    if (latchPwrShort_) {
      latchPwrShort_ = false;
      longPress = false;
      return true;
    }
  }
  return false;
}

// Applies the injected latches to the state, after update(): this is the one place the
// app sees an injected event, so the injection is indistinguishable from the glass.
void Sensors::pollInjected(uint32_t nowMs) {
  // A synthetic hold: the finger stays down for the requested time. The loop then sees
  // `touching` on every frame, exactly what the panel gives, and the release produces
  // the gesture the length deserves (G_TAP under HOLD_MS, G_HOLD over it).
  if (injHoldUntil_) {
    if ((int32_t)(nowMs - injHoldUntil_) < 0) {
      state_.touching = true;
      state_.touchX = injTapX_;
      state_.touchY = injTapY_;
      state_.gesture = G_NONE;
      return;
    }
    injHoldUntil_ = 0;
    injTap_ = false;
    state_.touching = false;
    state_.gesture = injHoldMs_ >= HOLD_MS ? G_HOLD : G_TAP;
    state_.gestureX = injTapX_;
    state_.gestureY = injTapY_;
    state_.touchX = injTapX_;
    state_.touchY = injTapY_;
    return;
  }
  if (!injTap_) return;
  injTap_ = false;
  state_.gesture = G_TAP;
  // The injected point is in face units, like the touch controller's output (the real
  // path converts with Canvas::fromPxX/fromPxY): the web's /control page and the API
  // both speak face units, so the tap lands where the caller aimed it.
  state_.gestureX = injTapX_;
  state_.gestureY = injTapY_;
  // The app that reads the gesture also reads the position for the hit-test: set both,
  // the way a real tap does.
  state_.touchX = injTapX_;
  state_.touchY = injTapY_;
  // And `touching` for this one frame: the shell reads the glass thirds only while the
  // finger is down (Touch::hitButton), so without it an injected tap would draw a
  // gesture but never press a button — the door would work for the pages and not for
  // the three on-glass buttons, which is the part the API is for.
  state_.touching = true;
  (void)nowMs;
}