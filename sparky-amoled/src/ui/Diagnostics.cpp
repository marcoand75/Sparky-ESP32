#include "Diagnostics.h"

#include <Arduino.h>
#include <stdio.h>
#include <string.h>

#include "../../Config.h"
#include "../VersionCompat.h"
#include "../audio/AudioIo.h"
#include "../audio/Codec.h"
#include "../core/I18n.h"
#include "../net/Net.h"
#include "UiKit.h"
#include "UiTheme.h"

#ifndef EMULATOR
#include <esp_system.h>
#endif

// ---------------------------------------------------------------------------------
void DiagnosticsScreen::open() {
  open_ = true;
  dSecond_ = -1;
  cursor_ = 0;
  scroll_ = 0;
  rebuild(millis());
}

// ---------------------------------------------------------------------------------
void DiagnosticsScreen::rebuild(uint32_t nowMs) {
  count_ = 0;
  char v[20];

  auto put = [&](const char *label, const char *value, Rgb color) {
    if (count_ >= MAX_CHECKS) return;
    checks_[count_].label = label;
    snprintf(checks_[count_].value, sizeof(checks_[count_].value), "%.19s", value ? value : "-");
    checks_[count_].color = color;  // Rgb is 24-bit: a uint8_t truncation left 0x0000BE
    count_++;
  };

  // ---- display / touch
  put("Display", src_.displayOk ? "368x448" : T(Str::NO), src_.displayOk ? UiTheme::OK : UiTheme::ERR);
  put("Touch", touchSeen_ ? "ok" : T(Str::WAITING), touchSeen_ ? UiTheme::OK : UiTheme::WARN);

  // ---- audio
  if (src_.audio) {
    uint32_t wr = AudioIo::writtenFrames();
    uint32_t to = AudioIo::writeTimeouts();
    // The timeouts only matter when there are some: "2848012" fits the row, while
    // "2848012 / 0" (and anything longer) was cut to "..8480 / 0".
    if (to)
      snprintf(v, sizeof(v), "%u/%u", (unsigned)wr, (unsigned)to);
    else
      snprintf(v, sizeof(v), "%u", (unsigned)wr);
    put(T(Str::DIAG_OUT), v, to ? UiTheme::WARN : (wr ? UiTheme::OK : UiTheme::MUTED));

    uint32_t rd = AudioIo::readFrames();
    uint32_t peak = AudioIo::peakSample();
    snprintf(v, sizeof(v), "%u", (unsigned)peak);
    put(T(Str::DIAG_MIC), v, rd ? UiTheme::OK : UiTheme::WARN);
  }
  if (src_.codec) {
    uint8_t reg = src_.codec->readReg(0x32);  // DAC volume
    snprintf(v, sizeof(v), "0x%02X", (unsigned)reg);
    put("Codec ES8311", v, reg == 0xFF ? UiTheme::ERR : UiTheme::OK);
    snprintf(v, sizeof(v), "%u %%", (unsigned)src_.codec->volume());
    put("Volume", v, src_.codec->paOn() ? UiTheme::OK : UiTheme::MUTED);
  }

  // ---- storage
  if (src_.sdMounted && src_.sdMb) {
    snprintf(v, sizeof(v), "%u MB", (unsigned)src_.sdMb);
    put("SD card", v, UiTheme::OK);
  } else {
    put("SD card", T(Str::ABSENT), UiTheme::WARN);
  }
  if (src_.fsMounted) {
    snprintf(v, sizeof(v), "%u KB", (unsigned)src_.fsKb);
    put("Flash", v, UiTheme::OK);
  } else {
    put("Flash", T(Str::NOT_MOUNTED), UiTheme::WARN);
  }

  // ---- network: the same four states as the badge, plus the retry counter
  {
    const char *st = Net::state() == NetState::CONNECTED   ? "connected"
                     : Net::state() == NetState::CONNECTING ? "connecting"
                     : Net::state() == NetState::SCANNING   ? "searching"
                     : Net::state() == NetState::FAILED     ? "fail"
                                                            : "idle";
    Rgb col = Net::state() == NetState::CONNECTED ? UiTheme::OK
              : Net::state() == NetState::FAILED    ? UiTheme::ERR
                                                    : UiTheme::WARN;
    // The counters are single bytes: %hhu keeps the worst case at 3 digits, so the
    // line cannot overflow the 24-byte buffer (and the compiler can prove it).
    uint8_t att = (uint8_t)Net::attempts();
    uint8_t max = (uint8_t)Net::maxAttempts();
    if (Net::connected()) {
      snprintf(v, sizeof(v), "%.10s %d dBm", st, (int)Net::rssi());
    } else if (Net::state() == NetState::FAILED) {
      snprintf(v, sizeof(v), "%.10s (%hhu/%hhu)", st, att, max);
    } else {
      snprintf(v, sizeof(v), "%.10s %hhu/%hhu", st, att, max);
    }
    put("Wi-Fi", v, col);
    if (Net::connected()) put("IP", Net::ip(), UiTheme::OK);
  }

  // ---- sensors
  const SensorState *s = src_.sensors;
  if (s) {
    if (s->battery.valid) {
      snprintf(v, sizeof(v), "%u%% %umV", (unsigned)s->battery.percent, (unsigned)s->battery.millivolts);
      put(T(Str::DIAG_BATT), v, s->battery.charging ? UiTheme::OK : (s->battery.low ? UiTheme::ERR : UiTheme::OK));
    } else {
      put(T(Str::DIAG_BATT), s->battery.usbPresent ? "usb" : T(Str::NO), UiTheme::MUTED);
    }
    if (s->climateValid) {
      snprintf(v, sizeof(v), "%.1f C", s->tempC);
      put(T(Str::DIAG_TEMP), v, UiTheme::OK);
    } else {
      put(T(Str::DIAG_TEMP), "n/d", UiTheme::MUTED);
    }
    if (s->rtcValid) {
      snprintf(v, sizeof(v), "%02u:%02u", (unsigned)s->clock.hour, (unsigned)s->clock.minute);
      put(T(Str::DIAG_CLOCK), v, UiTheme::OK);
    } else {
      put(T(Str::DIAG_CLOCK), T(Str::UNREAD), UiTheme::WARN);
    }
  }

  // ---- memory / uptime
#ifndef EMULATOR
  uint32_t heap = (uint32_t)esp_get_free_heap_size() / 1024;
  uint32_t big = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
  snprintf(v, sizeof(v), "%u KB", (unsigned)heap);
  put(T(Str::INFO_FREE_RAM), v, heap > 40 ? UiTheme::OK : UiTheme::WARN);
  snprintf(v, sizeof(v), "%u KB max", (unsigned)big);
  put(T(Str::DIAG_BLOCK), v, UiTheme::OK);
#endif

  uint32_t up = nowMs - src_.bootMs;
  snprintf(v, sizeof(v), "%um %02us", (unsigned)(up / 60000), (unsigned)((up / 1000) % 60));
  put(T(Str::INFO_UPTIME), v, UiTheme::MUTED);
  put("Firmware", BUILD_VERSION, UiTheme::MUTED);
}

