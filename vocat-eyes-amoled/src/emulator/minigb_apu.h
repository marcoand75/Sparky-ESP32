// Game Boy / Game Boy Color APU, adapted from MiniGB APU.
//
// MiniGB APU is Copyright (c) 2017 Alex Baines and Copyright (c) 2019 Mahyar
// Koshkouei, and is released under the MIT license. It is used here with a
// variable-length renderer so the firmware can produce exactly as many 16 kHz
// samples as elapsed wall time requires, instead of assuming a real-time host.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace MinigbApu {

constexpr uint32_t kSampleRate = 16000;
constexpr size_t kRegisterCount = 0xFF3F - 0xFF10 + 1;

struct LengthCounter {
  uint8_t load = 0;
  uint8_t enabled = 0;
  uint32_t counter = 0;
  uint32_t inc = 0;
};

struct VolumeEnvelope {
  uint8_t step = 0;
  uint8_t up = 0;
  uint32_t counter = 0;
  uint32_t inc = 0;
};

struct FrequencySweep {
  uint8_t rate = 0;
  uint8_t shift = 0;
  uint8_t down = 0;
  uint16_t freq = 0;
  uint32_t counter = 0;
  uint32_t inc = 0;
};

struct Channel {
  uint8_t enabled = 0;
  uint8_t powered = 0;
  uint8_t onLeft = 0;
  uint8_t onRight = 0;
  uint8_t volume = 0;
  uint8_t volumeInit = 0;
  uint16_t freq = 0;
  uint32_t freqCounter = 0;
  uint32_t freqInc = 0;
  int32_t value = 0;
  LengthCounter length;
  VolumeEnvelope envelope;
  FrequencySweep sweep;
  union {
    struct {
      uint8_t duty;
      uint8_t dutyCounter;
    } square;
    struct {
      uint16_t lfsr;
      uint8_t wide;
      uint8_t divisor;
    } noise;
    struct {
      int8_t sample;
    } wave;
  };
};

struct Context {
  Channel channels[4];
  int32_t volumeLeft = 0;
  int32_t volumeRight = 0;
  uint8_t registers[kRegisterCount] = {};
};

void init(Context *ctx);
uint8_t readRegister(Context *ctx, uint16_t address);
void writeRegister(Context *ctx, uint16_t address, uint8_t value);

// Renders `frames` mono frames as interleaved stereo int16 samples. The buffer
// must hold frames * 2 samples.
void render(Context *ctx, int16_t *stereo, size_t frames);

}  // namespace MinigbApu
