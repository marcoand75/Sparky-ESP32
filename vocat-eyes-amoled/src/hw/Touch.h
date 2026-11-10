// CST820 capacitive touch (I2C 0x15, INT on GPIO21).
// Supports on-screen touch buttons at the bottom of the screen.
#ifndef HW_TOUCH_H
#define HW_TOUCH_H

#include <stdint.h>

struct TouchPoint {
  bool down = false;
  int16_t x = 0, y = 0;  // pixels, 0..SCREEN_W-1 / 0..SCREEN_H-1
};

// On-screen button identifiers
enum TouchButton : uint8_t {
  BTN_NONE = 0,
  BTN_LEFT  = 1,   // Left button (e.g., Back/Menu)
  BTN_RIGHT = 2,   // Right button (e.g., Action/Select)
};

class Touch {
 public:
  void begin();
  TouchPoint read();
  // Check if a touch point is over the left or right on-screen button
  static TouchButton hitButton(int16_t x, int16_t y);

 private:
  TouchPoint last_;
  uint8_t misses_ = 0;
};

#endif