// The I2S bus for ES8311: 16-bit stereo output to the DAC and mono input from the
// ADC, both at AUDIO_RATE (16 kHz). The same controller (I2S_NUM_1) is configured
// once for both channels; std-mode RX takes one slot per frame.
// The mic is single-ended (ES8311 ADC), not a TDM array.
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
  static uint32_t readFrames();  // successful DMA reads (microphone alive)
  static uint32_t peakSample();  // largest |sample| seen on RX (0 = digital silence)
  static int16_t lastSample();   // last raw RX sample
  bool ok() const { return ok_; }

 private:
  bool ok_ = false;
};

#endif