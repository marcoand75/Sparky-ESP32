#include "Battery.h"

#include <Arduino.h>
#include <Wire.h>

#include "../../Config.h"

// AXP2101 register addresses (from XPowersLib)
#define AXP2101_CHIP_ID           0x00
#define AXP2101_BAT_VOLTAGE_H     0x30
#define AXP2101_BAT_VOLTAGE_L     0x31
#define AXP2101_BAT_CURRENT_H     0x32
#define AXP2101_BAT_CURRENT_L     0x33
#define AXP2101_BAT_SOC           0x34
#define AXP2101_BAT_TEMP_H        0x35
#define AXP2101_BAT_TEMP_L        0x36
#define AXP2101_VBUS_VOLTAGE_H    0x5C
#define AXP2101_VBUS_VOLTAGE_L    0x5D
#define AXP2101_VBUS_CURRENT_H    0x5E
#define AXP2101_VBUS_CURRENT_L    0x5F
#define AXP2101_SYS_VOLTAGE_H     0x58
#define AXP2101_SYS_VOLTAGE_L     0x59
#define AXP2101_CHARGE_STATUS     0x1A
#define AXP2101_POWER_STATUS      0x1B

void Battery::begin() {
  // I2C already initialized by hwBoardInit()
  delay(10);

  // Check chip ID (accept 0x28 for AXP2101 variant, 0x41 for standard)
  uint8_t chipId = 0;
  readReg8(AXP2101_CHIP_ID, chipId);
  if (chipId != 0x28 && chipId != 0x41) {
    Serial.printf("AXP2101: unexpected chip ID 0x%02X\n", chipId);
  }

  // Enable ADC for battery monitoring
  // This is typically done in the PMU initialization
  // For now, we assume the PMU is already configured by the bootloader
  Serial.println("AXP2101 battery monitor initialized");
}

bool Battery::readReg8(uint8_t reg, uint8_t &out) {
  Wire.beginTransmission(PMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(PMU_ADDR, (uint8_t)1) != 1) return false;
  out = Wire.read();
  return true;
}

bool Battery::readReg16(uint8_t reg, uint16_t &out) {
  Wire.beginTransmission(PMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(PMU_ADDR, (uint8_t)2) != 2) return false;
  uint8_t lo = Wire.read();
  uint8_t hi = Wire.read();
  out = (uint16_t)(lo | (hi << 8));
  return true;
}

BatteryState Battery::read() {
  BatteryState b;

  uint16_t voltRaw = 0, currRaw = 0, socRaw = 0, statusRaw = 0, vbusVoltRaw = 0;

  if (!readReg16(AXP2101_BAT_VOLTAGE_H, voltRaw) ||
      !readReg16(AXP2101_BAT_CURRENT_H, currRaw) ||
      !readReg8(AXP2101_BAT_SOC, (uint8_t&)socRaw) ||
      !readReg8(AXP2101_CHARGE_STATUS, (uint8_t&)statusRaw) ||
      !readReg16(AXP2101_VBUS_VOLTAGE_H, vbusVoltRaw)) {
    if (fails_ < 250) fails_++;
    return b;
  }
  fails_ = 0;

  // AXP2101 battery voltage: 0.1 mV per LSB (register is 16-bit)
  // Actually, the formula depends on the specific register layout
  // Voltage register: 16-bit, 0.1mV/LSB
  b.millivolts = voltRaw / 10;  // Convert 0.1mV to mV

  // Battery current: 0.1 mA per LSB, signed
  // Current register uses two's complement
  int16_t currSigned = (int16_t)currRaw;
  b.milliamps = currSigned / 10;  // Convert 0.1mA to mA

  // State of Charge (0-100%)
  b.percent = socRaw > 100 ? 100 : (uint8_t)socRaw;

  // Charging status
  // Bit 6: charging (1 = charging), Bit 5: charge done
  b.charging = (statusRaw & 0x40) != 0;

  // USB/VBUS present
  b.usbPresent = vbusVoltRaw > 3000;  // VBUS > 3V

  // Valid if voltage is in reasonable range for Li-ion
  b.valid = b.millivolts > 2500 && b.millivolts < 4500;

  return b;
}