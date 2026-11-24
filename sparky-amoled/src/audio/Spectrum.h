// Realtime spectrum of what the MP3 decoder is pushing to the speaker.
//
// The decoder task feeds the samples (16 kHz mono); a bank of Goertzel filters
// gives 20 log-spaced bands over a 64 ms window, and the last 40 windows are kept
// as a waterfall so the glass can draw a scrolling spectrogram. No FFT, no DSP
// library: 20 bands x 1024 samples is ~20k operations per window, nothing.
#ifndef AUDIO_SPECTRUM_H
#define AUDIO_SPECTRUM_H

#include <stddef.h>
#include <stdint.h>

namespace Spectrum {

constexpr int BANDS = 20;  // 60 Hz .. 7 kHz, log spaced
constexpr int COLS = 40;   // 40 x 64 ms = 2.5 s of history

void begin();
// Called from the decoder task with the PCM that goes to the speaker.
void push(const int16_t *pcm, size_t n);
// The current band levels, 0..1 (already smoothed).
void bands(float *out);
// The waterfall: BANDS x COLS bytes, row = band, column = time (see head()).
void history(uint8_t *out);
// Index of the next column to write (the newest is head()-1).
int head();
bool ready();

}  // namespace Spectrum

#endif