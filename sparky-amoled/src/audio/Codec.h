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
  uint8_t volumeReg() const { return volReg_; }  // last value written (0xFF = write failed)
  void setMute(bool on);
  void enablePa(bool on);
  bool ok() const { return ok_; }

 private:
  bool initDac();
  bool initAdc();
  bool setSampleRate(uint32_t rate);  // MCLK = 256 x rate
  uint8_t pctToReg(uint8_t percent);  // ES8311 DAC volume register from 0..100
  bool wr(uint8_t addr, uint8_t reg, uint8_t v);
  bool rd(uint8_t addr, uint8_t reg, uint8_t &v);
  uint8_t vol_ = 0;
  uint8_t volReg_ = 0;  // last value written to reg 0x32 (0xFF = write failed)
  bool ok_ = false;
  bool pa_ = false;
};

#endif