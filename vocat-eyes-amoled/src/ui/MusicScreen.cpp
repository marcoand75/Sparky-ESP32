#include "MusicScreen.h"

#include <Arduino.h>
#include <SD_MMC.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "../hw/AmoledLcd.h"
#include "../web/WebService.h"
#include "../audio/Spectrum.h"
#include "Settings.h"
#include "UiKit.h"
#include "UiTheme.h"

#ifndef EMULATOR
#include <esp_heap_caps.h>
#endif

namespace {

const int THUMB = 56;               // decoded cover size (pixels, square)
const float COVER_FU = 34.0f;       // on the glass

// The 56x56 cover is 6 KB: in the PSRAM, so the internal heap keeps them (the decoder
// stack and the TLS need that room). Allocated on the first cover, kept for the session.
uint16_t *thumbBuf() {
  static uint16_t *p = nullptr;
  if (!p) {
    p = (uint16_t *)heap_caps_malloc(sizeof(uint16_t) * THUMB * THUMB, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = (uint16_t *)malloc(sizeof(uint16_t) * THUMB * THUMB);
  }
  return p;
}
char gThumbOf[80] = {0};  // last cover we tried
bool gThumbValid = false;  // ... and whether the decode worked

void fmtTime(uint32_t sec, char *out, int n) {
  // The intermediate is 24 bytes: snprintf() into the caller's 12-byte buffer made
  // -Wformat-truncation fire (an hour and 59 minutes is the widest case: "1:59:59").
  char tmp[24];
  if (sec >= 3600)
    snprintf(tmp, sizeof(tmp), "%u:%02u:%02u", (unsigned)(sec / 3600), (unsigned)((sec / 60) % 60),
             (unsigned)(sec % 60));
  else
    snprintf(tmp, sizeof(tmp), "%u:%02u", (unsigned)(sec / 60), (unsigned)(sec % 60));
  // bounded copy: a second snprintf() here keeps -Wformat-truncation guessing at `n`
  size_t len = strlen(tmp);
  if (n <= 0) return;
  if (len > (size_t)(n - 1)) len = (size_t)(n - 1);
  memcpy(out, tmp, len);
  out[len] = 0;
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
  release();  // the cover buffer is the app's: it goes away with the app
}

void MusicScreen::open() {
  open_ = true;
  coverFull_ = false;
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

// ---- the full screen cover: a bigger copy of the art, kept on the SD -----------
// The player thumbnail is 56x56 (6 KB): on the whole glass it would be a blur. The
// full screen view wants 128x128, which is a one-time decode of the cover JPEG
// (slices + yield, the audio keeps playing) cached as <base>.big.
constexpr int BIG = 128;
uint16_t *gB = nullptr;  // PSRAM: 184*184*2 = 67 KB
bool gBValid = false;
char gBOf[96] = {0};

void MusicScreen::release() {
  if (gB) {
    free(gB);
    gB = nullptr;
  }
  gBValid = false;
  gBOf[0] = 0;
  coverFull_ = false;
  coverDrawn_ = false;
  // The draw cache too: the next open() has the same song and the same state, so a
  // stale drawn_ would make the page think it is already on the glass.
  drawn_ = false;
  dIndex_ = dCount_ = dVol_ = -1;
  dPlay_ = dPause_ = dShuffle_ = false;
  dTitle_[0] = 0;
}

static void bigPathOf(const char *cover, char *out, int n) {
  int dot = (int)strlen(cover);
  while (dot > 0 && cover[dot - 1] != '.') dot--;
  if (dot <= 0)
    snprintf(out, n, "%s.big", cover);
  else
    snprintf(out, n, "%.*s.big", dot, cover);
}

static void bigWrite(const char *path) {
  File o = SD_MMC.open(path, "w");
  if (!o) return;
  uint8_t h[8] = {'V', 'T', 'H', '3', (uint8_t)(BIG & 0xff), (uint8_t)(BIG >> 8), (uint8_t)(BIG & 0xff),
                  (uint8_t)(BIG >> 8)};
  if (o.write(h, 8) != 8) {
    o.close();
    return;
  }
  const size_t need = (size_t)BIG * BIG * 2;
  const uint8_t *p = (const uint8_t *)gB;
  size_t w = 0;
  uint32_t mark = millis();
  while (w < need) {
    size_t c = need - w;
    if (c > 8192) c = 8192;
    size_t n = o.write(p + w, c);
    if (!n) break;
    w += n;
    if ((uint32_t)(millis() - mark) >= 8) {
      mark = millis();
      yield();
    }
  }
  o.close();
}

void MusicScreen::ensureBig() {
  // Same rule as the small cover: the art of the SELECTED song, so the full screen view
  // matches the row the page is showing.
  char cover[96] = {0};
  const char *path = WebService::musicPathAt(index_);
  if (path && path[0]) {
    int dot0 = (int)strlen(path);
    while (dot0 > 0 && path[dot0 - 1] != '.') dot0--;
    // dot0 is one past the dot: the base ends there. Keeping the dot produced
    // "...Bancomat..jpg", a file that does not exist (and bigPathOf() would then look
    // for "...Bancomat...big").
    if (dot0 > 1) snprintf(cover, sizeof(cover), "%.*s.jpg", dot0 - 1, path);
  }
  if (!cover[0]) return;
  if (gBOf[0] && !strcmp(cover, gBOf)) return;  // already loaded for this song
  gBValid = false;                              // the art in RAM is another song's
  if (!gB) {
    gB = (uint16_t *)ps_malloc((size_t)BIG * BIG * 2);
    if (!gB) return;
  }
  int dot = (int)strlen(cover);
  while (dot > 0 && cover[dot - 1] != '.') dot--;
  if (dot <= 0) return;
  char big[96];
  bigPathOf(cover, big, sizeof(big));

  File f = SD_MMC.open(big);
  if (f) {
    uint8_t hdr[8];
    // VTH2 (the first builds) and VTH3 hold the same 8-byte header + RGB565 square:
    // both are valid caches, and the JPEG they came from is often no longer on the card.
    if (f.read(hdr, 8) == 8 && (!memcmp(hdr, "VTH3", 4) || !memcmp(hdr, "VTH2", 4))) {
      int w = hdr[4] | (hdr[5] << 8), h = hdr[6] | (hdr[7] << 8);
      size_t need = (size_t)w * h * 2;
      if (w == BIG && h == BIG && need <= (size_t)BIG * BIG * 2) {
        memset(gB, 0, (size_t)BIG * BIG * 2);
        size_t got = f.read((uint8_t *)gB, need);
        if (got != need && f.seek(8)) {  // a short read happens when the SD is busy: retry once
          memset(gB, 0, (size_t)BIG * BIG * 2);
          got = f.read((uint8_t *)gB, need);
        }
        gBValid = got == need;
      }
    } else {
      Serial.println("music: big cache header not VTH2/VTH3");
    }
    f.close();
    if (gBValid) {
      snprintf(gBOf, sizeof(gBOf), "%s", cover);
      return;
    }
  }

  File j = SD_MMC.open(cover);
  if (!j) {
    // No art for this song: remember it, so an open does not retry the SD every time.
    snprintf(gBOf, sizeof(gBOf), "%s", cover);
    return;
  }
  uint32_t len = j.size();
  if (len == 0 || len > 512u * 1024) {
    j.close();
    snprintf(gBOf, sizeof(gBOf), "%s", cover);
    return;
  }
  uint8_t *buf = (uint8_t *)ps_malloc(len);
  if (!buf) {
    j.close();
    return;
  }
  size_t rd = 0;
  uint32_t mark = millis();
  while (rd < len) {
    size_t want = len - rd;
    if (want > 8192) want = 8192;
    size_t n = j.read(buf + rd, want);
    if (!n) break;
    rd += n;
    if ((uint32_t)(millis() - mark) >= 6) {
      mark = millis();
      yield();
    }
  }
  j.close();
  if (rd == len) {
    int dw = 0, dh = 0;
    if (AmoledLcd::decodeThumb(buf, rd, gB, BIG, BIG, &dw, &dh)) gBValid = true;
    if (gBValid) {
      bigWrite(big);
      snprintf(gBOf, sizeof(gBOf), "%s", cover);  // only a real decode counts
    }
  }
  free(buf);
  Serial.printf("music: big cover %s\n", gBValid ? "ok" : "failed");
}

// The cover full screen: the square art on top, the live spectrogram in the space
// The spectrogram: 20 bands x 40 columns, the newest on the right. It is the only
// thing that moves in the full screen cover, so it is the only thing pushed.
// It sits ABOVE the on-glass button bar (which starts at 89.9 FU): at 83..111 it was
// drawn behind the three transport buttons, so the equalizer was never visible.
// The square cover is 112 FU (not 128): at 128 it left 7 FU, and the equalizer needs
// room to be seen.
static constexpr float COVER_FULL = 112.0f;

void MusicScreen::drawSpectrogram(Canvas &c) {
  const float top = Canvas::fromPxY(0);   // -44.9
  const float sy = top + COVER_FULL;      // under the square cover
  const float sh = 89.0f - sy;            // down to the button bar
  if (sh < 6.0f) return;
  c.fillRect(0.0f, sy, UiTheme::W, sh, Paint(UiTheme::BG));
  uint8_t hist[Spectrum::BANDS * Spectrum::COLS];
  Spectrum::history(hist);
  const int head = Spectrum::head();
  const int rows = Spectrum::BANDS, cols = Spectrum::COLS;
  const int cellW = SCREEN_W / cols;             // 368/40 = 9 px
  const int cellH = (int)(sh * FU_PX + 0.5f) / rows;
  // toPxY, not sy*FU_PX: the face-unit origin is at px 129, so the old expression drew
  // the bars 129 px above the band it had just cleared (over the cover, where nobody
  // could see them as an equalizer).
  const int y0 = (int)(Canvas::toPxY(sy) + 0.5f);
  for (int b = 0; b < rows; b++) {
    for (int i = 0; i < cols; i++) {
      const uint8_t v = hist[b * cols + (head + i) % cols];
      if (v < 10) continue;
      const int r = v >= 128 ? 255 : v * 2;
      const int g = v >= 128 ? 255 - (v - 128) * 2 : v * 2;
      c.fillRectPx(i * cellW, y0 + (rows - 1 - b) * cellH, cellW, cellH, rgb(r, g, 0), 1.0f);
    }
  }
}

// The cover full screen: the square art on top, the spectrogram in the space it
// leaves at the bottom. A tap closes it (see update()). The cover is drawn once,
// the spectrogram on every frame.
void MusicScreen::drawCoverFull(Canvas &c) {
  // The art is decoded on the first tap, which can take a second: until it is in RAM the
  // page shows the note. The old flag drew the page once and then only the spectrogram,
  // so the cover never appeared even after the decode finished.
  if (coverDrawn_ && dBigValid_ == gBValid) {
    drawSpectrogram(c);
    return;
  }
  coverDrawn_ = true;
  dBigValid_ = gBValid;
  const float top = Canvas::fromPxY(0);  // -44.9, the top of the panel
  const float side = COVER_FULL;         // the cover is square, centred, 112 FU
  const float x0 = (UiTheme::W - side) * 0.5f;
  // The whole glass first: the art leaves 8 FU on each side, and without this the header of
  // the normal page stayed visible in those strips (the page is not cleared: it draws on top).
  c.fillRect(0.0f, top, UiTheme::W, Canvas::fromPxY(SCREEN_H) - top, Paint(UiTheme::BG));
  if (gBValid && gB)
    c.blit565(x0, top, side, side, gB, BIG, BIG);
  else {
    c.fillRect(x0, top, side, side, Paint(UiTheme::ROW));
    UiKit::icon(c, UiKit::ICON_MUSIC, UiTheme::W * 0.5f, top + side * 0.5f, 14.0f, UiTheme::ACCENT, 0.8f);
  }
  // The title, over the bottom of the cover: it is what you are looking at. Centred but
  // cut to the glass: "Sfera Ebbasta - Bancomat" is 143 FU, and it used to lose a letter
  // at each end with nothing marking the cut.
  char title[48];
  titleAt(index_, title, sizeof(title));
  UiKit::elideTail(title, sizeof(title), UiTheme::W - 2.0f * UiTheme::MARGIN - 2.0f);
  c.fillRect(0.0f, top + side - 10.0f, UiTheme::W, 10.0f, Paint(UiTheme::BG, 0.55f));
  c.textCentered(UiTheme::W * 0.5f, top + side - 9.0f, title, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  drawSpectrogram(c);
}

int MusicScreen::pickNext(int step) {
  int n = WebService::musicCount();
  if (n <= 0) return -1;
  if (shuffle_ && n > 1) {
    // A different song every time (the list is short: a few retries are enough). The
    // hardware RNG is used on purpose: Arduino's random() is not seeded and repeats the
    // same sequence on every boot, which looks like "always the same next song".
    int pick = index_;
    for (int guard = 0; guard < 8 && pick == index_; guard++) pick = (int)(esp_random() % (uint32_t)n);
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
  // The full screen view follows too: its art belongs to the previous song, so the next
  // and previous buttons looked dead while the photo stayed on the old cover.
  gBOf[0] = 0;
  gBValid = false;
  coverDrawn_ = false;
  drawn_ = false;
  if (coverFull_) ensureBig();  // the new art (or the note icon if the song has none)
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
  // Paused and the arrows moved the selection to another song: OK starts THAT song.
  // It used to just resume whatever was loaded, so "pause, pick another, play" played
  // the old track.
  if (WebService::musicIsPaused() && index_ != currentIndex()) {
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

  // A song started from somewhere else (the web page, the assistant) becomes the
  // selection: the page must show what is playing, not the row it was left on. The
  // search runs only when the decoder reports a different file.
  if (wasPlaying_) {
    const char *cur = WebService::musicCurrentName();
    if (cur && *cur && strcmp(cur, curSeen_)) {
      snprintf(curSeen_, sizeof(curSeen_), "%s", cur);
      int n = WebService::musicCount();
      for (int i = 0; i < n; i++)
        if (!strcmp(WebService::musicNameAt(i), cur)) {
          if (index_ != i) {
            index_ = i;
            drawn_ = false;
          }
          break;
        }
    }
  } else {
    curSeen_[0] = 0;
  }

  if (s.gesture != G_TAP) return;
  // The glass button bar (its top is 89.9 FU) is the shell's: the tap that lands there
  // is the same press that fired KEY_LEFT/OK/RIGHT, and it must not also close the full
  // screen view (pressing "next" used to change the song AND leave the cover page).
  if (s.gestureY > 89.0f) return;

  // The full screen cover: a tap anywhere closes it.
  if (coverFull_) {
    coverFull_ = false;
    coverDrawn_ = false;
    drawn_ = false;
    return;
  }

  // Close (the cross in the header): the far right belongs to the counter, the glyph
  // lives in the gap between the title and it (72 FU +- 6).
  if (s.gestureX >= 66.0f && s.gestureX <= 79.0f && s.gestureY >= UiTheme::TOP &&
      s.gestureY <= UiTheme::TOP + UiTheme::HEADER_H) {
    close();
    return;
  }
  // The mode chip sits inside the body area, so it is tested first.
  const float chipX = 63.0f;  // where the page draws it (x + cover + 5)
  const float chipY = 0.0f;
  if (s.gestureX >= chipX && s.gestureX <= chipX + 57.0f && s.gestureY >= chipY && s.gestureY <= chipY + 13.0f) {
    setShuffle(!shuffle_);
    return;
  }

  // The full screen cover (with the live spectrogram): anywhere in the player body, the
  // art or the space beside it — "a tap on the picture or anywhere else" as the glass
  // reads. The header, the chip and the bottom bar are the only places that do not.
  if (s.gestureX >= UiTheme::MARGIN && s.gestureX <= UiTheme::W - UiTheme::MARGIN && s.gestureY >= -8.0f &&
      s.gestureY <= 44.0f) {
    coverFull_ = true;
    coverDrawn_ = false;
    drawn_ = false;
    ensureBig();
    return;
  }
}

// ---------------------------------------------------------------------------------
void MusicScreen::ensureLoaded(uint32_t nowMs) {
  // The art belongs to the SELECTED song, not only to the one that is playing: while
  // browsing with the arrows the cover must follow the row under the cursor. The file
  // is <track>.jpg, written by the decoder the first time the song is played.
  char cover[96] = {0};
  const char *path = WebService::musicPathAt(index_);
  if (path && path[0]) {
    int dot = (int)strlen(path);
    while (dot > 0 && path[dot - 1] != '.') dot--;
    // dot is one past the dot: keep the base only (see ensureBig).
    if (dot > 1) snprintf(cover, sizeof(cover), "%.*s.jpg", dot - 1, path);
  }
  if (!cover[0]) return;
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
      uint16_t *th = thumbBuf();
      if (th && w > 0 && h > 0 && w <= THUMB && h <= THUMB && need <= sizeof(uint16_t) * THUMB * THUMB) {
        memset(th, 0, sizeof(uint16_t) * THUMB * THUMB);
        ok = (tf.read((uint8_t *)th, need) == need);
      }
    }
    tf.close();
    // The cover is cached only when it was actually read: a failure here means the SD was
    // busy (the decoder is streaming the song), and marking it "done" made the art appear
    // only when the song was paused — which is exactly what was seen on the glass.
    if (ok) {
      gThumbOf[0] = 0;
      snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
    }
    gThumbValid = ok;
    return;
  }

  // 2) no cache yet: decode the JPEG here, on the glass. This is the 91a909c
  //    behaviour: the decoder task must never read the cover, or the audio stutters.
  File f = SD_MMC.open(cover);
  if (!f) {
    // No art for this song (never played, or no embedded cover): remember it so the
    // page does not retry the SD twice a second while the user browses, and clear the
    // flag so the previous song's cover is not shown for this one.
    gThumbValid = false;
    snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
    return;
  }
  uint32_t len = f.size();
  if (len == 0 || len > 512u * 1024) {
    // Not a cover we can decode: remember it, so this file is not retried forever.
    f.close();
    gThumbOf[0] = 0;
    snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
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
  // Only a decoded cover is "done": a partial read (the SD busy with the song) leaves the
  // flag clear and the next draw retries (throttled to twice a second).
  if (gThumbValid) {
    gThumbOf[0] = 0;
    snprintf(gThumbOf, sizeof(gThumbOf), "%s", cover);
  }
  if (!gThumbValid) return;
    return;
  }
  gThumbValid = AmoledLcd::decodeThumb(buf, rd, thumbBuf(), THUMB, THUMB);
  // The full screen cover: the same JPEG at 128x128, decoded while the buffer is
  // already in hand. Opening the big view then costs a 32 KB read, not a decode on
  // the glass (which froze the frame for seconds).
  if (gThumbValid) {
    if (!gB) gB = (uint16_t *)ps_malloc((size_t)BIG * BIG * 2);
    if (gB) {
      int bw = 0, bh = 0;
      if (AmoledLcd::decodeThumb(buf, rd, gB, BIG, BIG, &bw, &bh)) {
        char big[96];
        bigPathOf(cover, big, sizeof(big));
        gBOf[0] = 0;
        snprintf(gBOf, sizeof(gBOf), "%s", cover);
        gBValid = true;
        bigWrite(big);
      }
    }
  }
  free(buf);
  if (!gThumbValid) return;

  // Write the cache so the next opening of this song is instant.
  File o = SD_MMC.open(thumb, "w");
  if (!o) return;
  uint8_t hdr[8] = {'V', 'T', 'H', '1', (uint8_t)(THUMB & 0xFF), (uint8_t)(THUMB >> 8), (uint8_t)(THUMB & 0xFF),
                    (uint8_t)(THUMB >> 8)};
  o.write(hdr, 8);
  o.write((uint8_t *)thumbBuf(), (size_t)THUMB * THUMB * 2);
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
  // The full screen cover: the art on the whole width, the live spectrogram in the
  // space it leaves at the bottom. A tap closes it (see update()).
  if (coverFull_) {
    drawCoverFull(c);
    return;
  }

  int count = WebService::musicCount();
  bool playing = WebService::musicIsPlaying();
  bool paused = WebService::musicIsPaused();
  int vol = cfg_ ? cfg_->mp3Volume : 0;

  // The title first: the full redraw also depends on it (the tag arrives from the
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
  // The page, top to bottom (face units; the panel is 128 x 155.8 and the button bar
  // starts at 89.9):
  //   title       -24   TEXT_LG, one or two lines
  //   cover       -10   52 FU = 150 px: the art is what the page is for
  //   progress     48
  //   times      52.5
  //   volume       62
  //   footer       82   (UiTheme::FOOTER_Y)
  const float titleY = headerEnd + 2.0f;                     // the song title, at the top
  const float cov = 52.0f;                                   // the art, big: tap it for full screen
  const float cy0 = -8.0f;                                   // the cover, clear of a second title line
  const float py = 48.0f;                                    // progress, under the cover
  const float vy = 62.0f;                                    // volume, clear of the times

  if (full) {
    UiKit::beginPage(c);
    char counter[16];
    snprintf(counter, sizeof(counter), "%d/%d", count ? index_ + 1 : 0, count);
    UiKit::header(c, "MP3", counter);
    // Close, in the free gap between the title ("MP3", ends at 40 FU) and the counter
    // (starts at 80-86 FU). It used to be drawn at a negative x, off the glass, and the
    // far-right spot is the counter's.
    const float ch = 72.0f;
    c.thickLine(ch - 3.0f, -37.0f, ch + 3.0f, -31.0f, 1.1f, Paint(UiTheme::MUTED));
    c.thickLine(ch - 3.0f, -31.0f, ch + 3.0f, -37.0f, 1.1f, Paint(UiTheme::MUTED));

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
    const float lh = Canvas::textHeight(UiTheme::TEXT_MD);
    c.text(x, titleY, l1, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
    if (l2[0]) c.text(x, titleY + lh + 1.0f, l2, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));

    // ---- cover: a tap here opens the full screen view
    uint16_t *th = thumbBuf();
    if (gThumbValid && th) {
      c.fillRoundRect(x - 1.0f, cy0 - 1.0f, cov + 2.0f, cov + 2.0f, 3.0f, Paint(UiTheme::LINE));
      c.blit565(x, cy0, cov, cov, th, THUMB, THUMB);
    } else if (!gThumbValid) {
      c.fillRoundRect(x, cy0, cov, cov, 3.0f, Paint(UiTheme::ROW));
      UiKit::icon(c, UiKit::ICON_MUSIC, x + cov * 0.5f, cy0 + cov * 0.5f, cov * 0.30f, UiTheme::ACCENT, 0.9f);
    }

    // ---- state and mode chip, next to the cover
    const float tx = x + cov + 5.0f;
    // "in riproduzione" is 80 FU: it ran off the right edge of the glass. Next to a
    // 52 FU cover only ~9 characters fit, so the state is one short word.
    const char *state = playing ? (paused ? "pausa" : "suona") : "fermo";
    c.text(tx, cy0 + 1.0f, state, UiTheme::TEXT_MD,
           Paint(playing ? (paused ? UiTheme::WARN : UiTheme::OK) : UiTheme::MUTED));
    c.fillRoundRect(tx, cy0 + 10.0f, 57.0f, 13.0f, 3.0f, Paint(UiTheme::ROW));
    UiKit::icon(c, shuffle_ ? UiKit::ICON_SHUFFLE : UiKit::ICON_MUSIC, tx + 7.5f, cy0 + 16.5f, 3.8f,
                shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED);
    c.text(tx + 14.0f, cy0 + 13.0f, shuffle_ ? "CASUALE" : "LINEARE", UiTheme::TEXT_MD,
           Paint(shuffle_ ? UiTheme::ACCENT : UiTheme::MUTED));

    // ---- volume (its own, not the face one)
    c.text(x, vy, "VOL", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
    // The bar starts after the label: "VOL" is 17 FU wide, x + 14 put it under the "L".
    UiKit::bar(c, x + 19.0f, vy + 0.9f, w - 45.0f, 5.0f, vol / 100.0f, UiTheme::OK);
    char vt[8];
    snprintf(vt, sizeof(vt), "%d%%", vol);
    c.text(x + w - Canvas::textWidth(vt, UiTheme::TEXT_MD), vy, vt, UiTheme::TEXT_MD, Paint(UiTheme::OK));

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
  // The knob is 2.2 FU across and the bar 3: clear a slightly taller strip first, or the
  // old knob leaves a trail of dots in front of the fill as the song plays.
  c.fillRect(x - 1.0f, py - 1.2f, w + 2.0f, 5.6f, Paint(UiTheme::BG));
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
  // The clear must cover the whole string: a fixed 16 FU covered "3:0" only, and every
  // second the new digit was drawn over the old one in the last cell until it was a
  // solid white block.
  float tw1 = Canvas::textWidth(t1, UiTheme::TEXT_MD);
  c.fillRect(x - 0.5f, py + 4.2f, tw1 + 1.0f, 8.0f, Paint(UiTheme::BG));
  c.text(x, py + 5.0f, t1, UiTheme::TEXT_MD, Paint(UiTheme::TEXT));
  float tw = Canvas::textWidth(t2, UiTheme::TEXT_MD);
  c.fillRect(x + w - tw - 0.5f, py + 4.2f, tw + 1.0f, 8.0f, Paint(UiTheme::BG));
  c.text(x + w - tw, py + 5.0f, t2, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));

  // The same footer as every other page: the action, then "hold: home". A paused song
  // resumes on OK, so the hint is "play", not "pausa".
  UiKit::footer(c, (playing && !paused) ? "ok: pausa" : "ok: play");
}
