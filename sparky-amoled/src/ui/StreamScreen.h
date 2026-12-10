// The camera page: the streams saved in /streams.json ([{name, url, user, pass}]).
// Selecting one opens it full screen; a touch or a button stops it and brings the list
// back. The decoding happens in CameraStream's task, so this class only lists and blits.
#ifndef UI_STREAMSCREEN_H
#define UI_STREAMSCREEN_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"
#include "../ui/Settings.h"

class StreamScreen {
 public:
  void begin();
  void open();
  void invalidate() { drawn_ = false; }
  void close();
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  void select(int i);
  void move(int d);
  void play();
  void stopPlay();
  bool playing() const { return playing_; }

 private:
  int rowAt(float y);

  // The camera list (/streams.json) in PSRAM: loaded when the page opens, freed when it
  // closes. A page nobody is looking at keeps no list in RAM.
  StreamStore *streams_ = nullptr;
  bool open_ = false;
  bool drawn_ = false;
  bool playing_ = false;
  bool touchStarted_ = false;  // stream was started by a touch/button: ignore the release
  int cursor_ = 0;
  int scroll_ = 0;  // first visible row (for lists with more than 6 streams)
  uint32_t dFrames_ = 0;
  uint32_t playAt_ = 0;
  uint32_t lastSwipeMs_ = 0;
  bool dErr_ = false;
  char dStatus_[24] = {0};
};

extern StreamScreen streamScreen;

#endif
