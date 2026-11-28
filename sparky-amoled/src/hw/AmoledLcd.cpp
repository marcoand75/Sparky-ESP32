#include "AmoledLcd.h"
#include <PNGdec.h>

#include <Arduino.h>

#include "../../Config.h"

#ifdef EMULATOR
// ---- Windows: the "panel" is memory that the emulator window shows ------------------
#include "EmuHw.h"

bool AmoledLcd::begin() {
  first_ = true;
  return true;
}

void AmoledLcd::setBacklight(uint8_t level) {
  level_ = level;
  emuHw.backlight = level;
}

uint32_t AmoledLcd::push(const Canvas &c) {
  const uint16_t *px = c.pixels();
  if (!px) return 0;
  uint32_t bytes = 0;
  for (int ty = 0; ty < TILES_H; ty++) {
    uint16_t m = first_ ? 0xFFFF : c.changedTiles(ty);
    for (int tx = 0; tx < TILES_W; tx++) {
      if (!(m & (1u << tx))) continue;
      // The last tile of a row and of a column is only half full.
      int x0 = tx * TILE_PX, x1 = x0 + TILE_PX - 1;
      if (x1 > SCREEN_W - 1) x1 = SCREEN_W - 1;
      int y0 = ty * TILE_PX, y1 = y0 + TILE_PX - 1;
      if (y1 > SCREEN_H - 1) y1 = SCREEN_H - 1;
      for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) emuHw.lcd[y * SCREEN_W + x] = px[y * SCREEN_W + x];
      bytes += (uint32_t)(x1 - x0 + 1) * (uint32_t)(y1 - y0 + 1) * 2;
    }
  }
  first_ = false;
  emuHw.spiBytes += bytes;
  emuHw.lcdUpdates++;
  return bytes;
}

bool AmoledLcd::drawJpg(const uint8_t *, size_t) { return false; }
bool AmoledLcd::decodeThumb(const uint8_t *, size_t, uint16_t *, int, int, int *, int *) { return false; }

// The panel of the PC is a memory buffer: "power off" only stops the drawing (the
// window keeps showing the last frame), which is enough for the sleep cycle.
void AmoledLcd::setPanelPower(bool on) { panelOn_ = on; }

// The photo decoder of the robot (JPEGDEC + PNGdec) is not compiled on the PC:
// the gallery therefore shows its placeholders. Everything else of the screen works.
bool AmoledLcd::decodeFile(const char *, uint16_t *, int, int, int *, int *) { return false; }

#else
// ---- The robot: Arduino_GFX drives the CO5300 through the QSPI bus -------------------
#include <Arduino_GFX_Library.h>
#include <SD_MMC.h>

namespace {
Arduino_DataBus *bus = nullptr;
Arduino_CO5300 *gfx = nullptr;
}  // namespace

// CO5300 initialization sequence handled by Arduino_CO5300::tftInit()

bool AmoledLcd::begin() {
  // Power on sequence for the display (via PMU or direct GPIO if available)
  // The AXP2101 PMU controls the display power rails
  delay(50);

  // Initialize QSPI bus for CO5300
  bus = new Arduino_ESP32QSPI(PIN_LCD_CS, PIN_LCD_SCLK,
                               PIN_LCD_SDIO0, PIN_LCD_SDIO1,
                               PIN_LCD_SDIO2, PIN_LCD_SDIO3);

  // Create CO5300 display driver
  // Arduino_CO5300(bus, RST, rotation, width, height, col_offset1, row_offset1, col_offset2, row_offset2)
  gfx = new Arduino_CO5300(bus, GFX_NOT_DEFINED, LCD_ROTATION,
                            LCD_WIDTH, LCD_HEIGHT, 0, 0, 0, 0);

  if (!gfx->begin(LCD_QSPI_HZ)) {
    Serial.println("CO5300 begin failed");
    return false;
  }

  gfx->fillScreen(0x0000);

  // Set up backlight PWM (if available via PMU or direct pin)
  // Note: Backlight is controlled by AXP2101 PMU on this board
  // For now, we'll use a placeholder - actual brightness control via PMU
  level_ = BACKLIGHT_MAX;
  first_ = true;
  return true;
}

