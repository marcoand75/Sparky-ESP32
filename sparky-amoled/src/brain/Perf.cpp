#include "Perf.h"
#include <esp_heap_caps.h>

#include <Arduino.h>
#include <stdio.h>

namespace {

const char *const NAMES[Perf::S_COUNT] = {"sensors", "brain", "face", "web", "ui", "push", "decode", "draw", "sdread"};

uint32_t acc_[Perf::S_COUNT];
uint32_t max_[Perf::S_COUNT];
uint32_t cnt_[Perf::S_COUNT];
uint32_t frameAcc_ = 0, frameMax_ = 0, frames_ = 0;
uint32_t lastPrint_ = 0;

}  // namespace

namespace Perf {

void begin() {
  for (int i = 0; i < S_COUNT; i++) {
    acc_[i] = max_[i] = cnt_[i] = 0;
  }
  frameAcc_ = frameMax_ = frames_ = 0;
  lastPrint_ = millis();
}

void add(Slot s, uint32_t us) {
  if (s >= S_COUNT) return;
  acc_[s] += us;
  cnt_[s]++;
  if (us > max_[s]) max_[s] = us;
}

void frame(uint32_t us) {
  frameAcc_ += us;
  frames_++;
  if (us > frameMax_) frameMax_ = us;
}

void tick(uint32_t nowMs) {
  if ((uint32_t)(nowMs - lastPrint_) < 5000) return;
  lastPrint_ = nowMs;
  char line[192];
  report(line, sizeof(line));
  Serial.println(line);
  begin();
}

void report(char *out, int n) {
  if (frames_ == 0) {
    snprintf(out, n, "perf: no frames yet");
    return;
  }
  int p = 0;
  p += snprintf(out + p, n - p, "perf: frame avg %u us max %u us (%u fps) |", (unsigned)(frameAcc_ / frames_),
                (unsigned)frameMax_, (unsigned)(1000000UL / (frameAcc_ / frames_)));
  for (int i = 0; i < S_COUNT; i++) {
    if (cnt_[i] == 0) continue;
    p += snprintf(out + p, n - p, " %s %u/%u", NAMES[i], (unsigned)(acc_[i] / cnt_[i]), (unsigned)max_[i]);
  }
  snprintf(out + p, n - p, " (us avg/max) | heap %u largest %u", (unsigned)ESP.getFreeHeap(),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
}

}  // namespace Perf