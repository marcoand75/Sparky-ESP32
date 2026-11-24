// Touch controller (CST820 / CST816S) on I2C 0x15, INT on GPIO21.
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
  BTN_NONE  = 0,
  BTN_LEFT  = 1,   // Left button: previous / move up
  BTN_OK    = 2,   // Centre button: confirm / select / play-pause
  BTN_RIGHT = 3,   // Right button: next / move down
};

class Touch {
 public:
  void begin();
  TouchPoint read();
  // Check if a touch point is over one of the three on-screen buttons
  static TouchButton hitButton(int16_t x, int16_t y);

 private:
  TouchPoint last_;
  uint8_t misses_ = 0;
  bool cst816s_ = false;  // true = CST816S register map, false = CST820
  uint8_t reported_ = 0;  // how many touch events were printed (diagnostics)
  uint8_t releases_ = 0;  // how many releases were printed (diagnostics)
  uint8_t zeroFrames_ = 0;  // consecutive readings with no finger on the glass
  uint32_t zeroSinceMs_ = 0;  // when the empty readings began (a stuck INT is a release too)

  // A controller that stops producing new reports keeps returning the same six
  // bytes. Keep that raw report (not just x/y) so a new press can be distinguished
  // from the frozen one even at the same coordinates.
  uint8_t lastRaw_[6] = {};
  bool rawValid_ = false;
  uint32_t rawSinceMs_ = 0;
  bool frozenLock_ = false;
  uint8_t frozenRaw_[6] = {};
};

#endif
