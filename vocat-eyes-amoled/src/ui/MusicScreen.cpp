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

  // The mode chip is a control, not a menu row: tap it to switch.
  if (s.gesture == G_TAP) {
    const float chipX = UiTheme::MARGIN;
    const float chipY = 42.0f;
    if (s.gestureX >= chipX && s.gestureX <= chipX + 46.0f && s.gestureY >= chipY && s.gestureY <= chipY + 12.0f) {
      setShuffle(!shuffle_);
    }
  }
}

// ---------------------------------------------------------------------------------
void MusicScreen::ensureLoaded() {
  const char *cover = WebService::coverPath();
  if (!cover || !cover[0]) return;
  if (gThumbOf[0] && !strcmp(cover, gThumbOf)) return;  // already tried this one
  File f = SD_MMC.open(cover);
  if (!f) {
    snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
    gThumbValid = false;
    return;
  }
  uint32_t len = f.size();
  gThumbValid = false;
  snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
  if (len == 0 || len > 512u * 1024) {
    f.close();
    return;
  }
#ifndef EMULATOR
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
  if (rd == len) gThumbValid = AmoledLcd::decodeThumb(buf, rd, gThumb, THUMB, THUMB);
  free(buf);
#else
  f.close();
#endif
}

// ---------------------------------------------------------------------------------
void MusicScreen::draw(Canvas &c, uint32_t nowMs) {
  UiKit::beginPage(c);

  int count = WebService::musicCount();
  char counter[16];
  snprintf(counter, sizeof(counter), "%d/%d", count ? index_ + 1 : 0, count);
  UiKit::header(c, "MP3", counter);

  ensureLoaded();

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;

  // ---- cover or icon -------------------------------------------------------------
  const float cy = -18.0f;
  if (gThumbValid) {
    c.fillRoundRect(x - 1.0f, cy - 1.0f, COVER_FU + 2.0f, COVER_FU + 2.0f, 3.0f, Paint(UiTheme::LINE));
    c.blit565(x, cy, COVER_FU, COVER_FU, gThumb, THUMB, THUMB);
  } else {
    c.fillRoundRect(x, cy, COVER_FU, COVER_FU, 3.0f, Paint(UiTheme::ROW));
    UiKit::icon(c, UiKit::ICON_MUSIC, x + COVER_FU * 0.5f, cy + COVER_FU * 0.5f, COVER_FU * 0.30f,
                UiTheme::ACCENT, 0.9f);
  }

  // ---- title and position --------------------------------------------------------
  const char *name = index_ >= 0 ? WebService::musicNameAt(index_) : "";
  char title[24];
  snprintf(title, sizeof(title), "%.23s", name && name[0] ? name : "nessun brano");
  const float tx = x + COVER_FU + 4.0f;
  c.text(tx, cy + 2.0f, title, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  c.text(tx, cy + 11.0f, shuffle_ ? "casuale" : "lineare", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));

  bool playing = WebService::musicIsPlaying();
  bool paused = WebService::musicIsPaused();
  const char *state = playing ? (paused ? "pausa" : "play") : "stop";
  Rgb stateColor = playing ? (paused ? UiTheme::WARN : UiTheme::OK) : UiTheme::MUTED;
  c.text(tx, cy + 20.0f, state, UiTheme::TEXT_MD, Paint(stateColor));

  // ---- progress ------------------------------------------------------------------
  uint32_t pos = 0, dur = 0;
  WebService::musicProgress(pos, dur);
  const float py = 21.0f;
  c.fillRoundRect(x, py, w, 2.6f, 1.3f, Paint(UiTheme::LINE));
  if (dur > 0) {
    float frac = (float)pos / (float)dur;
    if (frac > 1.0f) frac = 1.0f;
    if (frac > 0.005f) c.fillRoundRect(x, py, w * frac, 2.6f, 1.3f, Paint(UiTheme::ACCENT));
  } else if (playing) {
    // Unknown length: a moving dash, so the bar is not a lie.
    float phase = (float)(nowMs % 1600) / 1600.0f;
    float bx = x + (w - 18.0f) * phase;
    c.fillRoundRect(bx, py, 18.0f, 2.6f, 1.3f, Paint(UiTheme::ACCENT, 0.7f));
  }

  char t1[12], t2[12];
  fmtTime(pos, t1, sizeof(t1));
  fmtTime(dur, t2, sizeof(t2));
  c.text(x, py + 4.5f, t1, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  float tw = Canvas::textWidth(t2, UiTheme::TEXT_MD);
  c.text(x + w - tw, py + 4.5f, t2, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));

  // ---- volume --------------------------------------------------------------------
  const float vy = 33.0f;
  c.text(x, vy, "VOL", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  int vol = cfg_ ? cfg_->volume : 0;
  UiKit::bar(c, x + 14.0f, vy + 0.6f, w - 34.0f, 4.0f, vol / 100.0f, UiTheme::OK);
  char vt[8];
  snprintf(vt, sizeof(vt), "%d%%", vol);
  c.text(x + w - Canvas::textWidth(vt, UiTheme::TEXT_MD), vy, vt, UiTheme::TEXT_MD, Paint(UiTheme::OK));

  // ---- mode chip -----------------------------------------------------------------
  const float chipY = 42.0f;
  c.fillRoundRect(x, chipY, 46.0f, 12.0f, 3.0f, Paint(UiTheme::ROW_SEL));
  UiKit::icon(c, UiKit::ICON_SHUFFLE, x + 7.0f, chipY + 6.0f, 3.6f, shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED);
  c.text(x + 13.0f, chipY + (12.0f - Canvas::textHeight(UiTheme::TEXT_MD)) * 0.5f,
         shuffle_ ? "CASUALE" : "LINEARE", UiTheme::TEXT_MD, Paint(shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED));

  // ---- what comes next -----------------------------------------------------------
  int nextIdx = pickNext(+1);
  char nextName[24];
  if (nextIdx >= 0)
    snprintf(nextName, sizeof(nextName), "%.23s", WebService::musicNameAt(nextIdx));
  else
    snprintf(nextName, sizeof(nextName), "-");
  c.text(x, 60.0f, "dopo", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  c.text(x + 16.0f, 60.0f, nextName, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));

  UiKit::footer(c, "laterali: volume  -  hold: home");
}