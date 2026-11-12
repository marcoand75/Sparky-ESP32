// The I2S bus for ES8311: standard stereo stream out to the DAC and mono stream in from the ADC,
// both at AUDIO_RATE (16 kHz) and 16 bit. Also supports TDM 4-channel input from ES7210 microphones.
#ifndef AUDIO_AUDIOIO_H
#define AUDIO_AUDIOIO_H

#include <stddef.h>
#include <stdint.h>

class AudioIo {
 public:
  bool begin();
  // Reads `frames` frames of 1 sample (mono microphone). Blocks until they arrive.
  size_t readMono(int16_t *out, size_t frames);
  // Reads `frames` frames of 4 TDM slots (dual microphones + 2 unused).
  // Each frame has 4 int16_t samples. Blocks until they arrive.
  size_t read4(int16_t *out4, size_t frames);
  // Plays mono samples (copied to both channels for stereo output). Blocks while the DMA queue is full.
  size_t writeMono(const int16_t *mono, size_t n);
  // Diagnostics: frames accepted by the I2S DMA and how many writes timed out.
  static uint32_t writtenFrames();
  static uint32_t writeTimeouts();
  bool ok() const { return ok_; }

 private:
  bool ok_ = false;
};

#endif