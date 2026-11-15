#include "StreamScreen.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "../media/CameraStream.h"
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

void StreamScreen::open() {
  open_ = true;
  drawn_ = false;
  playing_ = false;
  if (!cfg_ || cursor_ >= cfg_->streamCount) cursor_ = 0;
}

void StreamScreen::close() {
  if (playing_) stopPlay();
  open_ = false;
  drawn_ = false;
}

void StreamScreen::select(int i) {
  if (!cfg_ || i < 0 || i >= cfg_->streamCount) return;
  cursor_ = i;
  dErr_ = false;
  drawn_ = false;
}

void StreamScreen::move(int d) {
  if (!cfg_ || cfg_->streamCount == 0) return;
  int i = cursor_ + (d > 0 ? 1 : -1);
  if (i < 0) i = 0;
  if (i >= cfg_->streamCount) i = cfg_->streamCount - 1;
  if (i == cursor_) return;
  cursor_ = i;
  dErr_ = false;
  drawn_ = false;
}

void StreamScreen::play() {
  if (!cfg_ || cursor_ < 0 || cursor_ >= cfg_->streamCount) return;
  const StreamSrc &s = cfg_->streams[cursor_];
  if (CameraStream::start(s.url, s.user, s.pass)) {
    playing_ = true;
    dFrames_ = 0;
    playAt_ = millis();  // the press that started it must not stop it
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
  if (!cfg_) return -1;
  for (int i = 0; i < cfg_->streamCount; i++) {
    float y0 = kTop + i * kPitch;
    if (y >= y0 && y < y0 + kRowH) return i;
  }
  return -1;
}

void StreamScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;
  if (playing_) {
    // Any input stops the stream — but not the press that started it: the key and this
    // update run in the same frame, and without the grace window the stream stopped one
    // frame after "OK" (the log said "stream: STRADA -> ..." then "stream: stopped").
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
  if (s.gesture == G_TAP) {
    int r = rowAt(s.gestureY);
    if (r >= 0) {
      cursor_ = r;
      play();  // tap on a row opens the camera, like KEY_OK
      drawn_ = false;
    }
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
  int n = cfg_ ? cfg_->streamCount : 0;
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
    c.textCentered(UiTheme::W * 0.5f, 22.0f, "in config.json", UiTheme::TEXT_MD, Paint(UiTheme::MUTED));
  } else {
    for (int i = 0; i < n && i < 6; i++) {
      float y = kTop + i * kPitch;
      bool sel = (i == cursor_);
      char host[40];
      hostOf(cfg_->streams[i].url, host, sizeof(host));
      UiKit::listRow(c, UiTheme::MARGIN, y, UiTheme::W - 2 * UiTheme::MARGIN, kRowH, cfg_->streams[i].name,
                     host, sel, UiKit::ICON_NONE, UiTheme::MUTED);
    }
  }
  UiKit::footer(c, "ok: apri");
}
