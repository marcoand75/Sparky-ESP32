#include "GalleryScreen.h"

#include <Arduino.h>
#include <SD_MMC.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../Config.h"
#include "../hw/AmoledLcd.h"
#include "UiKit.h"
#include "UiTheme.h"

#ifndef EMULATOR
#include <esp_heap_caps.h>
#endif

namespace {

// The photo is always full screen: the whole panel, 368x448. The header and the
// button bar are drawn over it on a dark strip, so nothing is wasted.
const int VIEW_W = 368;
const int VIEW_H = 448;
const float VIEW_TOP_FU = Canvas::fromPxY(0);          // -44.9, the top of the panel
const float VIEW_H_FU = VIEW_H / FU_PX;                // 155.8, the whole glass
const float ZOOM_LEVELS[] = {1.0f, 2.0f, 3.0f, 4.0f};
const int ZOOM_N = 4;

bool isPhoto(const char *n) {
  size_t len = strlen(n);
  if (len < 4) return false;
  char a = n[len - 4] | 0x20, b = n[len - 3] | 0x20, c = n[len - 2] | 0x20, d = n[len - 1] | 0x20;
  if (a == '.' && b == 'j' && c == 'p' && (d == 'g' || d == 'e')) return true;
  if (len >= 5) {
    char e = n[len - 5] | 0x20;
    if (e == '.' && n[len - 4] == 'p' && n[len - 3] == 'n' && n[len - 2] == 'g') return true;
  }
  return false;
}

// A table that belongs to the gallery: PSRAM first, internal RAM only if PSRAM is full.
void *allocTable(size_t bytes) {
#ifndef EMULATOR
  void *p = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
  if (p) return p;
#endif
  return malloc(bytes);
}

}  // namespace

void GalleryScreen::begin() {
  // No scan here: walking the SD at boot costs hundreds of milliseconds on the one-bit
  // bus and is not needed to show the face. open() scans on the first visit (it checks
  // count_ == 0), so the gallery is ready when the user asks for it.
  // The tables are allocated here (in PSRAM): 8.7 KB of internal DRAM is too much to
  // keep for a list that is read only when the gallery is open.
  if (!names_) names_ = (char (*)[40])allocTable(sizeof(char) * MAXF * 40);
  if (!paths_) paths_ = (char (*)[96])allocTable(sizeof(char) * MAXF * 96);
}

void GalleryScreen::release() {
  if (buf_) {
    free(buf_);
    buf_ = nullptr;
  }
  loaded_ = false;
  imgW_ = imgH_ = 0;
  stride_ = 0;
  loadPending_ = false;
  // The draw cache too: the next open() reloads the same photo (index_ and count_ are
  // unchanged), and with a stale drawn_ the page would be considered "already drawn"
  // and the glass would keep showing whatever was there before the app.
  drawn_ = false;
  dIndex_ = dCount_ = dFailed_ = -1;
  dZoom_ = 0.0f;
  dPanX_ = dPanY_ = 0.0f;
  tapPending_ = false;
  dragging_ = false;
}

void GalleryScreen::scan() {
  if (!names_ || !paths_) begin();  // the tables are normally allocated at boot
  count_ = 0;
  // Only the photo folders: scanning the root would walk the whole music library
  // and the SD keeps a limited number of open file descriptors.
  const char *dirs[5] = {"/sparky/photos", "/sparky", "/photos", "/DCIM", "/Pictures"};
  for (int d = 0; d < 5 && count_ < MAXF; d++) {
    File dir = SD_MMC.open(dirs[d]);
    if (!dir) continue;
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      if (f.isDirectory()) continue;
      String n = f.name();
      int cut = n.lastIndexOf('/');
      if (cut >= 0) n = n.substring(cut + 1);
      if (!isPhoto(n.c_str())) continue;
      snprintf(names_[count_], sizeof(names_[count_]), "%s", n.c_str());
      snprintf(paths_[count_], sizeof(paths_[count_]), "%s%s%s", dirs[d], strcmp(dirs[d], "/") ? "/" : "",
               n.c_str());
      count_++;
      if (count_ >= MAXF) break;
    }
    dir.close();
    if (count_) break;  // the canonical folder wins
  }
}

