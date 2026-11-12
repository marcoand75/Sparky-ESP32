#include "MusicScreen.h"

#include <Arduino.h>
#include <SD_MMC.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "../hw/AmoledLcd.h"
#include "../web/WebService.h"
#include "Settings.h"
#include "UiKit.h"
#include "UiTheme.h"

#ifndef EMULATOR
#include <esp_heap_caps.h>
#endif

namespace {

const int THUMB = 56;               // decoded cover size (pixels, square)
const float COVER_FU = 34.0f;       // on the glass

uint16_t gThumb[THUMB * THUMB];
char gThumbOf[80] = {0};  // last cover we tried
bool gThumbValid = false;  // ... and whether the decode worked

void fmtTime(uint32_t sec, char *out, int n) {
  if (sec >= 3600)
    snprintf(out, n, "%u:%02u:%02u", (unsigned)(sec / 3600), (unsigned)((sec / 60) % 60), (unsigned)(sec % 60));
  else
    snprintf(out, n, "%u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
}

}  // namespace

// ---------------------------------------------------------------------------------
int MusicScreen::currentIndex() {
  int n = WebService::musicCount();
  const char *playing = WebService::nowPlaying();
  if (!playing || !playing[0]) return -1;
  for (int i = 0; i < n; i++) {
    if (!strcmp(WebService::musicNameAt(i), playing)) return i;
  }
  return -1;
}

void MusicScreen::clearEndedFlag() {
  // The flag of a song that ended while the player was closed must not make the
  // next opening skip a track.
  if (!WebService::musicIsPlaying()) {
    uint32_t pos = 0, dur = 0;
    WebService::musicProgress(pos, dur);
    if (pos == 0 && dur == 0) WebService::musicEnded();
  }
}

void MusicScreen::close() {
  if (!open_) return;
  open_ = false;
  // No background music: closing the player stops the song.
  WebService::musicStop();
}

void MusicScreen::open() {
  open_ = true;
  clearEndedFlag();
  int cur = currentIndex();
  if (cur >= 0) {
    index_ = cur;
  } else if (index_ < 0 || index_ >= WebService::musicCount()) {
    index_ = WebService::musicCount() > 0 ? 0 : -1;
  }
  wasPlaying_ = WebService::musicIsPlaying();
}

void MusicScreen::openAt(int index) {
  open_ = true;
  if (index >= 0 && index < WebService::musicCount()) {
    index_ = index;
    if (currentIndex() != index) play(index);
  }
  wasPlaying_ = WebService::musicIsPlaying();
}

void MusicScreen::play(int index) {
  if (index < 0 || index >= WebService::musicCount()) return;
  int vol = cfg_ ? (int)cfg_->volume : -1;
  if (WebService::musicPlayIndex(index, vol)) {
    index_ = index;
    gThumbOf[0] = 0;  // force the cover of the new song
    gThumbValid = false;
  }
}

int MusicScreen::pickNext(int step) {
  int n = WebService::musicCount();
  if (n <= 0) return -1;
  if (shuffle_ && n > 1) {
    // A different song every time (the list is short: one retry is enough).
    int pick = index_;
    for (int guard = 0; guard < 8 && pick == index_; guard++) pick = (int)random(n);
    return pick;
  }
  int i = (index_ + step) % n;
  if (i < 0) i += n;
  return i;
}

void MusicScreen::next() {
  int i = pickNext(+1);
  if (i >= 0) play(i);
}

void MusicScreen::prev() {
  // Same song restarts if it is past the first seconds, like every player.
  uint32_t pos = 0, dur = 0;
  WebService::musicProgress(pos, dur);
  if (pos > 3) {
    play(index_);
    return;
  }
  int i = pickNext(-1);
  if (i >= 0) play(i);
}

void MusicScreen::toggle() {
  if (!WebService::musicIsPlaying()) {
    if (index_ < 0) index_ = 0;
    play(index_);
    return;
  }
  WebService::musicPause(!WebService::musicIsPaused());
}

// ---------------------------------------------------------------------------------
void MusicScreen::update(const SensorState &s, uint32_t nowMs) {
  (void)nowMs;
  if (!open_) return;

  // A song ended by itself: follow the mode (next one, or a random one).
  if (WebService::musicEnded()) {
    next();
    wasPlaying_ = true;
    return;
  }
  wasPlaying_ = WebService::musicIsPlaying();

  if (s.gesture != G_TAP) return;

  // Close (the cross in the header) and the mode chip are the two controls of
  // this page: everything else is the three on-glass buttons.
  if (s.gestureX >= 110.0f && s.gestureY >= UiTheme::TOP && s.gestureY <= UiTheme::TOP + UiTheme::HEADER_H) {
    close();
    return;
  }
  const float chipX = 48.0f;
  const float chipY = -9.0f;
  if (s.gestureX >= chipX && s.gestureX <= chipX + 56.0f && s.gestureY >= chipY && s.gestureY <= chipY + 13.0f) {
    setShuffle(!shuffle_);
  }
}

// ---------------------------------------------------------------------------------
void MusicScreen::ensureLoaded(uint32_t nowMs) {
  const char *cover = WebService::coverPath();
  if (!cover || !cover[0]) return;
  if (gThumbOf[0] && !strcmp(cover, gThumbOf)) return;  // done (or given up) for this cover
  if (lastTry_ != 0 && (uint32_t)(nowMs - lastTry_) < 500) return;
  lastTry_ = nowMs;

  char thumb[96];
  int dot = (int)strlen(cover);
  while (dot > 0 && cover[dot - 1] != '.') dot--;
  if (dot <= 0) return;
  snprintf(thumb, sizeof(thumb), "%.*s.thumb", dot, cover);

  // 1) the cache written the first time: 6 KB, no decode, the glass stays fast.
  File tf = SD_MMC.open(thumb);
  if (tf) {
    uint8_t hdr[8];
    bool ok = false;
    if (tf.read(hdr, 8) == 8 && !memcmp(hdr, "VTH1", 4)) {
      int w = hdr[4] | (hdr[5] << 8);
      int h = hdr[6] | (hdr[7] << 8);
      size_t need = (size_t)w * h * 2;
      if (w > 0 && h > 0 && w <= THUMB && h <= THUMB && need <= sizeof(gThumb)) {
        memset(gThumb, 0, sizeof(gThumb));
        ok = (tf.read((uint8_t *)gThumb, need) == need);
      }
    }
    tf.close();
    gThumbOf[0] = 0;
    snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
    gThumbValid = ok;
    return;
  }

  // 2) no cache yet: decode the JPEG here, on the glass. This is the 91a909c
  //    behaviour: the decoder task must never read the cover, or the audio stutters.
  File f = SD_MMC.open(cover);
  if (!f) return;
  uint32_t len = f.size();
  snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
  if (len == 0 || len > 512u * 1024) {
    f.close();
    return;
  }
  uint8_t *buf = (uint8_t *)ps_malloc(len);
  if (!buf) {
    f.close();
    return;
  }
  size_t rd = 0;
  while (rd < len) {
    size_t n = f.read(buf + rd, len - rd);
    if (n == 0) break;
    rd += n;
  }
  f.close();
  if (rd != len) {
    free(buf);
    return;
  }
  gThumbValid = AmoledLcd::decodeThumb(buf, rd, gThumb, THUMB, THUMB);
  free(buf);
  if (!gThumbValid) return;

  // Write the cache so the next opening of this song is instant.
  File o = SD_MMC.open(thumb, "w");
  if (!o) return;
  uint8_t hdr[8] = {'V', 'T', 'H', '1', (uint8_t)(THUMB & 0xFF), (uint8_t)(THUMB >> 8), (uint8_t)(THUMB & 0xFF),
                    (uint8_t)(THUMB >> 8)};
  o.write(hdr, 8);
  o.write((uint8_t *)gThumb, (size_t)THUMB * THUMB * 2);
  o.close();
}

void MusicScreen::draw(Canvas &c, uint32_t nowMs) {
  UiKit::beginPage(c);
  int count = WebService::musicCount();
  char counter[16];
  snprintf(counter, sizeof(counter), "%d/%d", count ? index_ + 1 : 0, count);
  UiKit::header(c, "MP3", counter);

  // Close: the cross on the right of the header.
  const float cx = 120.0f, cy = UiTheme::TOP + UiTheme::HEADER_H * 0.5f;
  c.thickLine(cx - 3.0f, cy - 3.0f, cx + 3.0f, cy + 3.0f, 1.1f, Paint(UiTheme::MUTED));
  c.thickLine(cx - 3.0f, cy + 3.0f, cx + 3.0f, cy - 3.0f, 1.1f, Paint(UiTheme::MUTED));

  ensureLoaded(nowMs);

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float headerEnd = UiTheme::TOP + UiTheme::HEADER_H;  // -26

  // ---- title on two lines (the file names are long) ---------------------------------
  const char *name = index_ >= 0 ? WebService::musicNameAt(index_) : "";
  if (!name || !name[0]) name = "nessun brano";
  char l1[20], l2[20];
  int len = (int)strlen(name);
  if (len <= 18) {
    snprintf(l1, sizeof(l1), "%.18s", name);
    l2[0] = 0;
  } else {
    int cut = -1;
    for (int i = 18; i > 8; i--)
      if (name[i] == ' ') { cut = i; break; }
    if (cut < 0) cut = 18;
    snprintf(l1, sizeof(l1), "%.*s", cut, name);
    const char *rest = name + cut;
    while (*rest == ' ') rest++;
    snprintf(l2, sizeof(l2), "%.18s", rest);
  }
  c.text(x, headerEnd + 2.0f, l1, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  if (l2[0]) c.text(x, headerEnd + 9.0f, l2, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));

  // ---- cover or icon -----------------------------------------------------------------
  const float cy0 = headerEnd + 18.0f;  // -8
  const float cov = 30.0f;
  if (gThumbValid) {
    c.fillRoundRect(x - 1.0f, cy0 - 1.0f, cov + 2.0f, cov + 2.0f, 3.0f, Paint(UiTheme::LINE));
    c.blit565(x, cy0, cov, cov, gThumb, THUMB, THUMB);
  } else {
    c.fillRoundRect(x, cy0, cov, cov, 3.0f, Paint(UiTheme::ROW));
    UiKit::icon(c, UiKit::ICON_MUSIC, x + cov * 0.5f, cy0 + cov * 0.5f, cov * 0.30f, UiTheme::ACCENT, 0.9f);
  }

  // ---- mode chip and state --------------------------------------------------------------
  const float tx = x + cov + 4.0f;  // 42
  c.fillRoundRect(tx, cy0, 56.0f, 13.0f, 3.0f, Paint(UiTheme::ROW));
  UiKit::icon(c, shuffle_ ? UiKit::ICON_SHUFFLE : UiKit::ICON_MUSIC, tx + 7.0f, cy0 + 6.5f, 3.6f,
              shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED);
  c.text(tx + 13.0f, cy0 + (13.0f - Canvas::textHeight(UiTheme::TEXT_MD)) * 0.5f,
         shuffle_ ? "CASUALE" : "LINEARE", UiTheme::TEXT_MD,
         Paint(shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED));

  bool playing = WebService::musicIsPlaying();
  bool paused = WebService::musicIsPaused();
  const char *state = playing ? (paused ? "in pausa" : "in riproduzione") : "fermo";
  Rgb stateColor = playing ? (paused ? UiTheme::WARN : UiTheme::OK) : UiTheme::MUTED;
  c.text(tx, cy0 + 18.0f, state, UiTheme::TEXT_MD, Paint(stateColor));

  // ---- progress --------------------------------------------------------------------------
  uint32_t pos = 0, dur = 0;
  WebService::musicProgress(pos, dur);
  const float py = cy0 + 35.0f;  // 27
  c.fillRoundRect(x, py, w, 3.0f, 1.5f, Paint(UiTheme::LINE));
  if (dur > 0) {
    float frac = (float)pos / (float)dur;
    if (frac > 1.0f) frac = 1.0f;
    if (frac > 0.005f) {
      c.fillRoundRect(x, py, w * frac, 3.0f, 1.5f, Paint(UiTheme::ACCENT));
      c.fillCircle(x + w * frac, py + 1.5f, 2.2f, Paint(UiTheme::ACCENT));
    }
  } else if (playing) {
    float phase = (float)(nowMs % 1600) / 1600.0f;
    c.fillRoundRect(x + (w - 18.0f) * phase, py, 18.0f, 3.0f, 1.5f, Paint(UiTheme::ACCENT, 0.7f));
  }

  char t1[12], t2[12];
  fmtTime(pos, t1, sizeof(t1));
  fmtTime(dur, t2, sizeof(t2));
  c.text(x, py + 5.0f, t1, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  float tw = Canvas::textWidth(t2, UiTheme::TEXT_MD);
  c.text(x + w - tw, py + 5.0f, t2, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));

  // ---- volume ------------------------------------------------------------------------------
  const float vy = py + 13.0f;  // 40
  c.text(x, vy, "VOL", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  int vol = cfg_ ? cfg_->volume : 0;
  UiKit::bar(c, x + 14.0f, vy + 0.8f, w - 36.0f, 4.5f, vol / 100.0f, UiTheme::OK);
  char vt[8];
  snprintf(vt, sizeof(vt), "%d%%", vol);
  c.text(x + w - Canvas::textWidth(vt, UiTheme::TEXT_MD), vy, vt, UiTheme::TEXT_MD, Paint(UiTheme::OK));

  // ---- what comes next ------------------------------------------------------------------------
  int nextIdx = pickNext(+1);
  char nextName[20];
  if (nextIdx >= 0)
    snprintf(nextName, sizeof(nextName), "%.19s", WebService::musicNameAt(nextIdx));
  else
    snprintf(nextName, sizeof(nextName), "-");
  c.text(x, vy + 8.0f, "dopo", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  c.text(x + 16.0f, vy + 8.0f, nextName, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));

  c.textCentered(UiTheme::W * 0.5f, vy + 18.0f, "hold laterale: home", UiTheme::TEXT_MD,
                 Paint(UiTheme::MUTED, 0.9f));
}
