// Game Boy / Game Boy Color APU.
//
// This is MiniGB APU by Alex Baines, with the Peanut-GB integration changes
// made by Mahyar Koshkouei, adapted to render a variable number of samples.
//
// Original MiniGB APU copyright (c) 2017 Alex Baines; Peanut-GB integration
// copyright (c) 2019 Mahyar Koshkouei.
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in
// all copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// Changes with respect to the upstream Peanut-GB version:
//
//  * the renderer takes the number of frames as an argument, so the firmware
//    can produce exactly as many samples as the elapsed wall time asks for
//    (upstream fills a fixed buffer per SDL audio callback);
//  * the sample rate is 16 kHz (the rate of the Player queue of the robot)
//    instead of the rate of the host sound card;
//  * the wave channel uses the signed 4-bit samples of the hardware. Upstream
//    shifts the unsigned nibble and subtracts 8 afterwards, which leaves a
//    constant negative offset (and an asymmetric wave), and the volume code is
//    applied twice. Here the sample is signed first and the volume code gives
//    the hardware levels (100%, 50%, 25%);
//  * the length counter does not divide by zero when the length register is
//    at its maximum (upstream crashes on it);
//  * the writes to NR50/NR51 (which belong to no channel) do not touch a
//    channel that does not exist.
#include "minigb_apu.h"

#include <string.h>

