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
  void openAt(const char *path);  // open on one picture (the web asks for it)
  void close() { open_ = false; }
  // Release the PSRAM buffer (the 368x448 preview): called by the host when the app
  // closes. Without this the gallery keeps 322 KB of PSRAM after the first visit.
  void release();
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
  bool fullScreen() const { return full_; }  // the photo is the whole glass (a double tap)
  void setFull(bool on) { full_ = on; drawn_ = false; }

 private:
  static const int MAXF = 64;
  // The preview: half of the view, an 80 KB RGB565 copy of the photo kept on the SD.
  static const int PVIEW_W = 184;
  static const int PVIEW_H = 224;

  void scan();
  bool load(int index);
  bool readPreview(const char *path);
  void writePreview(const char *path);
  void thumbPath(int index, char *out, int n) const;
  void clampPan();
  int fitScale();

  // The name/path tables (8.7 KB) live in PSRAM: the gallery is opened once in a while
  // and the internal DRAM is needed by the TLS handshake and by the BLE controller.
  char (*names_)[40] = nullptr;
  char (*paths_)[96] = nullptr;
  char fail_[24] = {0};  // why the photo could not be shown
  int count_ = 0;
  int index_ = 0;
  int imgW_ = 0, imgH_ = 0;
  int stride_ = 0;          // row pitch of buf_: PVIEW_W for a thumbnail, VIEW_W for a decode
  uint16_t *buf_ = nullptr;
  float zoom_ = 1.0f;
  float panX_ = 0.0f, panY_ = 0.0f;  // in screen pixels
  bool open_ = false;
  bool slide_ = false;
  bool loaded_ = false;
  bool failed_ = false;
  // A decode can take seconds: it must not run inside the HTTP handler that opens the
  // app (the web server timed out after 20 s). open()/next() only arm this flag and the
  // app loop does the work.
  bool loadPending_ = false;
  uint32_t lastAdvance_ = 0;
  bool dragging_ = false;
  bool full_ = false;           // full screen: no strips, no header, no bar
  float dragX_ = 0.0f, dragY_ = 0.0f;
  bool drawn_ = false;        // the page does not move: no redraw, no push
  int dIndex_ = -1, dCount_ = -1, dFailed_ = -1;
  bool dFull_ = false;
  float dZoom_ = -1.0f, dPanX_ = 0.0f, dPanY_ = 0.0f;
  uint32_t lastTap_ = 0;   // double tap: zoom
  float tapX_ = 0.0f, tapY_ = 0.0f;
  bool tapPending_ = false;  // a single tap waits: it may be the first of a pair
  uint32_t tapAt_ = 0;
};

#endif
