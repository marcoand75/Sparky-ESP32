// The 368x448 AMOLED display (CO5300 over QSPI): pushes changed tiles of the Canvas.
// On Windows it writes the emulator's panel memory.
#ifndef HW_AMOLED_LCD_H
#define HW_AMOLED_LCD_H

#include <stdint.h>
#include <stddef.h>

#include "../core/Canvas.h"

class AmoledLcd {
 public:
  bool begin();
  // Sends the tiles that changed since the last push. Returns the bytes sent.
  uint32_t push(const Canvas &c);
  // Pushes a whole frame that is not in the Canvas (the video stream): the panel is
  // the frame, written in bands. `pixels` is w*h RGB565 with stride w (w <= 368).
  uint32_t pushStream(const uint16_t *pixels, int w, int h);
  void setBacklight(uint8_t level);
  uint8_t backlight() const { return level_; }
  // The panel itself: display OFF + sleep in (the AMOLED stops scanning: this is the
  // real saving, brightness 0 still keeps the panel running). display ON wakes it and
  // forces the next push() to redraw every tile.
  void setPanelPower(bool on);
  bool panelOn() const { return panelOn_; }
  int width() const { return SCREEN_W; }
  int height() const { return SCREEN_H; }
  // Draw a JPEG (e.g. an MP3 cover) full-screen from a RAM buffer.
  bool drawJpg(const uint8_t *data, size_t len);
  // Decode a JPEG down to a small RGB565 block (an album cover thumbnail).
  // Static: the decoder and its scratch buffer are shared by the whole firmware.
  // `imgW/imgH` (optional) receive the size the picture occupies inside dst.
  static bool decodeThumb(const uint8_t *data, size_t len, uint16_t *dst, int dstW, int dstH, int *imgW = nullptr,
                          int *imgH = nullptr);
  // The same, straight from the SD: no whole-JPEG buffer, so a 20 MB photo
  // decodes too (the decoder reads and seeks in blocks).
  static bool decodeFile(const char *path, uint16_t *dst, int dstW, int dstH, int *imgW = nullptr,
                         int *imgH = nullptr);
  // Force the next push() to refresh every tile (clear a drawn cover).
  void invalidate() { first_ = true; }

 private:
  bool first_ = true;
  uint8_t level_ = 0;
  bool panelOn_ = true;
};

#endif