void AmoledLcd::setBacklight(uint8_t level) {
  level_ = level;
  if (gfx) {
    // Use Arduino_GFX's setBrightness method
    gfx->setBrightness(level);
  }
}

// Display OFF + sleep in: the panel stops scanning and drawing (a real current drop;
// brightness 0 alone keeps it refreshing). Display ON brings it back; the frame that
// was in the panel's RAM is gone, so every tile is pushed again on the next push().
void AmoledLcd::setPanelPower(bool on) {
  if (!gfx || on == panelOn_) return;
  panelOn_ = on;
  if (on) {
    gfx->displayOn();
    gfx->setBrightness(level_);  // the sleep cycle may have dropped the brightness
    first_ = true;
  } else {
    gfx->displayOff();
  }
}

uint32_t AmoledLcd::push(const Canvas &c) {
  const uint16_t *src = c.pixels();
  if (!src || !bus || !panelOn_) return 0;  // asleep: the panel is not drawing
  uint16_t *px = const_cast<uint16_t *>(src);

  // Which rows must go on the glass?
  // The tile grid covers TILES_H*TILE_PX rows (432 of 448); the rows below it
  // belong to no tile, so they are refreshed every frame.
  bool dirty[SCREEN_H];
  for (int y = 0; y < SCREEN_H; y++) dirty[y] = false;
  for (int ty = 0; ty < TILES_H; ty++) {
    uint16_t m = first_ ? 0xFFFF : c.changedTiles(ty);
    if (!m) continue;
    int y0 = ty * TILE_PX;
    int y1 = y0 + TILE_PX - 1;
    if (y1 > SCREEN_H - 1) y1 = SCREEN_H - 1;
    for (int y = y0; y <= y1; y++) dirty[y] = true;
  }
  for (int y = TILES_H * TILE_PX; y < SCREEN_H; y++) dirty[y] = true;

  // Send the dirty rows as full width bands. The source of a band is
  // contiguous in the framebuffer, so it can go out in one DMA burst: no
  // pixel is ever fetched from the wrong row (that is what used to shear the
  // picture into stair steps) and the whole band lands in one go, so the
  // panel never shows a half written frame.
  uint32_t bytes = 0;
  int y = 0;
  while (y < SCREEN_H) {
    if (!dirty[y]) {
      y++;
      continue;
    }
    int y0 = y;
    while (y < SCREEN_H && dirty[y]) y++;
    int y1 = y - 1;
    uint32_t pixels = (uint32_t)(y1 - y0 + 1) * SCREEN_W;

    bus->writeC8D16D16(0x2A, LCD_X_GAP, LCD_X_GAP + SCREEN_W - 1);  // column range
    bus->writeC8D16D16(0x2B, y0, y1);                              // row range
    bus->writeCommand(0x2C);                                      // RAMWR
    bus->writePixels(px + (size_t)y0 * SCREEN_W, pixels);          // big endian RGB565
    bytes += pixels * 2;
  }

  first_ = false;
  return bytes;
}

// Push a whole frame that is not in the Canvas: the video stream decodes into its own
// PSRAM buffer and the glass is the video (no tile diff, no composition). The
// panel is written in bands, exactly like push(): one DMA burst per band.
uint32_t AmoledLcd::pushStream(const uint16_t *pixels, int w, int h) {
  if (!bus || !pixels || !panelOn_ || w <= 0 || h <= 0) return 0;
  if (w > SCREEN_W) w = SCREEN_W;
  if (h > SCREEN_H) h = SCREEN_H;
  uint32_t bytes = 0;
  int y = 0;
  while (y < h) {
    int y1 = y + 31;
    if (y1 >= h) y1 = h - 1;
    uint32_t count = (uint32_t)(y1 - y + 1) * SCREEN_W;
    bus->writeC8D16D16(0x2A, LCD_X_GAP, LCD_X_GAP + SCREEN_W - 1);
    bus->writeC8D16D16(0x2B, y, y1);
    bus->writeCommand(0x2C);
    bus->writePixels(const_cast<uint16_t *>(pixels + (size_t)y * SCREEN_W), count);
    bytes += count * 2;
    y = y1 + 1;
    yield();
  }
  return bytes;
}

