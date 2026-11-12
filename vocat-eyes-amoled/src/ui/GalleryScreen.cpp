#include "GalleryScreen.h"

#include <Arduino.h>
#include <SD_MMC.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "../hw/AmoledLcd.h"
#include "UiKit.h"
#include "UiTheme.h"

#ifndef EMULATOR
#include <esp_heap_caps.h>
#endif

namespace {

// The picture is shown above the button bar: the whole width, from the top of the
// glass to the first row of the bar.
const int VIEW_W = 368;
const int VIEW_H = 326;
const float VIEW_TOP_FU = Canvas::fromPxY(0);          // -44.9
const float VIEW_H_FU = VIEW_H / FU_PX;                // 113.4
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

}  // namespace

void GalleryScreen::begin() { scan(); }

void GalleryScreen::scan() {
  count_ = 0;
  // Only the photo folders: scanning the root would walk the whole music library
  // and the SD keeps a limited number of open file descriptors.
  const char *dirs[5] = {"/voki/photos", "/voki", "/photos", "/DCIM", "/Pictures"};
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
  load(index_);
  lastAdvance_ = millis();
}

bool GalleryScreen::load(int index) {
  if (index < 0 || index >= count_) return false;
  loaded_ = false;
  failed_ = false;
  imgW_ = imgH_ = 0;
  zoom_ = 1.0f;
  panX_ = panY_ = 0.0f;
  if (!buf_) {
#ifndef EMULATOR
    buf_ = (uint16_t *)ps_malloc((size_t)VIEW_W * 448 * 2);
    if (!buf_) return false;
#else
    return false;
#endif
  }
  if (index < 0 || index >= count_) return false;
  File f = SD_MMC.open(paths_[index]);
  if (!f) return false;
  uint32_t len = f.size();
  if (len == 0 || len > 8u * 1024 * 1024) {
    f.close();
    failed_ = true;
    return false;
  }
  uint8_t *jpg = (uint8_t *)ps_malloc(len);
  if (!jpg) {
    f.close();
    return false;
  }
  size_t rd = 0;
  while (rd < len) {
    size_t n = f.read(jpg + rd, len - rd);
    if (n == 0) break;
    rd += n;
  }
  f.close();
  bool ok = rd == len && AmoledLcd::decodeThumb(jpg, rd, buf_, VIEW_W, 448, &imgW_, &imgH_);
  free(jpg);
  loaded_ = ok && imgW_ > 0 && imgH_ > 0;
  failed_ = !loaded_;
  Serial.printf("gallery: %s -> %dx%d (%s)\n", names_[index], imgW_, imgH_, loaded_ ? "ok" : "failed");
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
  float cx = panX_ + VIEW_W * 0.5f;  // keep the centre under the finger
  float cy = panY_ + VIEW_H * 0.5f;
  zoom_ = ZOOM_LEVELS[i];
  float k = fitScale() * zoom_;
  panX_ = cx - VIEW_W * 0.5f;
  panY_ = cy - VIEW_H * 0.5f;
  (void)k;
  clampPan();
}

void GalleryScreen::prev() {
  if (count_ == 0) return;
  index_ = (index_ + count_ - 1) % count_;
  load(index_);
  lastAdvance_ = millis();
}

void GalleryScreen::next() {
  if (count_ == 0) return;
  index_ = (index_ + 1) % count_;
  load(index_);
  lastAdvance_ = millis();
}

void GalleryScreen::toggle() { slide_ = !slide_; }

// ---------------------------------------------------------------------------------
void GalleryScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;

  // Drag to move the picture (only when it is bigger than the glass).
  if (s.touching) {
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

  // Double tap on the same spot toggles the zoom.
  if (s.gesture == G_TAP) {
    if (lastTap_ != 0 && (uint32_t)(nowMs - lastTap_) <= 350 && fabsf(s.gestureX - tapX_) < 6.0f &&
        fabsf(s.gestureY - tapY_) < 6.0f) {
      zoom_ = (zoom_ > 1.01f) ? 1.0f : 2.5f;
      clampPan();
      lastTap_ = 0;
    } else {
      lastTap_ = nowMs;
      tapX_ = s.gestureX;
      tapY_ = s.gestureY;
    }
  }

  if (slide_ && count_ > 1 && (uint32_t)(nowMs - lastAdvance_) >= 4000) next();
}

// ---------------------------------------------------------------------------------
void GalleryScreen::draw(Canvas &c, uint32_t nowMs) {
  (void)nowMs;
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
    c.blit565Region(0.0f, VIEW_TOP_FU, UiTheme::W, VIEW_H_FU, buf_, VIEW_W, srcX, srcY, srcW, srcH);
  } else {
    UiKit::icon(c, UiKit::ICON_ANDROID, UiTheme::W * 0.5f, 10.0f, 12.0f, UiTheme::MUTED, 0.6f);
    c.textCentered(UiTheme::W * 0.5f, 26.0f, count_ ? (failed_ ? "immagine non valida" : "lettura...") : "nessuna foto",
                     UiTheme::TEXT_MD, Paint(failed_ ? UiTheme::WARN : UiTheme::MUTED));
    if (count_ == 0) c.textCentered(UiTheme::W * 0.5f, 34.0f, "/voki/photos", UiTheme::TEXT_MD,
                                    Paint(UiTheme::MUTED, 0.8f));
  }

  char counter[16];
  snprintf(counter, sizeof(counter), "%d/%d", count_ ? index_ + 1 : 0, count_);
  UiKit::header(c, "FOTO", counter);

  // Filename and zoom, at the bottom of the picture.
  char bar[40];
  if (count_) {
    snprintf(bar, sizeof(bar), "%.18s  x%.0f", names_[index_], zoom_);
  } else {
    snprintf(bar, sizeof(bar), "-");
  }
  c.fillRoundRect(0.0f, 55.0f, UiTheme::W, 10.0f, 0.0f, Paint(0x000000, 0.55f));
  c.text(UiTheme::MARGIN, 56.5f, bar, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
}