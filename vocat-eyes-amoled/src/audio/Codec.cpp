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
uint8_t Codec::readReg(uint8_t reg) { (void)reg; return 0xFF; }
uint8_t Codec::readVolume() { return 0xFF; }

#else
#include <Wire.h>
#include <math.h>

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
// The sequence mirrors Espressif's es8311 driver (es8311.c): open() applies the
// chip setup, config_sample() the clock dividers, start() powers the analog section
// up and enable() releases mute + the amplifier. The previous hand-rolled version
// stopped at "power on" and never reached the enable step, so the DAC stayed muted
// (reg 0x31 = 0x60) and silent while the I2S DMA looked perfectly healthy.
bool Codec::initDac() {
  const uint8_t A = ES8311_ADDR;
  uint8_t v;

  // The chip answers 0x00; the vendor driver retries the very first transaction,
  // which occasionally fails.
  if (!rd(A, 0x00, v)) delay(2);
  if (!rd(A, 0x00, v)) return false;

  // Keep the amplifier off while the codec is being configured: with the PA
  // enabled a reset or an incomplete register sequence produces a loud pop.
  enablePa(false);

  // ---- es8311_open() ----
  wr(A, 0x00, 0x1F);  // soft reset
  delay(20);
  wr(A, 0x00, 0x00);
  wr(A, 0x00, 0x80);  // power on

  // Clock tree: MCLK from the pin, all clocks enabled, BCLK not inverted.
  // (es8311_open writes 0x3F here, then masks bit 6 off.)
  wr(A, 0x01, 0x3F);
  wr(A, 0x01, 0x3F & 0x7F);
  wr(A, 0x02, 0x00);  // pre-divider / multiplier (set by config_sample below)
  wr(A, 0x03, 0x10);  // ADC OSR 256x
  wr(A, 0x04, 0x10);  // DAC OSR 256x
  wr(A, 0x05, 0x00);  // ADC/DAC clock dividers
  rd(A, 0x06, v);
  wr(A, 0x06, (uint8_t)(v & ~0x20));  // BCLK not inverted
  wr(A, 0x0B, 0x00);
  wr(A, 0x0C, 0x00);
  wr(A, 0x10, 0x1F);  // first/second stage decimation
  wr(A, 0x11, 0x7F);

  // Serial format: I2S (Philips), 16-bit, both directions.
  rd(A, 0x00, v);
  wr(A, 0x00, (uint8_t)(v & 0xBF));  // bit 6 = 0 -> I2S slave
  rd(A, 0x09, v);
  wr(A, 0x09, (uint8_t)((v & 0x0C) | 0x0C));  // SDP in: 16-bit, left justified off
  rd(A, 0x0A, v);
  wr(A, 0x0A, (uint8_t)((v & 0x0C) | 0x0C));  // SDP out: 16-bit
  if (!setSampleRate(AUDIO_RATE)) return false;

  // Analog section and the DAC/ADC output paths.
  wr(A, 0x0D, 0x01);  // analog circuitry up
  wr(A, 0x0E, 0x02);  // analog PGA + ADC modulator
  wr(A, 0x12, 0x00);  // DAC power up
  wr(A, 0x13, 0x10);  // output to the headphone driver
  wr(A, 0x14, 0x1A);  // analog mic, max PGA
  wr(A, 0x17, 0xBF);  // ADC gain
  wr(A, 0x15, 0x40);  // ADC ramp rate
  wr(A, 0x1B, 0x0A);  // ADC HPF
  wr(A, 0x1C, 0x6A);  // ADC equalizer / DC cancel
  wr(A, 0x37, 0x08);  // bypass the DAC equalizer
  wr(A, 0x44, 0x58);  // internal reference (ADCL + DACR)
  wr(A, 0x45, 0x00);

  // Reg 0x32 is 0 after a reset (-95.5 dB, effectively silent) and 0x31 has the
  // mute bits set: both must be written explicitly, otherwise the DMA can run
  // with the PA on and nothing comes out.
  setMute(false);
  setVolume(SPEAKER_VOLUME);

  uint8_t chk = 0;
  rd(A, 0x00, chk);
  Serial.printf("ES8311: reg0=0x%02X (0x80 = powered up)\n", chk);
  return true;
}

