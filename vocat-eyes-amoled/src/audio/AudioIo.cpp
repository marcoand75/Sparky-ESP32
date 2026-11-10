#include "AudioIo.h"

#include <Arduino.h>

#include "../../Config.h"

#ifdef EMULATOR
bool AudioIo::begin() {
  ok_ = true;
  return true;
}
size_t AudioIo::readMono(int16_t *, size_t) {
  delay(20);
  return 0;
}
size_t AudioIo::read4(int16_t *, size_t) {
  delay(20);
  return 0;
}
size_t AudioIo::writeMono(const int16_t *, size_t n) {
  delay(20);
  return n;
}

#else
#include <driver/i2s_std.h>

namespace {
i2s_chan_handle_t txChan = nullptr, rxChan = nullptr;
int16_t stereoFrame[2 * 320];  // stereo frames for output
}  // namespace

bool AudioIo::begin() {
  // TX channel (speaker output) - stereo
  i2s_chan_config_t txChanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  txChanCfg.auto_clear = true;
  txChanCfg.dma_desc_num = 6;
  txChanCfg.dma_frame_num = 320;
  if (i2s_new_channel(&txChanCfg, &txChan, nullptr) != ESP_OK) return false;

  // RX channel (microphone input) - TDM 4 slots for ES7210
  i2s_chan_config_t rxChanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  rxChanCfg.auto_clear = true;
  rxChanCfg.dma_desc_num = 6;
  rxChanCfg.dma_frame_num = 320;
  if (i2s_new_channel(&rxChanCfg, nullptr, &rxChan) != ESP_OK) return false;

  // Standard I2S configuration (Philips format) for TX
  i2s_std_config_t stdCfg = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = (gpio_num_t)PIN_I2S_MCLK,
      .bclk = (gpio_num_t)PIN_I2S_BCLK,
      .ws = (gpio_num_t)PIN_I2S_WS,
      .dout = (gpio_num_t)PIN_I2S_DOUT,
      .din = (gpio_num_t)PIN_I2S_DIN,
      .invert_flags = {
        .mclk_inv = false,
        .bclk_inv = false,
        .ws_inv = false,
      },
    },
  };

  // Configure TX (stereo output)
  stdCfg.slot_cfg.slot_mode = I2S_SLOT_MODE_STEREO;
  stdCfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
  if (i2s_channel_init_std_mode(txChan, &stdCfg) != ESP_OK) return false;

  // Configure RX for mono input (simplified - use standard I2S mono)
  // The ES7210 outputs TDM but we'll read the first slot for mono
  stdCfg.slot_cfg.slot_mode = I2S_SLOT_MODE_MONO;
  stdCfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
  if (i2s_channel_init_std_mode(rxChan, &stdCfg) != ESP_OK) return false;

  if (i2s_channel_enable(txChan) != ESP_OK) return false;
  if (i2s_channel_enable(rxChan) != ESP_OK) return false;

  ok_ = true;
  return true;
}

size_t AudioIo::readMono(int16_t *out, size_t frames) {
  if (!ok_) return 0;
  size_t got = 0;
  // Read mono samples directly (16-bit, 1 channel)
  i2s_channel_read(rxChan, out, frames * sizeof(int16_t), &got, portMAX_DELAY);
  return got / sizeof(int16_t);
}

size_t AudioIo::read4(int16_t *out4, size_t frames) {
  if (!ok_) return 0;
  // For now, just read mono and duplicate to 4 slots (placeholder for TDM)
  size_t got = 0;
  int16_t mono[320];
  size_t monoFrames = readMono(mono, frames);
  for (size_t i = 0; i < monoFrames; i++) {
    out4[i * 4 + 0] = mono[i];  // slot 0
    out4[i * 4 + 1] = mono[i];  // slot 1
    out4[i * 4 + 2] = 0;        // slot 2
    out4[i * 4 + 3] = 0;        // slot 3
  }
  return monoFrames;
}

size_t AudioIo::writeMono(const int16_t *mono, size_t n) {
  if (!ok_) return 0;
  size_t done = 0;
  while (done < n) {
    size_t k = n - done;
    if (k > 320) k = 320;
    // Convert mono to stereo (copy to both channels)
    for (size_t i = 0; i < k; i++) {
      stereoFrame[2 * i] = mono[done + i];     // left
      stereoFrame[2 * i + 1] = mono[done + i]; // right
    }
    size_t wrote = 0;
    i2s_channel_write(txChan, stereoFrame, k * 2 * sizeof(int16_t), &wrote, portMAX_DELAY);
    done += k;
  }
  return done;
}
#endif