// ---- JPEG cover (MP3 album art) ------------------------------------------------------
#include <JPEGDEC.h>
static JPEGDEC *jpegDec = nullptr;

// ---- PNG (PNGdec): the same thumbnail, decoded a line at a time ---------------
PNG *gPng = nullptr;      // on the heap: the object is ~10 KB
uint16_t gPngLine[1024];
struct PngCtx {
  uint16_t *dst;
  int dstW, dstH, outW, outH, offX, offY, imgH;
};

int pngDrawLine(PNGDRAW *d) {
  PngCtx *c = (PngCtx *)d->pUser;
  if (!c || d->iWidth <= 0 || d->iWidth > 2048) return 0;
  gPng->getLineAsRGB565(d, gPngLine, 0, 0);
  int dy = (int)((int64_t)d->y * c->outH / c->imgH);
  if (dy < 0) dy = 0;
  if (dy >= c->outH) return 1;
  for (int x = 0; x < d->iWidth; x++) {
    int dx = (int)((int64_t)x * c->outW / d->iWidth);
    if (dx < 0 || dx >= c->outW) continue;
    c->dst[(size_t)(c->offY + dy) * c->dstW + c->offX + dx] = gPngLine[x];
  }
  return 1;
}

bool decodePng(const uint8_t *data, size_t len, uint16_t *dst, int dstW, int dstH, int *imgW, int *imgH) {
  if (!gPng) {
    gPng = new PNG();
    if (!gPng) return false;
  }
  if (gPng->openRAM((uint8_t *)data, (int)len, pngDrawLine) != PNG_SUCCESS) return false;
  int iw = gPng->getWidth(), ih = gPng->getHeight();
  if (iw <= 0 || ih <= 0) {
    gPng->close();
    return false;
  }
  float sc = (float)dstW / (float)iw;
  float sc2 = (float)dstH / (float)ih;
  if (sc2 < sc) sc = sc2;
  int outW = (int)((float)iw * sc);
  int outH = (int)((float)ih * sc);
  if (outW < 1) outW = 1;
  if (outH < 1) outH = 1;
  memset(dst, 0, (size_t)dstW * (size_t)dstH * 2);
  PngCtx c = {dst, dstW, dstH, outW, outH, (dstW - outW) / 2, (dstH - outH) / 2, ih};
  int rc = gPng->decode(&c, 0);
  gPng->close();
  if (rc != PNG_SUCCESS) return false;
  if (imgW) *imgW = outW;
  if (imgH) *imgH = outH;
  return true;
}
static uint16_t *jpgFrame = nullptr;
static int jpgOffX = 0, jpgOffY = 0;

static int jpegDraw(JPEGDRAW *pDraw) {
  if (!jpgFrame) return 0;
  // pDraw->x/y are already absolute: JPEGDEC sets them from iXOffset/iYOffset passed to
  // decode(). Adding jpgOffX/jpgOffY here shifted every photo by its own letterbox
  // offset (a 2560x1440 shot moved 24 px right and 134 px down), so most of the frame
  // stayed black and only a slice near the bottom showed.
  for (int j = 0; j < pDraw->iHeight; j++) {
    int yy = pDraw->y + j;
    if (yy < 0 || yy >= SCREEN_H) continue;
    for (int i = 0; i < pDraw->iWidth; i++) {
      int xx = pDraw->x + i;
      if (xx < 0 || xx >= SCREEN_W) continue;
      jpgFrame[yy * SCREEN_W + xx] = pDraw->pPixels[j * pDraw->iWidth + i];
    }
  }
  // A big photo is thousands of blocks: without a yield the decode freezes the
  // audio and the network for the whole time. One every 16 blocks is invisible.
  static int blk = 0;
  if (++blk >= 16) {
    blk = 0;
    yield();
  }
  return 1;
}

