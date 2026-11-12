#include "BoardInit.h"

#include <Arduino.h>
#include <Wire.h>

#include "../../Config.h"

namespace {
bool i2cInitialized_ = false;
bool expanderInitialized_ = false;
bool pmuInitialized_ = false;

bool i2cWriteReg(uint8_t addr, uint8_t reg, uint8_t val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool i2cReadReg(uint8_t addr, uint8_t reg, uint8_t &val) {
  Wire.beginTransmission(addr);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(addr, (uint8_t)1) != 1) return false;
  val = (uint8_t)Wire.read();
  return true;
}

bool i2cProbe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission() == 0;
}
} // namespace

void hwI2cBegin() {
  if (i2cInitialized_) return;
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_HZ);
  i2cInitialized_ = true;
}

bool hwExpanderBegin() {
  hwI2cBegin();
  
  if (expanderInitialized_) return true;
  
  if (!i2cProbe(TCA9554_ADDR)) {
    Serial.println("TCA9554: not found at 0x20");
    return false;
  }
  
  // Direction register (0x03): 0 = output, 1 = input. The display/SD pins are
  // outputs; the interrupt and PWR-button lines (P3..P6) must be inputs.
  if (!i2cWriteReg(TCA9554_ADDR, 0x03, TCA9554_ALL_INPUT_PINS)) {
    Serial.println("TCA9554: failed to set direction");
    return false;
  }
  
  // Set default output states: SD_CS HIGH, display pins LOW (will be power-cycled)
  uint8_t outputVal = (1u << TCA9554_PIN_SD_CS);  // SD_CS HIGH
  if (!i2cWriteReg(TCA9554_ADDR, 0x01, outputVal)) {  // Output port register
    Serial.println("TCA9554: failed to set default outputs");
    return false;
  }
  
  expanderInitialized_ = true;
  Serial.println("TCA9554 IO expander initialized");
  return true;
}

bool hwDisplayPowerCycle() {
  if (!hwExpanderBegin()) {
    Serial.println("Display power-cycle skipped: expander not available");
    return false;
  }
  
  // Step 1: Set display/touch pins LOW (reset + power off)
  // Keep SD_CS HIGH
  uint8_t lowVal = (1u << TCA9554_PIN_SD_CS);
  if (!i2cWriteReg(TCA9554_ADDR, 0x01, lowVal)) {
    Serial.println("Display power-cycle: failed to set LOW");
    return false;
  }
  delay(20);
  
  // Step 2: Set display/touch pins HIGH (release reset + power on)
  // Keep SD_CS HIGH
  uint8_t highVal = (1u << TCA9554_PIN_SD_CS) | TCA9554_DISPLAY_PINS;
  if (!i2cWriteReg(TCA9554_ADDR, 0x01, highVal)) {
    Serial.println("Display power-cycle: failed to set HIGH");
    return false;
  }
  delay(50);
  
  Serial.println("Display power-cycle completed (CO5300 ready)");
  return true;
}

bool hwPmuBegin() {
  hwI2cBegin();
  
  if (pmuInitialized_) return true;
  
  if (!i2cProbe(AXP2101_ADDR)) {
    Serial.println("AXP2101: not found at 0x34");
    return false;
  }
  
  // Check chip ID
  uint8_t chipId = 0;
  if (!i2cReadReg(AXP2101_ADDR, AXP2101_REG_CHIP_ID, chipId) || (chipId != AXP2101_CHIP_ID && chipId != 0x28)) {
    Serial.printf("AXP2101: unexpected chip ID 0x%02X\n", chipId);
    return false;
  }
  
  // The AXP2101 PMU on this board controls power rails for the display.
  // After boot, the display power (DSI_PWR_EN via TCA9554) is controlled by the expander.
  // We just need to ensure the PMU is alive and ADC is enabled for battery monitoring.
  // Full PMU configuration (LDOs, charging, etc.) is typically done by the bootloader.
  
  // Enable ADC for battery monitoring (reg 0x30-0x36 are ADC results)
  // AXP2101 ADC enable register - enable battery voltage/current ADCs
  // Nothing is written: on this board the PMU does not answer and the NAK leaves
  // the I2C controller in a state where the touch read that follows hangs (the
  // intermittent boot loop). The fuel gauge is simply not available.
  
  pmuInitialized_ = true;
  Serial.println("AXP2101 PMU initialized");
  return true;
}

bool hwBoardInit() {
  Serial.println("=== Board initialization ===");
  
  bool ok = true;
  
  // 1. I2C bus (shared by all peripherals)
  hwI2cBegin();
  Serial.println("I2C bus initialized");
  
  // 2. TCA9554 IO expander (controls display/touch power/reset)
  if (!hwExpanderBegin()) {
    Serial.println("WARNING: TCA9554 expander not found - display may not work");
    ok = false;
  }
  
  // 3. MANDATORY: Display power-cycle (critical for CO5300 after warm reboot)
  if (!hwDisplayPowerCycle()) {
    Serial.println("WARNING: Display power-cycle failed");
    ok = false;
  }
  
  // 4. AXP2101 PMU (battery monitor, power rails)
  if (!hwPmuBegin()) {
    Serial.println("WARNING: AXP2101 PMU not found");
    ok = false;
  }
  
  if (ok) {
    Serial.println("=== Board initialization OK ===");
  } else {
    Serial.println("=== Board initialization completed with warnings ===");
  }
  
  return ok;
}

bool hwExpanderPresent() {
  hwI2cBegin();
  return i2cProbe(TCA9554_ADDR);
}

bool hwPmuPresent() {
  hwI2cBegin();
  uint8_t chipId = 0;
  return i2cReadReg(AXP2101_ADDR, AXP2101_REG_CHIP_ID, chipId) && chipId == AXP2101_CHIP_ID;
}

bool hwSdCsSet(bool select) {
  if (!hwExpanderBegin()) return false;
  
  uint8_t val = select ? (1u << TCA9554_PIN_SD_CS) : 0;
  // Preserve display pins state
  uint8_t current = 0;
  // We don't read back current state, just set SD_CS
  // In practice, display pins should remain HIGH after power-cycle
  val |= TCA9554_DISPLAY_PINS;
  return i2cWriteReg(TCA9554_ADDR, 0x01, val);
}

bool hwPwrButtonPressed() {
  if (!hwExpanderBegin()) return false;
  uint8_t in = 0;
  if (!i2cReadReg(TCA9554_ADDR, 0x00, in)) return false;  // input port register
  return (in >> TCA9554_PIN_PWR_BTN) & 1u;                 // EXIO4, active HIGH
}