// ES8311 audio codec (I2C 0x18): DAC for speaker, ADC for microphone.
// Both run as I2S slaves from the MCLK of the ESP32 (256 x sample rate).
#ifndef AUDIO_CODEC_H
#define AUDIO_CODEC_H

#include <stdint.h>

class Codec {
 public:
  bool begin();
  void setVolume(uint8_t percent);
  uint8_t volume() const { return vol_; }
  bool paOn() const { return pa_; }
  uint8_t readVolume();  // read back the ES8311 DAC volume register (0xFF = read error)
  uint8_t readReg(uint8_t reg);  // read any ES8311 register (0xFF = error)
  void setMute(bool on);
  void enablePa(bool on);
  bool ok() const { return ok_; }

 private:
  bool initDac();
  bool initAdc();
  bool wr(uint8_t addr, uint8_t reg, uint8_t v);
  bool rd(uint8_t addr, uint8_t reg, uint8_t &v);
  uint8_t vol_ = 0;
  bool ok_ = false;
  bool pa_ = false;
};

#endif