void GalleryScreen::open() {
  if (count_ == 0) scan();
  open_ = true;
  if (index_ >= count_) index_ = 0;
  slide_ = false;
  loaded_ = false;
  drawn_ = false;
  loadPending_ = true;  // the loop decodes it, not the web handler
  lastAdvance_ = millis();
}

// A decoded photo costs a full JPEG read (up to 8 MB on a one-bit bus, seconds)
// and a decode. The preview is what the glass shows: a small RGB565 copy written
// next to the photo the first time, so the next visits are a 80 KB read.
bool GalleryScreen::readPreview(const char *path) {
  File f = SD_MMC.open(path);
  if (!f) return false;
  uint8_t hdr[8];
  // "VTH3": VTH2 files were written while the decoder double-offset the picture, so
  // they hold a black frame with a band of noise near the bottom. The version bump
  // makes the app ignore them and decode the photo again.
  bool ok = f.read(hdr, 8) == 8 && !memcmp(hdr, "VTH3", 4);
  int w = ok ? (hdr[4] | (hdr[5] << 8)) : 0;
  int h = ok ? (hdr[6] | (hdr[7] << 8)) : 0;
  if (!ok || w != PVIEW_W || h != PVIEW_H) {
    f.close();
    return false;
  }
  size_t need = (size_t)PVIEW_W * PVIEW_H * 2;
  uint8_t *dst = (uint8_t *)buf_;
  size_t rd = 0;
  uint32_t mark = millis();
  while (rd < need) {
    size_t want = need - rd;
    if (want > 8192) want = 8192;
    size_t n = f.read(dst + rd, want);
    if (!n) break;
    rd += n;
    if ((uint32_t)(millis() - mark) >= 6) {
      mark = millis();
      yield();
    }
  }
  f.close();
  if (rd != need) return false;
  imgW_ = PVIEW_W;
  imgH_ = PVIEW_H;
  return true;
}

void GalleryScreen::writePreview(const char *path) {
  File f = SD_MMC.open(path, "w");
  if (!f) return;
  uint8_t hdr[8] = {'V', 'T', 'H', '3', (uint8_t)(PVIEW_W & 0xff), (uint8_t)(PVIEW_W >> 8),
                    (uint8_t)(PVIEW_H & 0xff), (uint8_t)(PVIEW_H >> 8)};
  if (f.write(hdr, 8) != 8) {
    f.close();
    return;
  }
  uint8_t line[PVIEW_W * 2 * 8];
  for (int y0 = 0; y0 < PVIEW_H; y0 += 8) {
    int rows = PVIEW_H - y0 < 8 ? PVIEW_H - y0 : 8;
    for (int r = 0; r < rows; r++) {
      const uint16_t *src = buf_ + (size_t)(y0 + r) * 2 * VIEW_W;  // the 2x2 step
      for (int x = 0; x < PVIEW_W; x++) {
        uint16_t p = src[x * 2];
        line[(r * PVIEW_W + x) * 2] = (uint8_t)(p & 0xff);
        line[(r * PVIEW_W + x) * 2 + 1] = (uint8_t)(p >> 8);
      }
    }
    if (f.write(line, (size_t)rows * PVIEW_W * 2) != (size_t)rows * PVIEW_W * 2) break;
    yield();
  }
  f.close();
}

void GalleryScreen::thumbPath(int index, char *out, int n) const {
  const char *p = (index >= 0 && index < count_) ? paths_[index] : "";
  int dot = (int)strlen(p) - 1;
  while (dot > 0 && p[dot] != '.') dot--;
  if (dot <= 0)
    snprintf(out, n, "%s.vth", p);
  else
    snprintf(out, n, "%.*s.vth", dot, p);
}

void GalleryScreen::openAt(const char *path) {
  if (count_ == 0) scan();
  int found = -1;
  if (path && path[0]) {
    for (int i = 0; i < count_; i++)
      if (!strcmp(paths_[i], path)) {
        found = i;
        break;
      }
  }
  open_ = true;
  index_ = found >= 0 ? found : 0;
  slide_ = false;
  loaded_ = false;
  failed_ = false;
  drawn_ = false;
  loadPending_ = true;
  lastAdvance_ = millis();
}

