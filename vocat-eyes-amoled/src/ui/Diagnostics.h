// "Verifica globale": one screen that answers "is everything working?".
//
// Every line is a real value read from the hardware at that moment; nothing is
// invented and a missing sensor is shown as "no", not as a fake number.
// The list is cursor-driven like every other page: swipe moves one row.
#ifndef UI_DIAGNOSTICS_H
#define UI_DIAGNOSTICS_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

class Codec;
class AudioIo;
class GeminiLive;

class DiagnosticsScreen {
 public:
  // Everything the screen is allowed to read. The host fills this once at start.
  struct Sources {
    const SensorState *sensors = nullptr;
    Codec *codec = nullptr;
    AudioIo *audio = nullptr;
    GeminiLive *gemini = nullptr;
    bool displayOk = false;
    bool sdMounted = false;
    uint32_t sdMb = 0;
    bool fsMounted = false;
    uint32_t fsKb = 0;
    uint32_t bootMs = 0;
  };

  void begin(const Sources &src) { src_ = src; }
  void open();
  void close() { open_ = false; }
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  void move(int d);
  void activate() { /* every row is read-only: nothing to activate */ }

  int cursor() const { return cursor_; }

 private:
  static const int MAX_CHECKS = 16;

  struct Check {
    const char *label;
    char value[20];
    Rgb color;
  };

  void rebuild(uint32_t nowMs);
  int rowAt(float y) const;
  void ensureCursorVisible();

  Sources src_;
  Check checks_[MAX_CHECKS];
  int count_ = 0;
  int cursor_ = 0;
  int scroll_ = 0;
  bool open_ = false;
  bool touchSeen_ = false;
  uint32_t lastBuildMs_ = 0;
  int dSecond_ = -1;
  uint32_t lastSwipeMs_ = 0;
};

#endif