bool AmoledLcd::drawJpg(const uint8_t *data, size_t len) {
  if (!bus || !panelOn_ || !data || !len) return false;
  if (!jpegDec) jpegDec = new JPEGDEC();
  if (!jpgFrame) jpgFrame = (uint16_t *)ps_malloc((size_t)SCREEN_W * SCREEN_H * 2);
  if (!jpgFrame) return false;
  memset(jpgFrame, 0, (size_t)SCREEN_W * SCREEN_H * 2);
  if (!jpegDec->openRAM((uint8_t *)data, (int)len, jpegDraw)) return false;
  int w = jpegDec->getWidth(), h = jpegDec->getHeight();
  int scale = 0;  // 0 = none
  if (w > SCREEN_W || h > SCREEN_H) {
    if (w / 2 <= SCREEN_W && h / 2 <= SCREEN_H) scale = JPEG_SCALE_HALF;
    else if (w / 4 <= SCREEN_W && h / 4 <= SCREEN_H) scale = JPEG_SCALE_QUARTER;
    else scale = JPEG_SCALE_EIGHTH;
  }
  int div = scale ? scale : 1;
  jpgOffX = (SCREEN_W - w / div) / 2;
  jpgOffY = (SCREEN_H - h / div) / 2;
  bool ok = jpegDec->decode(jpgOffX, jpgOffY, scale);
  jpegDec->close();
  if (!ok) return false;
  bus->writeC8D16D16(0x2A, LCD_X_GAP, LCD_X_GAP + SCREEN_W - 1);
  bus->writeC8D16D16(0x2B, 0, SCREEN_H - 1);
  bus->writeCommand(0x2C);
  bus->writePixels(jpgFrame, (size_t)SCREEN_W * SCREEN_H);
  return true;
}

// Decode the album art small enough to sit in a corner of a page. The decode is
// the expensive part (tens of ms for a large cover), so the caller caches the
// result and only asks again when the track changes.
static bool decodeAndFit(uint16_t *dst, int dstW, int dstH, int *imgW, int *imgH);

