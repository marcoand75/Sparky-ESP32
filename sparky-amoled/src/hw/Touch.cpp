#include "Touch.h"

#include <Arduino.h>
#include <Wire.h>
#include <string.h>

#include "../../Config.h"
#include "../core/Canvas.h"

namespace {

// The CST816S explicitly reports a lift-off in the event bits of the X-high
// byte. The no-finger/INT fallback below is only for controllers that omit it.
// If the controller freezes and never sends that final report, release the
// stale press only after five seconds of a byte-for-byte identical report.
// This is deliberately slower than the old 40-frame cutoff: a perfectly still
// finger is valid, and the one-second SELECT hold must never be cut short.
constexpr uint32_t kFrozenTimeoutMs = 5000;

// The two controllers answer at the same I2C address but they do not share
// the register map:
//   CST820 : 0x01/0x02 = X, 0x03/0x04 = Y, 0x05 = fingers
//   CST816S: 0x02 = fingers, 0x03/0x04 = X, 0x05/0x06 = Y
// A single read of six bytes starting at 0x01 covers both layouts, so the
// right one can be selected at run time by checking which one produces
// coordinates that lie inside the panel.
bool readBlock(uint8_t reg, uint8_t *buf, uint8_t n) {
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(TOUCH_ADDR, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = (uint8_t)Wire.read();
  return true;
}

}  // namespace

void Touch::begin() {
  // The PMU/IMU/RTC reads just before this leave the bus busy for a moment: a
  // read straight away makes the I2C driver spin (interrupt watchdog). The old
  // boot, slower because of the CSV writes, gave the bus time by accident.
  delay(40);
  pinMode(PIN_TOUCH_INT, INPUT_PULLUP);
  // I2C is already up (hwBoardInit owns Wire.begin()).

  // Identify the controller. The Waveshare BSP for this board probes for a
  // CST816S first and ties the panel x_gap to it, so that is the expected
  // part: it answers with its id on register 0xA7 (0xB5 on some batches,
  // 0xB7 on others). A CST820 keeps its id on register 0x00 instead.
  uint8_t id816s = 0, id820 = 0;
  bool a = readBlock(0xA7, &id816s, 1);
  bool b = readBlock(0x00, &id820, 1);
  if (a && (id816s == 0xB5 || id816s == 0xB7)) {
    cst816s_ = true;
  } else if (b && id820 == 0xB5) {
    cst816s_ = false;
  } else {
    // Unknown part: the Waveshare BSP ships the CST816S driver for this
    // board, so keep that layout as the default.
    cst816s_ = true;
  }
  Serial.printf("touch: 0xA7=0x%02X(%s) 0x00=0x%02X(%s) -> %s layout\n",
                id816s, a ? "ok" : "n/a", id820, b ? "ok" : "n/a",
                cst816s_ ? "CST816S" : "CST820");

  // Drop any touch that was pending when the firmware started.
  uint8_t buf[6];
  readBlock(0x01, buf, sizeof(buf));
  last_.down = false;
  zeroFrames_ = 0;
  zeroSinceMs_ = 0;
  rawValid_ = false;
  rawSinceMs_ = 0;
  frozenLock_ = false;
}

TouchPoint Touch::read() {
  TouchPoint p;

  uint8_t b[6] = {0, 0, 0, 0, 0, 0};
  if (!readBlock(0x01, b, sizeof(b))) {
    misses_++;
    if (misses_ > 2) {
      last_.down = false;
      zeroFrames_ = 0;
    }
    // Keep the coordinates: they are the only record of where the finger was, and the
    // gesture code measures the travel from them on the release frame.
    return last_;
  }
  misses_ = 0;

  const uint32_t nowMs = millis();
  const bool sameRaw = rawValid_ && memcmp(b, lastRaw_, sizeof(b)) == 0;
  if (!sameRaw) {
    memcpy(lastRaw_, b, sizeof(b));
    rawValid_ = true;
    rawSinceMs_ = nowMs;
  }

  // The two readings of the very same bytes.
  int16_t x820 = (int16_t)(((b[0] & 0x0F) << 8) | b[1]);
  int16_t y820 = (int16_t)(((b[2] & 0x0F) << 8) | b[3]);
  uint8_t fingers820 = b[4];

  int16_t x816 = (int16_t)(((b[2] & 0x0F) << 8) | b[3]);
  int16_t y816 = (int16_t)(((b[4] & 0x0F) << 8) | b[5]);
  uint8_t fingers816 = b[1];

  // CST816S event bits live in the top two bits of the X-high byte:
  // 0 = Down, 1 = Up, 2 = Contact. The lower nibble is still X-high, so the
  // event can be decoded without changing the coordinate.
  const uint8_t event816 = (uint8_t)((b[2] >> 6) & 0x03);

  // Use the layout that was identified at startup. The other one is only
  // taken when it is the only one that gives coordinates inside the panel.
  int16_t x, y;
  uint8_t fingers;
  bool used816Layout;
  if (cst816s_) {
    x = x816; y = y816; fingers = fingers816;
    used816Layout = true;
    if (!(fingers > 0 && x816 < SCREEN_W && y816 < SCREEN_H) && fingers820 > 0 &&
        x820 < SCREEN_W && y820 < SCREEN_H) {
      x = x820; y = y820; fingers = fingers820;
      used816Layout = false;
    }
  } else {
    x = x820; y = y820; fingers = fingers820;
    used816Layout = false;
    if (!(fingers > 0 && x820 < SCREEN_W && y820 < SCREEN_H) && fingers816 > 0 &&
        x816 < SCREEN_W && y816 < SCREEN_H) {
      x = x816; y = y816; fingers = fingers816;
      used816Layout = true;
    }
  }

  // A CST816S announces the lift-off explicitly. Trust that event even if the
  // stale finger count or the INT line still says "contact": this is the path
  // that makes every on-screen button release on the first frame after lifting.
  if ((cst816s_ || used816Layout) && event816 == 1) {
    if (last_.down && releases_ < 8) {
      releases_++;
      Serial.printf("touch: release event=up int=%d raw=[%02X %02X %02X %02X %02X %02X]\n",
                    digitalRead(PIN_TOUCH_INT) == LOW ? 0 : 1,
                    b[0], b[1], b[2], b[3], b[4], b[5]);
    }
    last_.down = false;
    zeroFrames_ = 0;
    zeroSinceMs_ = 0;
    frozenLock_ = false;
    return last_;
  }

  // The interrupt line is the most reliable "a finger is on the glass" signal,
  // but on this board it can stay low after the lift-off: the release was then
  // never seen and the push-to-talk kept recording forever. So the empty
  // readings are counted too: two consecutive ones (about 130 ms at 15 fps)
  // are accepted as the release, while an INT high releases immediately.
  bool intLow = (digitalRead(PIN_TOUCH_INT) == LOW);
  if (fingers == 0) {
    if (zeroFrames_ == 0) {
      zeroSinceMs_ = millis();
      // The first empty reading: it can be a read between two reports (a few ms) or the
      // lift-off the controller never announces. Printed only when it follows a real
      // touch, or the log would fill with a line every frame.
      if (last_.down) {
        Serial.printf("touch: lift-off (int=%d) at %u,%u\n", intLow ? 0 : 1, (unsigned)last_.x,
                      (unsigned)last_.y);
      }
    }
    if (zeroFrames_ < 255) zeroFrames_++;
    // The empty readings that last are a lift-off: the INT can stay low forever on this
    // board, so 250 ms of "no finger" is a release even without the second frame.
    bool stale = (last_.down && (uint32_t)(millis() - zeroSinceMs_) > 250);
    if (!intLow || (last_.down && zeroFrames_ >= 2) || stale) {
      // LIFTED. The controller reports no coordinates once the finger is gone, but the
      // release frame is exactly when the gesture is classified: returning a zeroed point
      // made every tap look like a swipe from (0,0) and no page ever saw G_TAP. Keep the
      // last real position and only clear the "down" flag.
      if (last_.down && releases_ < 8) {
        releases_++;
        Serial.printf("touch: release int=%d zero=%u stale=%d raw=[%02X %02X %02X %02X %02X %02X]\n",
                      intLow ? 0 : 1, zeroFrames_, stale ? 1 : 0, b[0], b[1], b[2], b[3], b[4], b[5]);
      }
      last_.down = false;
      zeroFrames_ = 0;
      zeroSinceMs_ = 0;
      frozenLock_ = false;  // a real lift-off: the next touch is a new one
      return last_;
    }
    // INT still low but no coordinate report in these registers (a read between two
    // reports, a second finger, the first frame of a new touch). Reusing the last point
    // is right; using the zeroed registers hit-tested as the LEFT button, which is what
    // made the key fire "up" before the real one.
    return last_;
  }
  zeroFrames_ = 0;
  zeroSinceMs_ = 0;

  p.down = true;
  p.x = (int16_t)(x + TOUCH_X_OFFSET);
  p.y = (int16_t)(y + TOUCH_Y_OFFSET);

#if LCD_ROTATION == 2
  p.x = (int16_t)(SCREEN_W - 1 - p.x);
  p.y = (int16_t)(SCREEN_H - 1 - p.y);
#elif LCD_ROTATION == 1
  { int16_t t = p.x; p.x = (int16_t)(SCREEN_W - 1 - p.y); p.y = t; }
#elif LCD_ROTATION == 3
  { int16_t t = p.x; p.x = p.y; p.y = (int16_t)(SCREEN_H - 1 - t); }
#endif

  if (p.x < 0) p.x = 0;
  if (p.y < 0) p.y = 0;
  if (p.x >= SCREEN_W) p.x = SCREEN_W - 1;
  if (p.y >= SCREEN_H) p.y = SCREEN_H - 1;

  // A single report cannot teleport across the glass while the finger is down: a stray
  // (0, y) sample would land in the LEFT third and fire the wrong key. Ignore it and
  // keep the last point. 160 px allows fast swipes even at 15 fps (eco mode) while
  // still rejecting cross-screen glitches.
  if (last_.down) {
    int32_t dx = (int32_t)p.x - last_.x, dy = (int32_t)p.y - last_.y;
    if (dx * dx + dy * dy > 160 * 160) {
      p.x = last_.x;
      p.y = last_.y;
    }
  }

  if (reported_ < 12) {
    reported_++;
    Serial.printf("touch: %s x=%d y=%d int=%d raw=[%02X %02X %02X %02X %02X %02X]\n",
                  cst816s_ ? "CST816S" : "CST820", p.x, p.y, intLow ? 0 : 1,
                  b[0], b[1], b[2], b[3], b[4], b[5]);
  }

  // The controller can FREEZE after a long hold: the INT stays low and the
  // lift-off is never reported, so a push-to-talk could keep recording until
  // another touch. A frozen controller repeats the complete six-byte report,
  // not merely x/y. Use a generous time threshold so a steady, legitimate
  // finger is never released early; the explicit Up event above is the normal
  // and immediate release path.
  if (frozenLock_) {
    // After a frozen release the controller may keep repeating the same report:
    // it must not look like a new touch. A different report (normally the next
    // Down event) starts a new gesture.
    if (memcmp(b, frozenRaw_, sizeof(frozenRaw_)) != 0) {
      frozenLock_ = false;
    } else {
      p.down = false;
      last_ = p;
      return p;
    }
  }
  if (last_.down && sameRaw && (uint32_t)(nowMs - rawSinceMs_) >= kFrozenTimeoutMs) {
    if (releases_ < 8) {
      releases_++;
      Serial.printf("touch: frozen at %d,%d (same raw report for %u ms) -> release\n", p.x, p.y,
                    (unsigned)(uint32_t)(nowMs - rawSinceMs_));
    }
    last_.down = false;
    frozenLock_ = true;
    memcpy(frozenRaw_, b, sizeof(frozenRaw_));
    p.down = false;  // this frame is the lift-off, not a touch
  }

  last_ = p;
  return p;
}

// Check if coordinates are over the left or right on-screen button
TouchButton Touch::hitButton(int16_t x, int16_t y) {
  // The visible disc is BTN_RADIUS, but a fingertip is 8-10 mm wide: the hit
  // area is a square 6 px wider on each side. The centres are 80 px apart, so
  // the areas cannot overlap.
  // The whole third of the width is the button, not only the icon.
  if (y < LCD_HEIGHT - BTN_BAR_HEIGHT) return BTN_NONE;
  if (x < LCD_WIDTH / 3) return BTN_LEFT;
  if (x < (2 * LCD_WIDTH) / 3) return BTN_OK;
  return BTN_RIGHT;
}