bool GalleryScreen::load(int index) {
  if (index < 0 || index >= count_) return false;
  loaded_ = false;
  failed_ = false;
  drawn_ = false;  // the next draw rebuilds the page
  fail_[0] = 0;
  imgW_ = imgH_ = 0;
  zoom_ = 1.0f;
  panX_ = panY_ = 0.0f;
  if (!buf_) {
#ifndef EMULATOR
    buf_ = (uint16_t *)ps_malloc((size_t)VIEW_W * 448 * 2);
    if (!buf_) {
      failed_ = true;
      snprintf(fail_, sizeof(fail_), "memoria");
      return false;
    }
#else
    return false;
#endif
  }

  char prev[96];
  thumbPath(index, prev, sizeof(prev));
  if (readPreview(prev)) {
    loaded_ = true;
    stride_ = PVIEW_W;  // the file is packed 184 wide, not a full framebuffer row
    Serial.printf("gallery: %s -> preview %dx%d\n", names_[index], imgW_, imgH_);
    return true;
  }

  File f = SD_MMC.open(paths_[index]);
  if (!f) {
    failed_ = true;
    snprintf(fail_, sizeof(fail_), "non trovo il file");
    return false;
  }
  uint32_t len = f.size();
  f.close();
  if (len == 0) {
    failed_ = true;
    snprintf(fail_, sizeof(fail_), "file vuoto");
    return false;
  }
  // No whole-file buffer and no size limit: the decoder reads the SD in blocks.
  // This is what makes a 20 MB photo open like any other.
  int dw = 0, dh = 0;
  bool ok = AmoledLcd::decodeFile(paths_[index], buf_, VIEW_W, VIEW_H, &dw, &dh);
  loaded_ = ok && dw > 0 && dh > 0;
  failed_ = !loaded_;
  if (loaded_) {
    // The preview is the whole view at half scale (letterbox included): the next
    // visit is a 2x step on the glass, not a per-pixel divide.
    imgW_ = PVIEW_W;
    imgH_ = PVIEW_H;
    stride_ = VIEW_W;  // decodeFile() laid the frame out at the full row width
    writePreview(prev);
  } else {
    snprintf(fail_, sizeof(fail_), "formato non supportato");
  }
  Serial.printf("gallery: %s -> %dx%d (%s)\n", names_[index], imgW_, imgH_, loaded_ ? "ok" : fail_);
  return loaded_;
}
int GalleryScreen::fitScale() {
  if (imgW_ <= 0 || imgH_ <= 0) return 1;
  float a = (float)VIEW_W / (float)imgW_;
  float b = (float)VIEW_H / (float)imgH_;
  return b < a ? b : a;
}

void GalleryScreen::clampPan() {
  float k = fitScale() * zoom_;
  float w = imgW_ * k, h = imgH_ * k;
  if (w <= VIEW_W)
    panX_ = (VIEW_W - w) * 0.5f;
  else
    panX_ = panX_ < 0 ? 0 : (panX_ > w - VIEW_W ? w - VIEW_W : panX_);
  if (h <= VIEW_H)
    panY_ = (VIEW_H - h) * 0.5f;
  else
    panY_ = panY_ < 0 ? 0 : (panY_ > h - VIEW_H ? h - VIEW_H : panY_);
}

void GalleryScreen::zoomBy(int step) {
  int i = 0;
  while (i < ZOOM_N - 1 && ZOOM_LEVELS[i] < zoom_ - 0.01f) i++;
  i += step;
  if (i < 0) i = 0;
  if (i > ZOOM_N - 1) i = ZOOM_N - 1;
  // Keep the point under the centre of the glass: convert it to image coordinates with
  // the OLD scale, then back with the new one. The old code subtracted the same
  // half-view twice, so pan never moved and a zoom always opened on the top-left corner.
  float k0 = fitScale() * zoom_;
  float cx = (panX_ + VIEW_W * 0.5f) / k0;
  float cy = (panY_ + VIEW_H * 0.5f) / k0;
  zoom_ = ZOOM_LEVELS[i];
  float k = fitScale() * zoom_;
  panX_ = cx * k - VIEW_W * 0.5f;
  panY_ = cy * k - VIEW_H * 0.5f;
  clampPan();
}