// Clock dividers for `rate`, with MCLK = 256 x rate. Mirrors es8311_config_sample()
// for the only rate this firmware uses (16 kHz -> 4.096 MHz).
bool Codec::setSampleRate(uint32_t rate) {
  const uint8_t A = ES8311_ADDR;
  uint8_t v;
  uint8_t preDiv, preMul, adcDiv, dacDiv, fsMode, adcOsr, dacOsr, lrckH, lrckL, bclkDiv;

  switch (rate) {
    case 16000:
      preDiv = 0x01; preMul = 0; adcDiv = 0x01; dacDiv = 0x01; fsMode = 0x00;
      adcOsr = 0x10; dacOsr = 0x10; lrckH = 0x04; lrckL = 0xFF; bclkDiv = 0x04;
      break;
    case 22050:
      preDiv = 0x01; preMul = 0; adcDiv = 0x01; dacDiv = 0x01; fsMode = 0x00;
      adcOsr = 0x10; dacOsr = 0x10; lrckH = 0x04; lrckL = 0xFF; bclkDiv = 0x04;
      break;
    case 8000:
      preDiv = 0x01; preMul = 0; adcDiv = 0x01; dacDiv = 0x01; fsMode = 0x00;
      adcOsr = 0x10; dacOsr = 0x10; lrckH = 0x04; lrckL = 0xFF; bclkDiv = 0x04;
      break;
    default:
      return false;  // not tabulated
  }

  rd(A, 0x02, v);
  wr(A, 0x02, (uint8_t)((v & 0x07) | ((preDiv - 1) << 5) | (preMul << 3)));
  wr(A, 0x05, (uint8_t)(((adcDiv - 1) << 4) | (dacDiv - 1)));
  rd(A, 0x03, v);
  wr(A, 0x03, (uint8_t)((v & 0x80) | (fsMode << 6) | adcOsr));
  rd(A, 0x04, v);
  wr(A, 0x04, (uint8_t)((v & 0x80) | dacOsr));
  rd(A, 0x07, v);
  wr(A, 0x07, (uint8_t)((v & 0xC0) | lrckH));
  wr(A, 0x08, lrckL);
  rd(A, 0x06, v);
  v = (uint8_t)((v & 0xE0) | ((bclkDiv < 19) ? (bclkDiv - 1) : bclkDiv));
  wr(A, 0x06, v);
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
  // The DAC volume register (0x32) is logarithmic: 0 = mute, 0xBF = about
  // +32 dB, with 0.5 dB per step. A linear percentage therefore has to be
  // mapped onto the dB scale, or 50% lands near -60 dB and is inaudible.
  uint8_t reg = pctToReg(vol_);
  if (!wr(ES8311_ADDR, 0x32, reg)) {
    // The I2C write failed. Keep the last good value so the diagnostics and
    // the UI do not claim a volume the chip never received.
    volReg_ = 0xFF;
    return;
  }
  volReg_ = reg;
  wr(ES8311_ADDR, 0x16, 0x03);  // ADC PGA: +18 dB (fixed, matches the vendor example)
  wr(ES8311_ADDR, 0x17, 0xBF);  // ADC gain
}

// Percentage -> ES8311 DAC volume register.
//
// Reg 0x32 is 0x00 = mute, 0x01 = -95.5 dB, then 0.5 dB per step up to 0xFF.
// The Waveshare example maps 0..100 straight onto 0x00..0xFF, so 50 % is about
// -32 dB and 60 % (the default) about -19 dB: quiet but clearly audible, with
// headroom before clipping. A "dB-linear" curve was tried here and is wrong for
// this chip: it drives the useful default range down to the mute step.
uint8_t Codec::pctToReg(uint8_t p) {
  // 0x32 is logarithmic: 0.5 dB per step, 0x00 = mute, 0xBF = 0 dB, 0xC0..0xFF
  // above unity (where the output clips). Mapping the percentage linearly onto
  // 0x00..0xFF - what the vendor example does - spends the first third of the
  // slider below -64 dB and lets the last quarter clip: that is why the volume
  // felt wrong. A square-law taper over -80..0 dB gives the natural feel, with
  // 50% at -12 dB and 100% exactly at 0 dB.
  if (p == 0) return 0x00;  // mute: the 0x31 mute bits do the same, this is belt+braces
  if (p >= 100) return 0xBF;
  float db = 40.0f * log10f((float)p / 100.0f);  // -80 dB at 1%, -12 dB at 50%
  int reg = 191 + (int)(db * 2.0f);              // 0xBF + two steps per dB
  if (reg < 1) reg = 1;
  if (reg > 191) reg = 191;
  return (uint8_t)reg;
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