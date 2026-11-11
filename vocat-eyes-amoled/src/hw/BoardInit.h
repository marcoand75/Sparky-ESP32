// Board-level hardware initialization for Waveshare ESP32-S3-Touch-AMOLED-1.8 V2
// Handles: TCA9554 IO expander (display/touch power/reset), AXP2101 PMU,
// shared I2C bus, and mandatory display power-cycle sequence.
// Must be called FIRST in setup(), before any peripheral initialization.

#ifndef HW_BOARD_INIT_H
#define HW_BOARD_INIT_H

#include <stdint.h>
#include <stdbool.h>

// TCA9554 IO Expander pin assignments (I2C address 0x20)
// Bit 0: LCD_RST      - Display reset
// Bit 1: DSI_PWR_EN   - Display power enable
// Bit 2: TOUCH_RST    - Touch controller reset
// Bit 7: SD_CS        - SD card chip select (HIGH = selected)
#define TCA9554_ADDR          0x20
#define TCA9554_PIN_LCD_RST   0
#define TCA9554_PIN_DSI_PWR   1
#define TCA9554_PIN_TOUCH_RST 2
#define TCA9554_PIN_SD_CS     7

#define TCA9554_DISPLAY_PINS  ((1u << TCA9554_PIN_LCD_RST) | \
                               (1u << TCA9554_PIN_DSI_PWR)  | \
                               (1u << TCA9554_PIN_TOUCH_RST))
#define TCA9554_ALL_OUTPUT_PINS (TCA9554_DISPLAY_PINS | (1u << TCA9554_PIN_SD_CS))

// AXP2101 PMU registers
#define AXP2101_ADDR          0x34
#define AXP2101_CHIP_ID       0x4A
#define AXP2101_REG_CHIP_ID   0x00

// Initialize the shared I2C bus (Wire)
// Must be called before any other I2C device initialization
void hwI2cBegin();

// Initialize the TCA9554 IO expander
// Returns true if expander found and configured
bool hwExpanderBegin();

// Perform mandatory display/touch power-cycle sequence
// LOW for 20ms -> HIGH for 50ms on display/touch pins
// This is ESSENTIAL for CO5300 display after warm reboot
bool hwDisplayPowerCycle();

// Initialize AXP2101 PMU to enable display power rails
// Returns true if PMU found and configured
bool hwPmuBegin();

// Complete board initialization sequence:
// 1. I2C bus
// 2. TCA9554 expander
// 3. Display power-cycle
// 4. PMU power rails
// Returns true if all critical steps succeeded
bool hwBoardInit();

// Check if TCA9554 expander is present
bool hwExpanderPresent();

// Check if AXP2101 PMU is present
bool hwPmuPresent();

// Set SD card chip select (HIGH = selected, LOW = deselected)
// Note: Polarities may vary; reference uses HIGH for selected
bool hwSdCsSet(bool select);

#endif