void GalleryScreen::prev() {
  if (count_ == 0) return;
  index_ = (index_ + count_ - 1) % count_;
  loadPending_ = true;
  lastAdvance_ = millis();
}

void GalleryScreen::next() {
  if (count_ == 0) return;
  index_ = (index_ + 1) % count_;
  loadPending_ = true;
  lastAdvance_ = millis();
}

void GalleryScreen::toggle() {
  // The slideshow is a full screen show: the centre button starts it on the photo that is
  // on the glass, and stopping it brings the page back to that same photo.
  slide_ = !slide_;
  full_ = slide_;
  drawn_ = false;
  lastAdvance_ = millis();
}

// ---------------------------------------------------------------------------------
void GalleryScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  // The decode the UI asked for (open / next / prev): done here, in the app loop, so
  // the HTTP request that opened the gallery returns at once instead of blocking for
  // the seconds a full JPEG takes.
  if (loadPending_) {
    loadPending_ = false;
    load(index_);
    lastAdvance_ = nowMs;
  }

  // Drag to move the picture (only when it is bigger than the glass): on a fitted
  // photo the finger is free for the swipe.
  if (s.touching && zoom_ > 1.01f) {
    if (!dragging_) {
      dragging_ = true;
      dragX_ = s.touchX;
      dragY_ = s.touchY;
    } else {
      panX_ -= (s.touchX - dragX_) * FU_PX;
      panY_ -= (s.touchY - dragY_) * FU_PX;
      dragX_ = s.touchX;
      dragY_ = s.touchY;
      clampPan();
    }
  } else {
    dragging_ = false;
  }

  // A tap on the photo: the first of a double tap starts the timer, the second opens the
  // full screen view. A single tap zooms in, and the next single tap zooms back out —
  // the footer has always promised "tap: zoom", and with the finger on a zoomed photo
  // the drag above pans it.
  if (s.gesture == G_TAP) {
    // Only the picture: a tap on the bottom strip (or on the three glass buttons under
    // it) must not zoom or start a double tap.
    if (s.gestureY < 66.0f) {
      // A running slideshow stops on the current photo: the page comes back with the
      // strip and the name of the picture that is on the glass.
      if (slide_) {
        slide_ = false;
        full_ = false;
        tapPending_ = false;
        drawn_ = false;
        return;
      }
      // Full screen: the first tap leaves it (there is nothing else to do with a tap).
      if (full_) {
        tapPending_ = false;
        setFull(false);
        return;
      }
      if (tapPending_ && (uint32_t)(nowMs - tapAt_) <= 400 && fabsf(s.gestureX - tapX_) < 8.0f &&
          fabsf(s.gestureY - tapY_) < 8.0f) {
        tapPending_ = false;
        // The double tap is the full screen (not a zoom: the whole point is to see the
        // photo with nothing on top of it). A second double tap comes back.
        setFull(true);
      } else {
        tapPending_ = true;
        tapAt_ = nowMs;
        tapX_ = s.gestureX;
        tapY_ = s.gestureY;
      }
    }
  }
  if (tapPending_ && (uint32_t)(nowMs - tapAt_) > 400) {
    tapPending_ = false;
    // A single tap cycles the zoom 1x -> 2x -> 3x -> 1x, always centred on the picture.
    if (zoom_ >= 3.0f - 0.01f) {
      zoom_ = 1.0f;
      panX_ = panY_ = 0.0f;
      clampPan();
    } else {
      zoomBy(1);
    }
  }

  if (slide_ && count_ > 1 && (uint32_t)(nowMs - lastAdvance_) >= 4000) next();
}

