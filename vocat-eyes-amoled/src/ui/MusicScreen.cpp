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
int MusicScreen::currentIndex() const {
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
  int vol = cfg_ ? (int)cfg_->mp3Volume : -1;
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

void MusicScreen::skip(int step) {
  int i = pickNext(step);
  if (i < 0) return;
  index_ = i;
  gThumbOf[0] = 0;  // the cover of the new song
  gThumbValid = false;
  // Playing -> the next song starts. Stopped or paused -> only the selection
  // moves, like every other player.
  if (WebService::musicIsPlaying() && !WebService::musicIsPaused()) play(i);
}

void MusicScreen::next() { skip(+1); }

void MusicScreen::prev() {
  // Same song restarts if it is past the first seconds, like every player.
  uint32_t pos = 0, dur = 0;
  WebService::musicProgress(pos, dur);
  if (pos > 3 && WebService::musicIsPlaying() && !WebService::musicIsPaused()) {
    play(index_);
    return;
  }
  skip(-1);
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
  uint32_t mark = millis();
  while (rd < len) {
    size_t want = len - rd;
    if (want > 8192) want = 8192;  // the SD is one-bit: read in slices and breathe
    size_t n = f.read(buf + rd, want);
    if (n == 0) break;
    rd += n;
    if ((uint32_t)(millis() - mark) >= 6) {
      mark = millis();
      yield();
    }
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

// ---------------------------------------------------------------------------------
// Title of a song: the ID3 tag when there is one, the file name without the
// extension otherwise.
void MusicScreen::titleAt(int index, char *out, int n) const {
  const char *name = (index >= 0) ? WebService::musicNameAt(index) : "";
  if (!name || !name[0]) {
    snprintf(out, n, "nessun brano");
    return;
  }
  // The tag belongs to the song that is loaded (the one playing): for another
  // selection there is nothing better than the file name.
  const char *t = (index == currentIndex()) ? WebService::musicTitle() : "";
  if (t && t[0]) {
    snprintf(out, n, "%s", t);
    return;
  }
  int dot = (int)strlen(name) - 1;
  while (dot > 0 && name[dot] != '.') dot--;
  if (dot > 0) {
    int k = dot < n - 1 ? dot : n - 1;
    memcpy(out, name, k);
    out[k] = 0;
  } else {
    snprintf(out, n, "%s", name);
  }
}

void MusicScreen::draw(Canvas &c, uint32_t nowMs) {
  int count = WebService::musicCount();
  bool playing = WebService::musicIsPlaying();
  bool paused = WebService::musicIsPaused();
  int vol = cfg_ ? cfg_->mp3Volume : 0;

  // Title first: the full redraw also depends on it (the tag arrives from the
  // decoder task a moment after the song starts).
  char title[48];
  titleAt(index_, title, sizeof(title));

  // The page is split in two: the furniture is drawn once (or when something
  // changes), the progress every frame. Redrawing all of it at 7 fps is what
  // made the glass feel late.
  bool full = !drawn_ || dIndex_ != index_ || dCount_ != count || dPlay_ != playing || dPause_ != paused ||
              dVol_ != vol || dShuffle_ != shuffle_ || strcmp(dTitle_, title) != 0;
  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float headerEnd = UiTheme::TOP + UiTheme::HEADER_H;  // -26
  const float titleY = headerEnd + 2.0f;                     // the song title, at the top
  const float cov = 28.0f;
  const float cy0 = titleY + 18.0f;   // the cover, under the title
  const float py = cy0 + cov + 2.0f;  // progress bar, under the cover
  const float vy = py + 13.0f;        // volume, clear of the times

  if (full) {
    UiKit::beginPage(c);
    char counter[16];
    snprintf(counter, sizeof(counter), "%d/%d", count ? index_ + 1 : 0, count);
    UiKit::header(c, "MP3", counter);
    c.thickLine(116.0f, headerEnd - 8.0f, 122.0f, headerEnd - 2.0f, 1.1f, Paint(UiTheme::MUTED));
    c.thickLine(116.0f, headerEnd - 2.0f, 122.0f, headerEnd - 8.0f, 1.1f, Paint(UiTheme::MUTED));

    ensureLoaded(nowMs);

    // ---- title at the top, two lines if it is long (ID3 tag or file name)
    char l1[24], l2[24];
    int len = (int)strlen(title);
    if (len <= 19) {
      snprintf(l1, sizeof(l1), "%.19s", title);
      l2[0] = 0;
    } else {
      int cut = -1;
      for (int k = 19; k > 8; k--)
        if (title[k] == ' ') { cut = k; break; }
      if (cut < 0) cut = 19;
      snprintf(l1, sizeof(l1), "%.*s", cut, title);
      const char *rest = title + cut;
      while (*rest == ' ') rest++;
      snprintf(l2, sizeof(l2), "%.19s", rest);
    }
    c.text(x, titleY, l1, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
    if (l2[0]) c.text(x, titleY + 8.0f, l2, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));

    // ---- cover
    if (gThumbValid) {
      c.fillRoundRect(x - 1.0f, cy0 - 1.0f, cov + 2.0f, cov + 2.0f, 3.0f, Paint(UiTheme::LINE));
      c.blit565(x, cy0, cov, cov, gThumb, THUMB, THUMB);
    } else {
      c.fillRoundRect(x, cy0, cov, cov, 3.0f, Paint(UiTheme::ROW));
      UiKit::icon(c, UiKit::ICON_MUSIC, x + cov * 0.5f, cy0 + cov * 0.5f, cov * 0.30f, UiTheme::ACCENT, 0.9f);
    }

    // ---- state and mode chip, next to the cover
    const float tx = x + cov + 4.0f;
    const char *state = playing ? (paused ? "pausa" : "play") : "stop";
    c.text(tx, cy0 + 2.0f, state, UiTheme::TEXT_MD,
           Paint(playing ? (paused ? UiTheme::WARN : UiTheme::OK) : UiTheme::MUTED));
    c.fillRoundRect(tx, cy0 + 13.0f, 56.0f, 12.0f, 3.0f, Paint(UiTheme::ROW));
    UiKit::icon(c, shuffle_ ? UiKit::ICON_SHUFFLE : UiKit::ICON_MUSIC, tx + 7.0f, cy0 + 19.0f, 3.4f,
                shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED);
    c.text(tx + 13.0f, cy0 + 15.5f, shuffle_ ? "CASUALE" : "LINEARE", UiTheme::TEXT_MD,
           Paint(shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED));

    // ---- volume (its own, not the face one)
    c.text(x, vy, "VOL", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
    UiKit::bar(c, x + 14.0f, vy + 0.8f, w - 36.0f, 4.5f, vol / 100.0f, UiTheme::OK);
    char vt[8];
    snprintf(vt, sizeof(vt), "%d%%", vol);
    c.text(x + w - Canvas::textWidth(vt, UiTheme::TEXT_MD), vy, vt, UiTheme::TEXT_MD, Paint(UiTheme::OK));

    // ---- the keys, on two lines
    c.fillRect(x, 47.0f, w, 0.4f, Paint(UiTheme::LINE));
    c.textCentered(UiTheme::W * 0.5f, 50.0f, "centro: play   laterali: volume", UiTheme::TEXT_MD,
                   Paint(UiTheme::MUTED, 0.9f));
    c.textCentered(UiTheme::W * 0.5f, 57.0f, "hold: home", UiTheme::TEXT_MD, Paint(UiTheme::MUTED, 0.9f));

    drawn_ = true;
    dIndex_ = index_;
    dCount_ = count;
    dVol_ = vol;
    dPlay_ = playing;
    dPause_ = paused;
    dShuffle_ = shuffle_;
    snprintf(dTitle_, sizeof(dTitle_), "%s", title);
  }

  // ---- progress: every frame, nothing else
  uint32_t pos = 0, dur = 0;
  WebService::musicProgress(pos, dur);
  c.fillRoundRect(x, py, w, 3.0f, 1.5f, Paint(UiTheme::LINE));
  if (dur > 0) {
    float frac = (float)pos / (float)dur;
    if (frac > 1.0f) frac = 1.0f;
    if (frac > 0.004f) {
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
  c.fillRect(x - 0.5f, py + 4.2f, 16.0f, 8.0f, Paint(UiTheme::BG));
  c.text(x, py + 5.0f, t1, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  float tw = Canvas::textWidth(t2, UiTheme::TEXT_MD);
  c.fillRect(x + w - tw - 0.5f, py + 4.2f, tw + 1.0f, 8.0f, Paint(UiTheme::BG));
  c.text(x + w - tw, py + 5.0f, t2, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
}
