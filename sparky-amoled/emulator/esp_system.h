// Desktop emulator shim for <esp_system.h>: the reason of the last boot.
// It is self-contained on purpose (EmuMocks.h includes it, so it must not
// include Arduino.h back).
#pragma once

#include <stdint.h>

typedef enum {
  ESP_RST_UNKNOWN = 0,
  ESP_RST_POWERON,
  ESP_RST_EXT,
  ESP_RST_SW,
  ESP_RST_PANIC,
  ESP_RST_INT_WDT,
  ESP_RST_TASK_WDT,
  ESP_RST_WDT,
  ESP_RST_DEEPSLEEP,
  ESP_RST_BROWNOUT,
  ESP_RST_SDIO
} esp_reset_reason_t;

// The desktop always "boots" from scratch.
esp_reset_reason_t esp_reset_reason();