// ---------------------------------------------------------------------------------
void GalleryScreen::draw(Canvas &c, uint32_t nowMs) {
  (void)nowMs;
  // A photo that does not move is not redrawn: the canvas keeps the pixels and the
  // QSPI push has no dirty rows to send. Without this the glass cleared and blitted
  // 120k pixels 20 times a second for nothing (draw 35 ms, push 27 ms, 13 fps).
  bool changed = !drawn_ || dIndex_ != index_ || dCount_ != count_ || dFailed_ != (int)failed_ ||
                 dZoom_ != zoom_ || dPanX_ != panX_ || dPanY_ != panY_ || dFull_ != full_;
  if (!changed) return;
  drawn_ = true;
  dIndex_ = index_;
  dCount_ = count_;
  dFailed_ = (int)failed_;
  dZoom_ = zoom_;
  dPanX_ = panX_;
  dPanY_ = panY_;
  dFull_ = full_;
  UiKit::beginPage(c);

  if (loaded_) {
    float k = fitScale() * zoom_;
    int srcW = (int)(VIEW_W / k);
    int srcH = (int)(VIEW_H / k);
    int srcX = (int)(panX_ / k);
    int srcY = (int)(panY_ / k);
    if (srcX < 0) srcX = 0;
    if (srcY < 0) srcY = 0;
    if (srcX + srcW > imgW_) srcX = imgW_ - srcW;
    if (srcY + srcH > imgH_) srcY = imgH_ - srcH;
    if (srcX < 0) srcX = 0;
    if (srcY < 0) srcY = 0;
    // The row pitch is the buffer's own: 184 for a thumbnail, 368 for a fresh decode.
    // Passing VIEW_W for both read every other row of a thumbnail from the next one,
    // which is why the previews came out as a band of noise.
    c.blit565Region(0.0f, VIEW_TOP_FU, UiTheme::W, VIEW_H_FU, buf_, stride_ ? stride_ : VIEW_W, srcX, srcY,
                    srcW, srcH);
  } else {
    UiKit::icon(c, UiKit::ICON_ANDROID, UiTheme::W * 0.5f, 10.0f, 12.0f, UiTheme::MUTED, 0.6f);
    const char *msg = count_ ? (failed_ ? (fail_[0] ? fail_ : "immagine non valida") : "lettura...") : "nessuna foto";
    c.textCentered(UiTheme::W * 0.5f, 26.0f, msg, UiTheme::TEXT_MD, Paint(failed_ ? UiTheme::WARN : UiTheme::MUTED));
    if (count_ == 0) c.textCentered(UiTheme::W * 0.5f, 34.0f, "/sparky/photos", UiTheme::TEXT_MD,
                                    Paint(UiTheme::MUTED, 0.8f));
  }

  // Full screen: the photo is the whole glass, no strip, no header, no hint (the shell
  // hides the three buttons too — see the loop). A double tap toggles it.
  if (full_) return;

  char counter[16];
  snprintf(counter, sizeof(counter), "%d/%d", count_ ? index_ + 1 : 0, count_);
  // The photo is full screen: the text and the buttons go on dark strips, so they
  // stay readable over any picture.
  c.fillRect(0.0f, VIEW_TOP_FU, UiTheme::W, 19.5f, Paint(UiTheme::BG, 0.80f));
  // The bottom strip stops above the button bar (89.9 FU): it used to run to 111 and the
  // footer was drawn at 104, i.e. behind the three buttons. It starts at 69 so the file
  // name and the hint both sit on it, one above the other, instead of overlapping.
  c.fillRect(0.0f, 69.0f, UiTheme::W, Canvas::fromPxY(SCREEN_H) - 69.0f, Paint(UiTheme::BG, 0.80f));
  UiKit::header(c, "FOTO", counter);

  // Filename and zoom, above the footer line.
  char bar[40];
  if (count_) {
    // The zoom comes first: the line is elided on the right, and the factor is the part
    // that must survive ("IMG-2026... x2" used to lose the x2).
    snprintf(bar, sizeof(bar), "x%.0f  %.18s", zoom_, names_[index_]);
  } else {
    snprintf(bar, sizeof(bar), "-");
  }
  UiKit::elideTail(bar, sizeof(bar), UiTheme::W - 2.0f * UiTheme::MARGIN);
  c.text(UiTheme::MARGIN, 72.0f, bar, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  // The same footer as every other page, on the dark strip at the bottom (the photo is
  // full screen: the hint goes where it stays readable).
  UiKit::footer(c, "tap: zoom");
}
