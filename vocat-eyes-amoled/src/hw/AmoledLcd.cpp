#include "AmoledLcd.h"

#include <Arduino.h>

#include "../../Config.h"

#ifdef EMULATOR
// ---- Windows: the "panel" is memory that the emulator window shows ------------------
#include "EmuHw.h"

bool AmoledLcd::begin() {
  first_ = true;
  return true;
}

void AmoledLcd::setBacklight(uint8_t level) {
  level_ = level;
  emuHw.backlight = level;
}

uint32_t AmoledLcd::push(const Canvas &c) {
  const uint16_t *px = c.pixels();
  if (!px) return 0;
  uint32_t bytes = 0;
  for (int ty = 0; ty < TILES; ty++) {
    uint16_t m = first_ ? 0x7FFF : c.changedTiles(ty);
    for (int tx = 0; tx < TILES; tx++) {
      if (!(m & (1u << tx))) continue;
      for (int y = ty * TILE_PX; y < (ty + 1) * TILE_PX; y++)
        for (int x = tx * TILE_PX; x < (tx + 1) * TILE_PX; x++) emuHw.lcd[y * SCREEN_W + x] = px[y * SCREEN_W + x];
      bytes += TILE_PX * TILE_PX * 2;
    }
  }
  first_ = false;
  emuHw.spiBytes += bytes;
  emuHw.lcdUpdates++;
  return bytes;
}

#else
// ---- The robot: Arduino_GFX drives the CO5300 through the QSPI bus -------------------
#include <Arduino_GFX_Library.h>

namespace {
Arduino_DataBus *bus = nullptr;
Arduino_CO5300 *gfx = nullptr;
}  // namespace

// CO5300 initialization sequence handled by Arduino_CO5300::tftInit()

bool AmoledLcd::begin() {
  // Power on sequence for the display (via PMU or direct GPIO if available)
  // The AXP2101 PMU controls the display power rails
  delay(50);

  // Initialize QSPI bus for CO5300
  bus = new Arduino_ESP32QSPI(PIN_LCD_CS, PIN_LCD_SCLK,
                               PIN_LCD_SDIO0, PIN_LCD_SDIO1,
                               PIN_LCD_SDIO2, PIN_LCD_SDIO3);

  // Create CO5300 display driver
  // Arduino_CO5300(bus, RST, rotation, width, height, col_offset1, row_offset1, col_offset2, row_offset2)
  gfx = new Arduino_CO5300(bus, GFX_NOT_DEFINED, LCD_ROTATION,
                            LCD_WIDTH, LCD_HEIGHT, 0, 0, 0, 0);

  if (!gfx->begin(LCD_QSPI_HZ)) {
    Serial.println("CO5300 begin failed");
    return false;
  }

  gfx->fillScreen(0x0000);

  // Set up backlight PWM (if available via PMU or direct pin)
  // Note: Backlight is controlled by AXP2101 PMU on this board
  // For now, we'll use a placeholder - actual brightness control via PMU
  level_ = BACKLIGHT_MAX;
  first_ = true;
  return true;
}

void AmoledLcd::setBacklight(uint8_t level) {
  level_ = level;
  if (gfx) {
    // Use Arduino_GFX's setBrightness method
    gfx->setBrightness(level);
  }
}
#endif