bool AmoledLcd::decodeThumb(const uint8_t *data, size_t len, uint16_t *dst, int dstW, int dstH, int *imgW,
                            int *imgH) {
  if (!data || !len || !dst || dstW <= 0 || dstH <= 0) return false;
  // PNG first (magic 89 50 4E 47), everything else goes to the JPEG decoder.
  if (len >= 8 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G')
    return decodePng(data, len, dst, dstW, dstH, imgW, imgH);
  if (!jpegDec) jpegDec = new JPEGDEC();
  if (!jpgFrame) {
    jpgFrame = (uint16_t *)ps_malloc((size_t)SCREEN_W * SCREEN_H * 2);
    if (!jpgFrame) return false;
  }
  memset(jpgFrame, 0, (size_t)SCREEN_W * SCREEN_H * 2);
  if (!jpegDec->openRAM((uint8_t *)data, (int)len, jpegDraw)) return false;
  return decodeAndFit(dst, dstW, dstH, imgW, imgH);
}

// ---- the file path: no whole-JPEG buffer, so a 20 MB photo decodes too --------
// JPEGDEC reads and seeks in blocks: the SD gives them, the audio decoder keeps its
// turn between one block and the next, and the glass does not freeze.
static File jpgFile;
static uint32_t jpgMark = 0;

static void *jpegOpenCb(const char *name, int32_t *size) {
  jpgFile = SD_MMC.open(name);
  if (!jpgFile) return nullptr;
  *size = (int32_t)jpgFile.size();
  jpgMark = millis();
  return &jpgFile;
}

static void jpegCloseCb(void *h) {
  (void)h;
  if (jpgFile) jpgFile.close();
}

static int32_t jpegReadCb(JPEGFILE *p, uint8_t *buf, int32_t len) {
  (void)p;
  if (!jpgFile) return 0;
  int32_t n = (int32_t)jpgFile.read(buf, len);
  if ((uint32_t)(millis() - jpgMark) >= 8) {
    jpgMark = millis();
    yield();
  }
  return n;
}

static int32_t jpegSeekCb(JPEGFILE *p, int32_t pos) {
  (void)p;
  if (!jpgFile) return -1;
  return jpgFile.seek(pos) ? pos : -1;
}

bool AmoledLcd::decodeFile(const char *path, uint16_t *dst, int dstW, int dstH, int *imgW, int *imgH) {
  if (!path || !*path || !dst || dstW <= 0 || dstH <= 0) return false;
  if (!jpegDec) jpegDec = new JPEGDEC();
  if (!jpgFrame) {
    jpgFrame = (uint16_t *)ps_malloc((size_t)SCREEN_W * SCREEN_H * 2);
    if (!jpgFrame) return false;
  }
  memset(jpgFrame, 0, (size_t)SCREEN_W * SCREEN_H * 2);
  if (!jpegDec->open(path, jpegOpenCb, jpegCloseCb, jpegReadCb, jpegSeekCb, jpegDraw)) {
    if (jpgFile) jpgFile.close();
    return false;
  }
  return decodeAndFit(dst, dstW, dstH, imgW, imgH);
}
static bool decodeAndFit(uint16_t *dst, int dstW, int dstH, int *imgW, int *imgH) {
  int w = jpegDec->getWidth(), h = jpegDec->getHeight();
  int scale = 0;  // 0 = no downscale
  if (w > SCREEN_W || h > SCREEN_H) {
    if (w / 2 <= SCREEN_W && h / 2 <= SCREEN_H) scale = JPEG_SCALE_HALF;
    else if (w / 4 <= SCREEN_W && h / 4 <= SCREEN_H) scale = JPEG_SCALE_QUARTER;
    else scale = JPEG_SCALE_EIGHTH;
  }
  int div = scale ? scale : 1;
  int dw = w / div, dh = h / div;
  jpgOffX = (SCREEN_W - dw) / 2;
  jpgOffY = (SCREEN_H - dh) / 2;
  bool ok = jpegDec->decode(jpgOffX, jpgOffY, scale);
  jpegDec->close();
  if (!ok) return false;
  // Fit (contain): the aspect ratio of the picture is kept, letterboxed with black.
  float sc = (float)dstW / (float)dw;
  float sc2 = (float)dstH / (float)dh;
  if (sc2 < sc) sc = sc2;
  int outW = (int)((float)dw * sc);
  int outH = (int)((float)dh * sc);
  if (outW < 1) outW = 1;
  if (outH < 1) outH = 1;
  int offX = (dstW - outW) / 2;
  int offY = (dstH - outH) / 2;
  memset(dst, 0, (size_t)dstW * (size_t)dstH * 2);
  // Nearest neighbour: the destination is small, so a slow resampling costs more
  // than it gives.
  for (int j = 0; j < outH; j++) {
    int sy = jpgOffY + (int)((int64_t)j * dh / outH);
    if (sy < 0) sy = 0;
    if (sy >= SCREEN_H) sy = SCREEN_H - 1;
    for (int i = 0; i < outW; i++) {
      int sx = jpgOffX + (int)((int64_t)i * dw / outW);
      if (sx < 0) sx = 0;
      if (sx >= SCREEN_W) sx = SCREEN_W - 1;
      dst[(offY + j) * dstW + (offX + i)] = jpgFrame[sy * SCREEN_W + sx];
    }
  }
  if (imgW) *imgW = outW;
  if (imgH) *imgH = outH;
  return true;
}
#endif
