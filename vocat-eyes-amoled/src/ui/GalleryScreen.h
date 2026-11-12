// Photo gallery: the JPEGs of the SD card, one by one.
//
// Front buttons: previous / slideshow (centre) / next. The physical side buttons
// zoom in and out; the finger drags the picture around when it is zoomed.
#ifndef UI_GALLERYSCREEN_H
#define UI_GALLERYSCREEN_H

#include <stdint.h>

#include "../brain/Sensors.h"
#include "../core/Canvas.h"

class GalleryScreen {
 public:
  void begin();
  void open();
  void close() { open_ = false; }
  bool active() const { return open_; }

  void update(const SensorState &s, uint32_t nowMs);
  void draw(Canvas &c, uint32_t nowMs);

  // Front buttons.
  void prev();
  void next();
  void toggle();  // slideshow on/off
  void zoomBy(int step);

  int cursor() const { return index_; }
  int count() const { return count_; }
  bool slideshow() const { return slide_; }

 private:
  static const int MAXF = 64;

  void scan();
  bool load(int index);
  void clampPan();
  int fitScale();

  char names_[MAXF][40];
  char paths_[MAXF][96];
  int count_ = 0;
  int index_ = 0;
  int imgW_ = 0, imgH_ = 0;
  uint16_t *buf_ = nullptr;
  float zoom_ = 1.0f;
  float panX_ = 0.0f, panY_ = 0.0f;  // in screen pixels
  bool open_ = false;
  bool slide_ = false;
  bool loaded_ = false;
  bool failed_ = false;
  uint32_t lastAdvance_ = 0;
  bool dragging_ = false;
  float dragX_ = 0.0f, dragY_ = 0.0f;
  uint32_t lastTap_ = 0;   // double tap: zoom
  float tapX_ = 0.0f, tapY_ = 0.0f;
};

#endif