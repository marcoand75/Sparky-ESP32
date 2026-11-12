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
uint32_t gWritten = 0;         // frames accepted by the I2S DMA
uint32_t gTimeouts = 0;        // writes that timed out (DMA stuck)
}  // namespace

bool AudioIo::begin() {
  // Full-duplex I2S on single controller (I2S_NUM_0)
  // TX: stereo output to ES8311 DAC
  // RX: mono input from ES8311 ADC
  // This matches the reference project's hal_board implementation
  
  i2s_chan_config_t chanCfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
  chanCfg.auto_clear = true;
  chanCfg.dma_desc_num = 6;
  chanCfg.dma_frame_num = 320;
  
  if (i2s_new_channel(&chanCfg, &txChan, &rxChan) != ESP_OK) {
    Serial.println("I2S: failed to create channels");
    return false;
  }

  // Standard I2S configuration (Philips format) - matching reference
  i2s_std_config_t stdCfg = {
    .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(AUDIO_RATE),  // 16000 Hz
    .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
    .gpio_cfg = {
      .mclk = (gpio_num_t)PIN_I2S_MCLK,   // GPIO 16
      .bclk = (gpio_num_t)PIN_I2S_BCLK,   // GPIO 9
      .ws   = (gpio_num_t)PIN_I2S_WS,     // GPIO 45
      .dout = (gpio_num_t)PIN_I2S_DOUT,   // GPIO 8
      .din  = (gpio_num_t)PIN_I2S_DIN,    // GPIO 10
      .invert_flags = {
        .mclk_inv = false,
        .bclk_inv = false,
        .ws_inv   = false,
      },
    },
  };

  // Configure TX for stereo output
  stdCfg.slot_cfg.slot_mode = I2S_SLOT_MODE_STEREO;
  stdCfg.slot_cfg.slot_mask = I2S_STD_SLOT_BOTH;
  if (i2s_channel_init_std_mode(txChan, &stdCfg) != ESP_OK) {
    Serial.println("I2S: TX init failed");
    return false;
  }

  // Configure RX for mono input
  stdCfg.slot_cfg.slot_mode = I2S_SLOT_MODE_MONO;
  stdCfg.slot_cfg.slot_mask = I2S_STD_SLOT_LEFT;
  if (i2s_channel_init_std_mode(rxChan, &stdCfg) != ESP_OK) {
    Serial.println("I2S: RX init failed");
    return false;
  }

  if (i2s_channel_enable(txChan) != ESP_OK) {
    Serial.println("I2S: TX enable failed");
    return false;
  }
  if (i2s_channel_enable(rxChan) != ESP_OK) {
    Serial.println("I2S: RX enable failed");
    return false;
  }

  ok_ = true;
  Serial.printf("I2S initialized: %u Hz, stereo TX, mono RX\n", AUDIO_RATE);
  return true;
}

size_t AudioIo::readMono(int16_t *out, size_t frames) {
  if (!ok_) return 0;
  size_t got = 0;
  // Read mono samples directly (16-bit, 1 channel)
  esp_err_t ret = i2s_channel_read(rxChan, out, frames * sizeof(int16_t), &got, portMAX_DELAY);
  if (ret != ESP_OK) return 0;
  return got / sizeof(int16_t);
}

size_t AudioIo::read4(int16_t *out4, size_t frames) {
  if (!ok_) return 0;
  // Read mono and duplicate to 4 slots (placeholder for TDM/quad mic)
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
    // Bounded wait: if the DMA is ever stuck, never block the caller (player task)
    // forever. A 100 ms timeout keeps the loop and the chirps alive.
    esp_err_t ret = i2s_channel_write(txChan, stereoFrame, k * 2 * sizeof(int16_t), &wrote, pdMS_TO_TICKS(100));
    if (ret != ESP_OK) { gTimeouts++; break; }
    gWritten += k;
    done += k;
  }
  return done;
}

uint32_t AudioIo::writtenFrames() { return gWritten; }
uint32_t AudioIo::writeTimeouts() { return gTimeouts; }
#endif