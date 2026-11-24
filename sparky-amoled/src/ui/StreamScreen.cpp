#include "StreamScreen.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "../media/CameraStream.h"
#include "../app/Config.h"
#include "UiKit.h"
#include "UiTheme.h"

StreamScreen streamScreen;

namespace {
const float kTop = UiTheme::TOP + UiTheme::HEADER_H + 4.0f;
const float kPitch = UiTheme::ROW_H + 1.0f;
const float kRowH = UiTheme::ROW_H;

void hostOf(const char *url, char *out, int n) {
  const char *p = url;
  if (!strncmp(p, "https://", 8)) p += 8;
  else if (!strncmp(p, "http://", 7)) p += 7;
  int k = 0;
  while (*p && *p != '/' && k < n - 1) out[k++] = *p++;
  out[k] = 0;
  if (!k) snprintf(out, n, "-");
}
}  // namespace

void StreamScreen::begin() {
  // The camera list is loaded by open(): a page that is never opened keeps no store in
  // RAM at all.
  drawn_ = false;
}

void StreamScreen::open() {
  open_ = true;
  drawn_ = false;
  playing_ = false;
  scroll_ = 0;
  // The camera list is needed now: one small read, kept in PSRAM while the page is open.
  if (!streams_) {
    streams_ = (StreamStore *)Config::allocStore(sizeof(StreamStore));
    if (streams_) Config::loadStreams(*streams_);
    else Serial.println("stream: out of memory for the list");
  }
  if (!streams_ || cursor_ >= streams_->streamCount) cursor_ = 0;
}

void StreamScreen::close() {
  if (playing_) stopPlay();
  open_ = false;
  drawn_ = false;
  // The page is closed: the list is not needed until the next open.
  if (streams_) {
    free(streams_);
    streams_ = nullptr;
  }
}

void StreamScreen::select(int i) {
  if (!streams_ || i < 0 || i >= streams_->streamCount) return;
  cursor_ = i;
  dErr_ = false;
  drawn_ = false;
}

void StreamScreen::move(int d) {
  if (!streams_ || streams_->streamCount == 0) return;
  int i = cursor_ + (d > 0 ? 1 : -1);
  if (i < 0) i = 0;
  if (i >= streams_->streamCount) i = streams_->streamCount - 1;
  if (i == cursor_) return;
  cursor_ = i;
  dErr_ = false;
  drawn_ = false;
}

void StreamScreen::play() {
  if (!streams_ || cursor_ < 0 || cursor_ >= streams_->streamCount) return;
  const StreamSrc &s = streams_->streams[cursor_];
  if (CameraStream::start(s.url, s.user, s.pass)) {
    playing_ = true;
    touchStarted_ = true;  // the press that started it must not stop it
    dFrames_ = 0;
    playAt_ = millis();
    drawn_ = false;
    Serial.printf("stream: %s -> %s\n", s.name, s.url);
  } else {
    // Say why instead of doing nothing: "memoria", "task ko", "url errata".
    snprintf(dStatus_, sizeof(dStatus_), "%s", CameraStream::status());
    dErr_ = true;
    drawn_ = false;
    Serial.printf("stream: %s non parte (%s)\n", s.name, CameraStream::status());
  }
}

void StreamScreen::stopPlay() {
  if (!playing_) return;
  CameraStream::stop();
  playing_ = false;
  drawn_ = false;
  Serial.println("stream: stopped");
}

int StreamScreen::rowAt(float y) {
  if (!streams_) return -1;
  for (int i = scroll_; i < streams_->streamCount; i++) {
    float y0 = kTop + (i - scroll_) * kPitch;
    if (y >= y0 && y < y0 + kRowH) return i;
  }
  return -1;
}

void StreamScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;
  if (playing_) {
    // If the stream was started by a touch/button, ignore the release of that
    // finger. Without this the stream stopped one frame after "OK" (the log
    // said "stream: STRADA -> ..." then "stream: stopped").
    if (touchStarted_) {
      if (!s.touching) {
        // Finger released (or was never down for web play): clear the flag.
        touchStarted_ = false;
      }
      // While the finger is still down or just released, don't stop.
      return;
    }
    // After the grace window, any touch or gesture stops the stream.
    if ((uint32_t)(nowMs - playAt_) > 400 && (s.touching || s.gesture != G_NONE)) {
      stopPlay();
      return;
    }
    // The stream ends by itself (the camera dropped): go back to the list.
    if (!CameraStream::active()) {
      playing_ = false;
      drawn_ = false;
    }
    return;
  }
  // A tap OR a short stroke on a row opens the camera: on a real touchscreen a
  // "tap" often drifts a few pixels and is classified G_STROKE, not G_TAP.
  if (s.gesture == G_TAP || s.gesture == G_STROKE) {
    int r = rowAt(s.gestureY);
    if (r >= 0) {
      cursor_ = r;
      play();  // same as KEY_OK on the centre button
      drawn_ = false;
    }
  }
  // A swipe up/down scrolls the selection (like the side buttons).
  else if (s.gesture == G_SWIPE_UP || s.gesture == G_SWIPE_DOWN) {
    move(s.gesture == G_SWIPE_UP ? 1 : -1);
  }
}

void StreamScreen::draw(Canvas &c, uint32_t nowMs) {
  if (!open_) return;

  if (playing_) {
    const uint16_t *px = CameraStream::pixels();
    uint32_t n = CameraStream::frames();
    const char *st = CameraStream::status();
    if (px && n > 0 && n != dFrames_) {
      dFrames_ = n;
      // Full screen, no chrome: the frame is 368x448 already.
      float y0 = Canvas::fromPxY(0.0f);
      float y1 = Canvas::fromPxY((float)SCREEN_H);
      c.blit565Region(0.0f, y0, UiTheme::W, y1 - y0, px, SCREEN_W, 0, 0, SCREEN_W, SCREEN_H);
      return;  // the shell pushes this frame
    }
    if (px && n > 0) return;  // same frame: nothing to draw
    // No frame yet: the connecting card.
    if (drawn_ && !strcmp(dStatus_, st)) return;
    drawn_ = true;
    snprintf(dStatus_, sizeof(dStatus_), "%s", st);
    UiKit::beginPage(c);
    UiKit::header(c, "CAMERA");
    char line[48];
    snprintf(line, sizeof(line), "%s", st);
    c.textCentered(UiTheme::W * 0.5f, 20.0f, line, UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
    UiKit::footer(c, "tap: stop");
    return;
  }

  if (drawn_) return;
  drawn_ = true;
  UiKit::beginPage(c);
  int n = streams_ ? streams_->streamCount : 0;
  char right[12];
  snprintf(right, sizeof(right), "%d", n);
  UiKit::header(c, "CAMERA", right);
  if (dErr_) {
    char msg[32];
    snprintf(msg, sizeof(msg), "%s", dStatus_[0] ? dStatus_ : "non parte");
    c.text(UiTheme::MARGIN, -22.0f, msg, UiTheme::TEXT_MD, Paint(UiTheme::ERR));
  }
  if (!n) {
    c.textCentered(UiTheme::W * 0.5f, 10.0f, "nessuno stream", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
    c.textCentered(UiTheme::W * 0.5f, 22.0f, "in /streams.json", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  } else {
    // Keep the cursor visible: scroll the list so the selected row is on screen.
    if (cursor_ < scroll_) scroll_ = cursor_;
    if (cursor_ >= scroll_ + 6) scroll_ = cursor_ - 5;
    if (scroll_ < 0) scroll_ = 0;
    for (int i = scroll_; i < n && i < scroll_ + 6; i++) {
      float y = kTop + (i - scroll_) * kPitch;
      bool sel = (i == cursor_);
      char host[40];
      hostOf(streams_->streams[i].url, host, sizeof(host));
      UiKit::listRow(c, UiTheme::MARGIN, y, UiTheme::W - 2 * UiTheme::MARGIN, kRowH, streams_->streams[i].name,
                     host, sel, UiKit::ICON_NONE, UiTheme::MUTED);
    }
  }
  UiKit::footer(c, "ok: apri");
}
