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
// Bit 3: RTC_INT      - PCF85063A interrupt (input)
// Bit 4: PWR button   - SYS_OUT, HIGH while the PWR side button is pressed (input)
// Bit 5: AXP_IRQ      - AXP2101 interrupt (input)
// Bit 6: QMI_INT1     - QMI8658 INT1 (input)
// Bit 7: SD_CS        - SD card chip select (HIGH = selected)
#define TCA9554_ADDR          0x20
#define TCA9554_PIN_LCD_RST   0
#define TCA9554_PIN_DSI_PWR   1
#define TCA9554_PIN_TOUCH_RST 2
#define TCA9554_PIN_PWR_BTN   4
#define TCA9554_PIN_SD_CS     7

#define TCA9554_DISPLAY_PINS  ((1u << TCA9554_PIN_LCD_RST) | \
                               (1u << TCA9554_PIN_DSI_PWR)  | \
                               (1u << TCA9554_PIN_TOUCH_RST))
#define TCA9554_ALL_OUTPUT_PINS (TCA9554_DISPLAY_PINS | (1u << TCA9554_PIN_SD_CS))
// Pins 3..6 are inputs on this board (RTC INT, PWR button, AXP IRQ, IMU INT).
#define TCA9554_ALL_INPUT_PINS  (0xFFu & ~TCA9554_ALL_OUTPUT_PINS)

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

// Read the PWR side button through the TCA9554 expander (EXIO4).
// Returns true while the button is held (active HIGH). The pin is configured as
// an input by hwExpanderBegin(); do not drive it.
bool hwPwrButtonPressed();

// Dump the AXP2101 registers (the battery voltage is 0 when the board has no
// battery or the ADC channel is off: the map has to be checked, not assumed).
void hwPmuDump();

#endif