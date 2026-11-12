// The launcher: the only door to the applications of the robot.
//
// It is a declarative list. The entries live in one table (Launcher.cpp); to add an
// app you add one line there (id, title, icon, visibility) and nothing else: the
// order, the drawing, the navigation and the hit-testing are all generic.
//
// The launcher never opens itself: the host calls open() after a long press on one
// of the physical buttons, or when a menu entry asks for it.
#ifndef UI_LAUNCHER_H
#define UI_LAUNCHER_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

class Launcher {
 public:
  // What an entry can open. New screens add a value here and a row in the registry.
  enum AppId : uint8_t { APP_INFO = 0, APP_SETTINGS, APP_ASSISTANT, APP_MUSIC, APP_GALLERY, APP_DIAGNOSTICS };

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

  // ---- declarative registry ---------------------------------------------------------
  struct Entry {
    AppId id;
    const char *title;
    uint8_t icon;
    bool visible;
  };
  // Pointer to the static table; `count` receives how many rows it holds.
  static const Entry *entries(int &count);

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
  int dCursor_ = -1, dCount_ = -1;
  uint32_t lastSwipeMs_ = 0;
};

#endif