// The launcher: the only door to the applications of the robot.
//
// It is a declarative list over the host's registry (kApps in main.cpp): the order,
// the title, the icon and the visibility come from there, so adding an app is one row
// in the registry and nothing else. The drawing, the navigation and the hit-testing
// are all generic.
//
// The launcher never opens itself: the host calls open() after a long press on one
// of the physical buttons, or when a menu entry asks for it.
#ifndef UI_LAUNCHER_H
#define UI_LAUNCHER_H

#include <stdint.h>

#include "../app/AppId.h"
#include "../brain/Sensors.h"
#include "../core/Canvas.h"

class Launcher {
 public:
  // The launcher does not know the screens: the host decides what an id means.
  typedef void (*OpenFn)(AppId id);

  void begin(OpenFn onOpen) { onOpen_ = onOpen; }

  void open();
  void close() { open_ = false; }
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // Physical buttons: -1 = up, +1 = down. The list wraps at both ends.
  void move(int d);
  // Tap on the cursor, or the on-screen right button.
  void activate();

  int cursor() const { return cursor_; }

  // The labels changed (the language): repaint the list on the next frame.
  void invalidate() { drawn_ = false; }

 private:
  int visibleCount() const;
  int rowAt(float x, float y) const;  // visible row index under a point, -1 = none
  void ensureCursorVisible();

  OpenFn onOpen_ = nullptr;
  bool open_ = false;
  int cursor_ = 0;
  int scroll_ = 0;
  int hot_ = -1;
  uint32_t openedAt_ = 0;
  bool drawn_ = false;
  int dCursor_ = -1, dCount_ = -1, dHot_ = -1;
  uint32_t lastSwipeMs_ = 0;
};

#endif