// ---------------------------------------------------------------------------------
void DiagnosticsScreen::update(const SensorState &s, uint32_t nowMs) {
  if (!open_) return;
  if (s.touching || s.gesture != G_NONE) touchSeen_ = true;

  if (s.gesture == G_SWIPE_UP || s.gesture == G_SWIPE_DOWN) {
    if ((uint32_t)(nowMs - lastSwipeMs_) >= UiTheme::SWIPE_COOLDOWN_MS) {
      lastSwipeMs_ = nowMs;
      move(s.gesture == G_SWIPE_UP ? 1 : -1);
    }
    return;
  }
  if (s.gesture == G_TAP) {
    int i = rowAt(s.gestureY);
    if (i >= 0 && i != cursor_) {
      cursor_ = i;
      dSecond_ = -1;
    }
  }
  // Refresh the numbers once a second: they are live values.
  if ((uint32_t)(nowMs - lastBuildMs_) >= 1000) {
    lastBuildMs_ = nowMs;
    rebuild(nowMs);
  }
}

void DiagnosticsScreen::move(int d) {
  if (count_ <= 0) return;
  cursor_ = (cursor_ + d + count_) % count_;
  ensureCursorVisible();
  dSecond_ = -1;  // redraw cursor immediately instead of waiting up to 1 s
}

int DiagnosticsScreen::rowAt(float y) const {
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;
  for (int i = scroll_; i < count_; i++) {
    float y0 = top + (i - scroll_) * pitch;
    if (y0 + UiTheme::ROW_H > UiTheme::LIST_BOTTOM) break;
    if (y >= y0 && y < y0 + UiTheme::ROW_H) return i;
  }
  return -1;
}

void DiagnosticsScreen::ensureCursorVisible() {
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;
  const float room = (UiTheme::LIST_BOTTOM - 2.0f) - top;
  int perPage = (int)(room / pitch);
  if (perPage < 1) perPage = 1;
  if (cursor_ < scroll_) scroll_ = cursor_;
  if (cursor_ >= scroll_ + perPage) scroll_ = cursor_ - perPage + 1;
}

// ---------------------------------------------------------------------------------
void DiagnosticsScreen::draw(Canvas &c, uint32_t nowMs) {
  // The values are rebuilt once a second: the page only needs one draw per second.
  int sec = (int)(nowMs / 1000);
  if (dSecond_ == sec) return;
  dSecond_ = sec;
  UiKit::beginPage(c);

  char counter[16];
  snprintf(counter, sizeof(counter), "%d/%d", count_ ? cursor_ + 1 : 0, count_);
  UiKit::header(c, T(Str::TITLE_DIAG), counter);

  const float x = UiTheme::MARGIN;
  const float w = UiTheme::W - 2.0f * UiTheme::MARGIN;
  const float top = UiTheme::TOP + UiTheme::HEADER_H + 3.0f;
  const float pitch = UiTheme::ROW_H + UiTheme::ROW_GAP;

  for (int i = 0; i < count_; i++) {
    int row = i - scroll_;
    if (row < 0) continue;
    float y = top + row * pitch;
    if (y > UiTheme::LIST_BOTTOM - UiTheme::ROW_H) break;
    UiKit::statusRow(c, x, y, w, UiTheme::ROW_H, checks_[i].label, checks_[i].value, checks_[i].color, i == cursor_);
  }

  UiKit::footer(c);
}