namespace MinigbApu {
namespace {

constexpr uint32_t kDmgClock = 4194304;
constexpr uint32_t kFreqIncMult = 105;
constexpr uint32_t kFreqIncRef = kSampleRate * kFreqIncMult;
constexpr int16_t kSampleMax = INT16_MAX;
constexpr int16_t kSampleMin = INT16_MIN;
constexpr int16_t kVolumeMax = kSampleMax / 8;
constexpr int16_t kVolumeMin = kSampleMin / 8;
constexpr uint8_t kMaxChannelVolume = 15;

inline uint8_t maxU8(uint8_t a, uint8_t b) { return a > b ? a : b; }
inline uint8_t minU8(uint8_t a, uint8_t b) { return a < b ? a : b; }

void setNoteFrequency(Channel *channel) {
  if (channel->freq >= 2048) channel->freq = 2047;
  const uint32_t frequency = (kDmgClock / 4) / (2048 - channel->freq);
  channel->freqInc = frequency * kFreqIncMult;
}

void enableChannel(Context *ctx, uint8_t index, bool enabled) {
  ctx->channels[index].enabled = enabled ? 1 : 0;
  const uint8_t status =
      (ctx->registers[0xFF26 - 0xFF10] & 0x80) |
      (ctx->channels[3].enabled << 3) | (ctx->channels[2].enabled << 2) |
      (ctx->channels[1].enabled << 1) | ctx->channels[0].enabled;
  ctx->registers[0xFF26 - 0xFF10] = status;
}

void updateEnvelope(Channel *channel) {
  channel->envelope.counter += channel->envelope.inc;
  while (channel->envelope.counter > kFreqIncRef) {
    if (channel->envelope.step) {
      if (channel->envelope.up)
        channel->volume = minU8(15, channel->volume + 1);
      else
        channel->volume = maxU8(0, channel->volume - 1);
      if (channel->volume == 0 || channel->volume == kMaxChannelVolume)
        channel->envelope.inc = 0;
    }
    channel->envelope.counter -= kFreqIncRef;
  }
}

void updateLength(Context *ctx, Channel *channel, uint8_t index) {
  if (!channel->length.enabled) return;
  channel->length.counter += channel->length.inc;
  while (channel->length.counter > kFreqIncRef) {
    enableChannel(ctx, index, false);
    channel->length.counter = 0;
  }
}

bool updateFrequency(Channel *channel, uint32_t *position) {
  const uint32_t increment = channel->freqInc - *position;
  channel->freqCounter += increment;
  if (channel->freqCounter > kFreqIncRef) {
    *position = channel->freqInc - (channel->freqCounter - kFreqIncRef);
    channel->freqCounter = 0;
    return true;
  }
  *position = channel->freqInc;
  return false;
}

void updateSweep(Channel *channel) {
  channel->sweep.counter += channel->sweep.inc;
  while (channel->sweep.counter > kFreqIncRef) {
    if (channel->sweep.shift) {
      uint16_t increment = channel->sweep.freq >> channel->sweep.shift;
      if (channel->sweep.down) increment = (uint16_t)-increment;
      channel->freq = (uint16_t)(channel->sweep.freq + increment);
      if (channel->freq > 2047) {
        channel->enabled = 0;
      } else {
        setNoteFrequency(channel);
        channel->sweep.freq = channel->freq;
      }
    } else if (channel->sweep.rate) {
      channel->enabled = 0;
    }
    channel->sweep.counter -= kFreqIncRef;
  }
}

void renderSquare(Context *ctx, int16_t *samples, bool second, size_t frames) {
  const uint8_t index = second ? 1 : 0;
  Channel *channel = &ctx->channels[index];
  if (!channel->powered || !channel->enabled) return;

  setNoteFrequency(channel);
  for (size_t frame = 0; frame < frames; frame++) {
    updateLength(ctx, channel, index);
    if (!channel->enabled) return;
    updateEnvelope(channel);
    if (!channel->volume) continue;

    if (!second) updateSweep(channel);

    uint32_t position = 0;
    uint32_t previousPosition = 0;
    int32_t sample = 0;
    while (updateFrequency(channel, &position)) {
      channel->square.dutyCounter = (channel->square.dutyCounter + 1) & 7;
      sample += ((position - previousPosition) / channel->freqInc) * channel->value;
      channel->value =
          (channel->square.duty & (1 << channel->square.dutyCounter))
              ? kVolumeMax / kMaxChannelVolume
              : kVolumeMin / kMaxChannelVolume;
      previousPosition = position;
    }
    sample += channel->value;
    sample *= channel->volume;
    sample /= 4;
    samples[frame * 2] += (int16_t)(sample * channel->onLeft * ctx->volumeLeft);
    samples[frame * 2 + 1] += (int16_t)(sample * channel->onRight * ctx->volumeRight);
  }
}

// The wave RAM holds unsigned nibbles, but the hardware plays them as signed
// samples (-8..7). The volume code of NR32 is 1 = 100%, 2 = 50%, 3 = 25%.
int8_t waveSample(Context *ctx, unsigned position, uint8_t volume) {
  const uint8_t value = ctx->registers[(0xFF30 + position / 2) - 0xFF10];
  const uint8_t nibble = (position & 1) ? (value & 0x0F) : (value >> 4);
  const int8_t signedSample = static_cast<int8_t>(nibble) - 8;
  return volume ? static_cast<int8_t>(signedSample >> (volume - 1)) : 0;
}

void renderWave(Context *ctx, int16_t *samples, size_t frames) {
  Channel *channel = &ctx->channels[2];
  if (!channel->powered || !channel->enabled || !channel->volume) return;

  setNoteFrequency(channel);
  channel->freqInc *= 2;
  for (size_t frame = 0; frame < frames; frame++) {
    updateLength(ctx, channel, 2);
    if (!channel->enabled) return;

    uint32_t position = 0;
    uint32_t previousPosition = 0;
    int32_t sample = 0;
    channel->wave.sample = waveSample(ctx, channel->value, channel->volume);
    while (updateFrequency(channel, &position)) {
      channel->value = (channel->value + 1) & 31;
      sample += ((position - previousPosition) / channel->freqInc) *
                static_cast<int32_t>(channel->wave.sample) * (kSampleMax / 32);
      channel->wave.sample = waveSample(ctx, channel->value, channel->volume);
      previousPosition = position;
    }
    sample += static_cast<int32_t>(channel->wave.sample) * (kSampleMax / 32);
    static const int16_t volumeDivisor[4] = {kSampleMax, 1, 2, 4};
    sample /= volumeDivisor[channel->volume];
    sample /= 4;
    samples[frame * 2] += (int16_t)(sample * channel->onLeft * ctx->volumeLeft);
    samples[frame * 2 + 1] += (int16_t)(sample * channel->onRight * ctx->volumeRight);
  }
}

void renderNoise(Context *ctx, int16_t *samples, size_t frames) {
  Channel *channel = &ctx->channels[3];
  if (channel->freq >= 14) channel->enabled = 0;
  if (!channel->powered || !channel->enabled) return;

  static const uint32_t divisorTable[8] = {8, 16, 32, 48, 64, 80, 96, 112};
  const uint32_t frequency =
      kDmgClock / (divisorTable[channel->noise.divisor] << channel->freq);
  channel->freqInc = frequency * kFreqIncMult;

  for (size_t frame = 0; frame < frames; frame++) {
    updateLength(ctx, channel, 3);
    if (!channel->enabled) return;
    updateEnvelope(channel);
    if (!channel->volume) continue;

    uint32_t position = 0;
    uint32_t previousPosition = 0;
    int32_t sample = 0;
    while (updateFrequency(channel, &position)) {
      channel->noise.lfsr = (uint16_t)((channel->noise.lfsr << 1) |
                                        (channel->value >= kVolumeMax / kMaxChannelVolume));
      const bool feedback = channel->noise.wide
                                ? !(((channel->noise.lfsr >> 14) & 1) ^
                                    ((channel->noise.lfsr >> 13) & 1))
                                : !(((channel->noise.lfsr >> 6) & 1) ^
                                    ((channel->noise.lfsr >> 5) & 1));
      channel->value = feedback ? kVolumeMax / kMaxChannelVolume
                                : kVolumeMin / kMaxChannelVolume;
      sample += ((position - previousPosition) / channel->freqInc) * channel->value;
      previousPosition = position;
    }
    sample += channel->value;
    sample *= channel->volume;
    sample /= 4;
    samples[frame * 2] += (int16_t)(sample * channel->onLeft * ctx->volumeLeft);
    samples[frame * 2 + 1] += (int16_t)(sample * channel->onRight * ctx->volumeRight);
  }
}

void triggerChannel(Context *ctx, uint8_t index) {
  Channel *channel = &ctx->channels[index];
  enableChannel(ctx, index, true);
  channel->volume = channel->volumeInit;

  static const uint32_t envelopeIncrement[8] = {
      840, 6720, 3360, 2240, 1680, 1344, 1120, 960};
  // The envelope register of the channel (NR12, NR22, ...): same arithmetic as
  // upstream. Only the two square channels have an envelope, and for them the
  // register is the right one.
  const uint8_t envelopeRegister = ctx->registers[(0xFF12 + index * 5) - 0xFF10];
  channel->envelope.step = envelopeRegister & 0x07;
  channel->envelope.up = (envelopeRegister & 0x08) ? 1 : 0;
  channel->envelope.inc = envelopeIncrement[channel->envelope.step];
  channel->envelope.counter = 0;

  if (index == 0) {
    const uint8_t sweepRegister = ctx->registers[0xFF10 - 0xFF10];
    channel->sweep.freq = channel->freq;
    channel->sweep.rate = (sweepRegister >> 4) & 0x07;
    channel->sweep.down = (sweepRegister & 0x08) ? 1 : 0;
    channel->sweep.shift = sweepRegister & 0x07;
    channel->sweep.inc = channel->sweep.rate
                             ? ((128u * kFreqIncRef) / (channel->sweep.rate * kSampleRate))
                             : 0;
    channel->sweep.counter = kFreqIncRef;
  }

  uint16_t lengthMaximum = 64;
  if (index == 2) {
    lengthMaximum = 256;
    channel->value = 0;
  } else if (index == 3) {
    channel->noise.lfsr = 0xFFFF;
    channel->value = kVolumeMin / kMaxChannelVolume;
  }

  uint32_t lengthPeriod = lengthMaximum - channel->length.load;
  if (!lengthPeriod) lengthPeriod = 1;  // length register at its maximum
  channel->length.inc =
      (256u * kFreqIncRef) / (kSampleRate * lengthPeriod);
  channel->length.counter = 0;
}

}  // namespace

void init(Context *ctx) {
  memset(ctx, 0, sizeof(*ctx));
  ctx->channels[0].value = ctx->channels[1].value = -1;

  // Power the APU before the ordinary registers: writes while it is off are
  // ignored, exactly as on the hardware.
  ctx->registers[0xFF26 - 0xFF10] = 0x80;
  static const uint8_t initialRegisters[] = {
      0x80, 0xBF, 0xF3, 0xFF, 0x3F, 0xFF, 0x3F, 0x00, 0xFF, 0x3F,
      0x7F, 0xFF, 0x9F, 0xFF, 0x3F, 0xFF, 0xFF, 0x00, 0x00, 0x3F,
      0x77, 0xF3, 0xF1};
  for (uint8_t i = 0; i < sizeof(initialRegisters); ++i)
    writeRegister(ctx, 0xFF10 + i, initialRegisters[i]);

  static const uint8_t initialWave[] = {
      0xAC, 0xDD, 0xDA, 0x48, 0x36, 0x02, 0xCF, 0x16,
      0x2C, 0x04, 0xE5, 0x2C, 0xAC, 0xDD, 0xDA, 0x48};
  for (uint8_t i = 0; i < sizeof(initialWave); ++i)
    writeRegister(ctx, 0xFF30 + i, initialWave[i]);
}

uint8_t readRegister(Context *ctx, uint16_t address) {
  static const uint8_t readMask[0x30] = {
      0x80, 0x3F, 0x00, 0xFF, 0xBF,
      0xFF, 0x3F, 0x00, 0xFF, 0xBF,
      0x7F, 0xFF, 0x9F, 0xFF, 0xBF,
      0xFF, 0xFF, 0x00, 0x00, 0xBF,
      0x00, 0x00, 0x70,
      0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
  const uint8_t index = address - 0xFF10;
  return ctx->registers[index] | readMask[index];
}

void writeRegister(Context *ctx, uint16_t address, uint8_t value) {
  if (address < 0xFF10 || address > 0xFF3F) return;
  const uint8_t index = address - 0xFF10;

  if (address == 0xFF26) {
    ctx->registers[index] = value & 0x80;
    if (!(value & 0x80)) {
      memset(ctx->registers, 0, 0xFF26 - 0xFF10);
      for (uint8_t channel = 0; channel < 4; ++channel)
        ctx->channels[channel].enabled = 0;
    }
    return;
  }

  // Wave RAM stays writable even while the APU is powered down.
  if (address >= 0xFF30 && address <= 0xFF3F) {
    ctx->registers[index] = value;
    return;
  }
  if (!ctx->registers[0xFF26 - 0xFF10]) return;

  ctx->registers[index] = value;
  const uint8_t channelIndex = index / 5;
  Channel *channel = channelIndex < 4 ? &ctx->channels[channelIndex] : nullptr;

  switch (address) {
    case 0xFF12:
    case 0xFF17:
    case 0xFF21:
      channel->volumeInit = value >> 4;
      channel->powered = (value & 0x08) ? 1 : 0;
      if (channel->powered && channel->enabled) {
        if (!channel->envelope.step && channel->envelope.inc) {
          channel->volume = (uint8_t)((channel->volume + ((value & 0x08) ? 1 : 2)) & 0x0F);
        } else {
          channel->volume = (uint8_t)((16 - channel->volume) & 0x0F);
        }
        channel->envelope.step = value & 0x07;
      }
      break;

    case 0xFF1C:
      channel->volume = channel->volumeInit = (value >> 5) & 0x03;
      break;

    case 0xFF11:
    case 0xFF16:
    case 0xFF20: {
      static const uint8_t dutyLookup[4] = {0x10, 0x30, 0x3C, 0xCF};
      channel->length.load = value & 0x3F;
      channel->square.duty = dutyLookup[value >> 6];
      break;
    }

    case 0xFF1B:
      channel->length.load = value;
      break;

    case 0xFF13:
    case 0xFF18:
    case 0xFF1D:
      channel->freq = (uint16_t)((channel->freq & 0xFF00) | value);
      break;

    case 0xFF1A:
      channel->powered = (value & 0x80) ? 1 : 0;
      enableChannel(ctx, channelIndex, (value & 0x80) != 0);
      break;

    case 0xFF14:
    case 0xFF19:
    case 0xFF1E:
      channel->freq = (uint16_t)((channel->freq & 0x00FF) | ((value & 0x07) << 8));
      [[fallthrough]];
    case 0xFF23:
      channel->length.enabled = (value & 0x40) ? 1 : 0;
      if (value & 0x80) triggerChannel(ctx, channelIndex);
      break;

    case 0xFF22:
      ctx->channels[3].freq = value >> 4;
      ctx->channels[3].noise.wide = (value & 0x08) ? 0 : 1;
      ctx->channels[3].noise.divisor = value & 0x07;
      break;

    case 0xFF24:
      ctx->volumeLeft = (value >> 4) & 0x07;
      ctx->volumeRight = value & 0x07;
      break;

    case 0xFF25:
      for (uint8_t i = 0; i < 4; ++i) {
        ctx->channels[i].onLeft = (value >> (4 + i)) & 1;
        ctx->channels[i].onRight = (value >> i) & 1;
      }
      break;

    default:
      break;
  }
}

void render(Context *ctx, int16_t *stereo, size_t frames) {
  if (!ctx || !stereo || !frames) return;
  memset(stereo, 0, frames * 2 * sizeof(int16_t));
  renderSquare(ctx, stereo, false, frames);
  renderSquare(ctx, stereo, true, frames);
  renderWave(ctx, stereo, frames);
  renderNoise(ctx, stereo, frames);
}

}  // namespace MinigbApu
