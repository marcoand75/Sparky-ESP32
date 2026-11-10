#include "Touch.h"

#include <Arduino.h>
#include <Wire.h>

#include "../../Config.h"
#include "../core/Canvas.h"

void Touch::begin() {
  pinMode(PIN_TOUCH_INT, INPUT_PULLUP);
  // Initialize CST820 - reset sequence
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0xFE);  // Reset register
  Wire.write(0xFF);  // Reset value
  Wire.endTransmission();
  delay(10);
}

TouchPoint Touch::read() {
  TouchPoint p;
  Wire.beginTransmission(TOUCH_ADDR);
  Wire.write(0x00);  // Start reading from register 0x00
  if (Wire.endTransmission(false) != 0) {
    misses_++;
    if (misses_ > 2) last_.down = false;
    return last_.down ? last_ : p;
  }

  // CST820 returns: status (1 byte), x_high (1 byte), x_low (1 byte), y_high (1 byte), y_low (1 byte)
  // Total 5 bytes for single touch point
  uint8_t b[5] = {0, 0, 0, 0, 0};
  if (Wire.requestFrom(TOUCH_ADDR, (uint8_t)5) == 5) {
    for (int i = 0; i < 5; i++) b[i] = (uint8_t)Wire.read();
    misses_ = 0;

    // Check touch status (bit 7 of first byte = touch detected)
    if (b[0] & 0x80) {
      p.down = true;
      // X: 12 bits (b[1] high 4 bits + b[2])
      p.x = (int16_t)(((b[1] & 0x0F) << 8) | b[2]);
      // Y: 12 bits (b[3] high 4 bits + b[4])
      p.y = (int16_t)(((b[3] & 0x0F) << 8) | b[4]);

      // Apply rotation if needed
#if LCD_ROTATION == 2
      p.x = (int16_t)(SCREEN_W - 1 - p.x);
      p.y = (int16_t)(SCREEN_H - 1 - p.y);
#elif LCD_ROTATION == 1
      { int16_t t = p.x; p.x = (int16_t)(SCREEN_W - 1 - p.y); p.y = t; }
#elif LCD_ROTATION == 3
      { int16_t t = p.x; p.x = p.y; p.y = (int16_t)(SCREEN_H - 1 - t); }
#endif

      // Clamp to screen bounds
      if (p.x < 0) p.x = 0;
      if (p.y < 0) p.y = 0;
      if (p.x >= SCREEN_W) p.x = SCREEN_W - 1;
      if (p.y >= SCREEN_H) p.y = SCREEN_H - 1;
    }
    last_ = p;
    return p;
  }
  return last_;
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

  // Right button area
  int16_t dx_right = x - BTN_RIGHT_X;
  int16_t dy_right = y - BTN_Y;
  if (dx_right * dx_right + dy_right * dy_right <= BTN_RADIUS * BTN_RADIUS) {
    return BTN_RIGHT;
  }

  return BTN_NONE;
}