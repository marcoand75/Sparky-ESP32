#include "Touch.h"

#include <Arduino.h>
#include <Wire.h>

#include "../../Config.h"
#include "../core/Canvas.h"

namespace {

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
}

TouchPoint Touch::read() {
  TouchPoint p;

  uint8_t b[6] = {0, 0, 0, 0, 0, 0};
  if (!readBlock(0x01, b, sizeof(b))) {
    misses_++;
    if (misses_ > 2) last_.down = false;
    return last_.down ? last_ : p;
  }
  misses_ = 0;

  // The two readings of the very same bytes.
  int16_t x820 = (int16_t)(((b[0] & 0x0F) << 8) | b[1]);
  int16_t y820 = (int16_t)(((b[2] & 0x0F) << 8) | b[3]);
  uint8_t fingers820 = b[4];

  int16_t x816 = (int16_t)(((b[2] & 0x0F) << 8) | b[3]);
  int16_t y816 = (int16_t)(((b[4] & 0x0F) << 8) | b[5]);
  uint8_t fingers816 = b[1];

  // Use the layout that was identified at startup. The other one is only
  // taken when it is the only one that gives coordinates inside the panel.
  int16_t x, y;
  uint8_t fingers;
  if (cst816s_) {
    x = x816; y = y816; fingers = fingers816;
    if (!(fingers > 0 && x816 < SCREEN_W && y816 < SCREEN_H) && fingers820 > 0 &&
        x820 < SCREEN_W && y820 < SCREEN_H) {
      x = x820; y = y820; fingers = fingers820;
    }
  } else {
    x = x820; y = y820; fingers = fingers820;
    if (!(fingers > 0 && x820 < SCREEN_W && y820 < SCREEN_H) && fingers816 > 0 &&
        x816 < SCREEN_W && y816 < SCREEN_H) {
      x = x816; y = y816; fingers = fingers816;
    }
  }

  // The interrupt line is the most reliable "a finger is on the glass" signal.
  bool intLow = (digitalRead(PIN_TOUCH_INT) == LOW);
  if (fingers == 0 && !intLow) {
    last_.down = false;
    return p;
  }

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

  if (reported_ < 12) {
    reported_++;
    Serial.printf("touch: %s x=%d y=%d int=%d raw=[%02X %02X %02X %02X %02X %02X]\n",
                  cst816s_ ? "CST816S" : "CST820", p.x, p.y, intLow ? 0 : 1,
                  b[0], b[1], b[2], b[3], b[4], b[5]);
  }

  last_ = p;
  return p;
}

// Check if coordinates are over the left or right on-screen button
TouchButton Touch::hitButton(int16_t x, int16_t y) {
  // Buttons are at the bottom of the screen
  if (y < (LCD_HEIGHT - BTN_BAR_HEIGHT)) return BTN_NONE;

  // Left button area
  int16_t dx_left = x - BTN_LEFT_X;
  int16_t dy_left = y - BTN_Y;
  if (dx_left * dx_left + dy_left * dy_left <= BTN_RADIUS * BTN_RADIUS) {
    return BTN_LEFT;
  }

  // Centre button area (confirm)
  int16_t dx_mid = x - BTN_MID_X;
  int16_t dy_mid = y - BTN_Y;
  if (dx_mid * dx_mid + dy_mid * dy_mid <= BTN_RADIUS * BTN_RADIUS) {
    return BTN_OK;
  }

  // Right button area
  int16_t dx_right = x - BTN_RIGHT_X;
  int16_t dy_right = y - BTN_Y;
  if (dx_right * dx_right + dy_right * dy_right <= BTN_RADIUS * BTN_RADIUS) {
    return BTN_RIGHT;
  }

  return BTN_NONE;
}
