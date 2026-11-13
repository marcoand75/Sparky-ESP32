#include "Spectrum.h"

#include <math.h>
#include <string.h>

namespace {

constexpr int WIN = 1024;  // 64 ms at 16 kHz

float win_[WIN];
int winN_ = 0;

float coeff_[Spectrum::BANDS];
float s1_[Spectrum::BANDS];
float s2_[Spectrum::BANDS];
float level_[Spectrum::BANDS];

uint8_t hist_[Spectrum::BANDS * Spectrum::COLS];  // [band][col]
int col_ = 0;
int filled_ = 0;
bool started_ = false;

void compute() {
  for (int b = 0; b < Spectrum::BANDS; b++) {
    s1_[b] = 0.0f;
    s2_[b] = 0.0f;
  }
  for (int i = 0; i < WIN; i++) {
    const float x = win_[i];
    for (int b = 0; b < Spectrum::BANDS; b++) {
      const float s = x + coeff_[b] * s1_[b] - s2_[b];
      s2_[b] = s1_[b];
      s1_[b] = s;
    }
  }
  const float norm = 1.0f / ((float)WIN * 0.5f);
  for (int b = 0; b < Spectrum::BANDS; b++) {
    float p = s1_[b] * s1_[b] + s2_[b] * s2_[b] - coeff_[b] * s1_[b] * s2_[b];
    if (p < 0.0f) p = 0.0f;
    float mag = sqrtf(p) * norm;
    float v = sqrtf(mag);  // perceptual: the low bands are always the loudest
    if (v > 1.0f) v = 1.0f;
    // Peak with a short fall: the bars bounce, they do not blink.
    level_[b] = v > level_[b] ? v : level_[b] * 0.80f + v * 0.20f;
  }
  const int c = col_;
  for (int b = 0; b < Spectrum::BANDS; b++) {
    int v = (int)(level_[b] * 255.0f + 0.5f);
    if (v > 255) v = 255;
    hist_[b * Spectrum::COLS + c] = (uint8_t)v;
  }
  col_ = (col_ + 1) % Spectrum::COLS;
  if (filled_ < Spectrum::COLS) filled_++;
}

}  // namespace

void Spectrum::begin() {
  memset(win_, 0, sizeof(win_));
  winN_ = 0;
  memset(level_, 0, sizeof(level_));
  memset(hist_, 0, sizeof(hist_));
  col_ = 0;
  filled_ = 0;
  for (int b = 0; b < BANDS; b++) {
    // 60 Hz .. 7 kHz, logarithm spaced: the eye reads it like a musical spectrum.
    const float f = 60.0f * powf(7000.0f / 60.0f, (float)b / (float)(BANDS - 1));
    const float w = 2.0f * (float)M_PI * f / 16000.0f;
    coeff_[b] = 2.0f * cosf(w);
    s1_[b] = 0.0f;
    s2_[b] = 0.0f;
  }
  started_ = true;
}

void Spectrum::push(const int16_t *pcm, size_t n) {
  if (!started_ || !pcm) return;
  for (size_t i = 0; i < n; i++) {
    win_[winN_++] = (float)pcm[i] * (1.0f / 32768.0f);
    if (winN_ == WIN) {
      compute();
      winN_ = 0;
    }
  }
}

void Spectrum::bands(float *out) {
  if (!out) return;
  for (int i = 0; i < BANDS; i++) out[i] = level_[i];
}

void Spectrum::history(uint8_t *out) {
  if (!out) return;
  memcpy(out, hist_, sizeof(hist_));
}

int Spectrum::head() { return col_; }

bool Spectrum::ready() { return started_; }