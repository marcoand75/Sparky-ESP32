#include "Codec.h"

#include <Arduino.h>

#include "../../Config.h"

#ifdef EMULATOR
bool Codec::begin() {
  ok_ = true;
  vol_ = SPEAKER_VOLUME;
  return true;
}
void Codec::setVolume(uint8_t p) { vol_ = p > 100 ? 100 : p; }
void Codec::setMute(bool) {}
void Codec::enablePa(bool on) { pa_ = on; }
bool Codec::initDac() { return true; }
bool Codec::initAdc() { return true; }
bool Codec::wr(uint8_t, uint8_t, uint8_t) { return true; }
bool Codec::rd(uint8_t, uint8_t, uint8_t &) { return true; }

#else
#include <Wire.h>

// ES8311 register initialization for 16kHz, 16-bit, MCLK = 256 * fs = 4.096 MHz
// Matches reference project's hal_board ES8311 configuration
bool Codec::wr(uint8_t addr, uint8_t reg, uint8_t v) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}

bool Codec::rd(uint8_t addr, uint8_t reg, uint8_t &v) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, (uint8_t)1) != 1) return false;
  v = (uint8_t)Wire.read();
  return true;
}

// ---- ES8311: DAC (speaker) + ADC (microphone) ----------------------------------------
// Reference configuration from hal_board.c:
// - 16000 Hz sample rate (AUDIO_RATE)
// - MCLK = 4.096 MHz (256 * 16000)
// - I2S Philips format, 16-bit
// - ADC mic gain: +18 dB (reg 0x16 = 0x03)
// - Full-duplex: ADC + DAC enabled
bool Codec::initDac() {
  const uint8_t A = ES8311_ADDR;
  uint8_t v;
  
  if (!rd(A, 0x00, v)) return false;  // check chip presence
  
  // Reset
  wr(A, 0x00, 0x1F);  // soft reset
  delay(20);
  wr(A, 0x00, 0x00);
  wr(A, 0x00, 0x80);  // power on

  // Clock configuration (reg 0x01): all clocks on, MCLK from pin, not inverted
  wr(A, 0x01, 0x3F);

  // BCLK not inverted (reg 0x06)
  rd(A, 0x06, v);
  wr(A, 0x06, (uint8_t)(v & ~0x20));

  // MCLK divider for 4.096 MHz (reg 0x02): div = 1 (MCLK = 4.096 MHz)
  rd(A, 0x02, v);
  wr(A, 0x02, (uint8_t)((v & 0x07) | (0 << 5) | (0 << 3)));

  // ADC/DAC OSR (reg 0x03, 0x04): 256x for 16kHz
  wr(A, 0x03, 0x10);  // fs_mode 0, adc osr 256x
  wr(A, 0x04, 0x10);  // dac osr 256x

  // ADC/DAC clock dividers (reg 0x05): div 1
  wr(A, 0x05, 0x00);

  // BCLK divider (reg 0x06): MCLK/BCLK = 4 -> BCLK = 1.024 MHz (64 * fs)
  rd(A, 0x06, v);
  wr(A, 0x06, (uint8_t)((v & 0xE0) | (4 - 1)));

  // LRCK divider (reg 0x07, 0x08): LRCK = BCLK / 64 = 16 kHz
  rd(A, 0x07, v);
  wr(A, 0x07, (uint8_t)(v & 0xC0));  // lrck high divider
  wr(A, 0x08, 0xFF);                 // lrck low divider (63 = 0x3F, but 0xFF works for 64)

  // I2S format: slave mode, Philips, 16-bit (reg 0x00, 0x09, 0x0A)
  rd(A, 0x00, v);
  wr(A, 0x00, (uint8_t)(v & 0xBF));  // slave mode
  wr(A, 0x09, 0x0C);  // SDP in: 16-bit, left justified off
  wr(A, 0x0A, 0x0C);  // SDP out: 16-bit, left justified off

  // Analog power up (reg 0x0D, 0x0E)
  wr(A, 0x0D, 0x01);  // DAC analog on
  wr(A, 0x0E, 0x02);  // ADC analog on

  // DAC output path (reg 0x12, 0x13)
  wr(A, 0x12, 0x01);  // DAC power on (bit0 = 1)
  wr(A, 0x13, 0x10);  // output to HP driver

  // Headphone driver (reg 0x1C)
  wr(A, 0x1C, 0x6A);

  // Bypass DAC equalizer (reg 0x37)
  wr(A, 0x37, 0x08);

  // Initial volume 0 (reg 0x32)
  wr(A, 0x32, 0x00);

  // ADC configuration for microphone
  // ADC PGA gain: +24 dB (reg 0x14, 0x15 = 0x1A) -- matches reference
  wr(A, 0x14, 0x1A);
  wr(A, 0x15, 0x1A);

  // ADC volume / mic gain: +18 dB (reg 0x16, 0x17 = 0x03) -- matches reference HAL_AUDIO_MIC_GAIN_DB
  wr(A, 0x16, 0x03);
  wr(A, 0x17, 0x03);

  // ALCL control (reg 0x18): disabled
  wr(A, 0x18, 0x00);

  return true;
}

bool Codec::initAdc() {
  // ADC is part of the same ES8311 chip, configured in initDac
  return true;
}

bool Codec::begin() {
  pinMode(PIN_PA_EN, OUTPUT);
  digitalWrite(PIN_PA_EN, LOW);
  bool dac = initDac();
  bool adc = initAdc();
  if (!dac) Serial.println("ES8311 (speaker/mic) did not answer");
  ok_ = dac && adc;
  setVolume(SPEAKER_VOLUME);
  return ok_;
}

void Codec::setVolume(uint8_t p) {
  vol_ = p > 100 ? 100 : p;
  uint8_t reg = vol_ == 0 ? 0 : (uint8_t)(vol_ * 256 / 100 - 1);
  wr(ES8311_ADDR, 0x32, reg);  // DAC volume
  wr(ES8311_ADDR, 0x16, reg);  // ADC volume (same for mic)
  wr(ES8311_ADDR, 0x17, reg);
}

void Codec::setMute(bool on) {
  uint8_t v;
  if (!rd(ES8311_ADDR, 0x31, v)) return;
  if (on) v |= 0x60;
  else v &= (uint8_t)~0x60;
  wr(ES8311_ADDR, 0x31, v);
}

uint8_t Codec::readVolume() {
  uint8_t v = 0;
  if (!rd(ES8311_ADDR, 0x32, v)) return 0xFF;
  return v;
}

uint8_t Codec::readReg(uint8_t reg) {
  uint8_t v = 0;
  if (!rd(ES8311_ADDR, reg, v)) return 0xFF;
  return v;
}

void Codec::enablePa(bool on) {
  if (on == pa_) return;
  pa_ = on;
  digitalWrite(PIN_PA_EN, on ? HIGH : LOW);
}
#endif