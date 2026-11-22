#include "Battery.h"

#include <Arduino.h>
#include <Wire.h>

#include "../../Config.h"

// AXP2101 register addresses. These were checked against the dump of a real board
// (/api/pmu): the battery voltage lives at 0x34/0x35 (14 bit, 1 mV/LSB) and the old map
// read 0x30/0x31, which answers 3 — the reason `valid` was always false and the page
// could never show a battery.
#define AXP2101_STATUS1           0x00  // bit5 = VBUS good, bit4 = BATFET, bit3 = battery present
#define AXP2101_STATUS2           0x01  // bits[7:5] charge state (1 charging, 2 discharging), bit3 = VBUS *not* in
#define AXP2101_CHIP_ID           0x03
#define AXP2101_BAT_PERCENT       0x18  // fuel gauge, when the pack has one
#define AXP2101_BAT_CURRENT_H     0x32
#define AXP2101_BAT_CURRENT_L     0x33
#define AXP2101_BAT_VOLTAGE_H     0x34
#define AXP2101_BAT_VOLTAGE_L     0x35

namespace {

// Li-ion discharge curve, at rest under a light load: the chip has no capacity counter,
// so the percentage comes from the voltage. Interpolated, 3200 mV = empty.
struct Point {
  uint16_t mv;
  uint8_t pct;
};
const Point kCurve[] = {{4200, 100}, {4100, 90}, {4000, 80}, {3900, 70}, {3800, 55},
                        {3700, 40},  {3650, 30}, {3500, 15}, {3400, 8},  {3300, 3},
                        {3200, 0}};
const int kCurveN = (int)(sizeof(kCurve) / sizeof(kCurve[0]));

uint8_t percentFromMv(uint16_t mv) {
  if (mv >= kCurve[0].mv) return 100;
  if (mv <= kCurve[kCurveN - 1].mv) return 0;
  for (int i = 1; i < kCurveN; i++) {
    if (mv >= kCurve[i].mv) {
      const Point &hi = kCurve[i - 1];
      const Point &lo = kCurve[i];
      float t = (float)(mv - lo.mv) / (float)(hi.mv - lo.mv);
      return (uint8_t)(lo.pct + t * (hi.pct - lo.pct) + 0.5f);
    }
  }
  return 0;
}

}  // namespace

void Battery::begin() {
  delay(10);
  uint8_t chipId = 0;
  readReg8(AXP2101_CHIP_ID, chipId);
  if (chipId != 0x28 && chipId != 0x41 && chipId != 0x4A) {
    Serial.printf("AXP2101: unexpected chip ID 0x%02X\n", chipId);
  } else {
    Serial.printf("AXP2101: id 0x%02X\n", chipId);
  }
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
  uint8_t hi = Wire.read();
  uint8_t lo = Wire.read();
  out = (uint16_t)((hi << 8) | lo);
  return true;
}

BatteryState Battery::read() {
  BatteryState b;

  uint16_t voltRaw = 0, currRaw = 0;
  uint8_t status1 = 0, status2 = 0;
  if (!readReg16(AXP2101_BAT_VOLTAGE_H, voltRaw) || !readReg16(AXP2101_BAT_CURRENT_H, currRaw) ||
      !readReg8(AXP2101_STATUS1, status1) || !readReg8(AXP2101_STATUS2, status2)) {
    if (fails_ < 250) fails_++;
    return b;
  }
  fails_ = 0;

  // 14 bit, 1 mV/LSB.
  b.millivolts = (uint16_t)(voltRaw & 0x3FFF);

  // 13 bit two's complement, 0.5 mA/LSB (negative = discharging).
  int16_t rawCur = (int16_t)(currRaw & 0x1FFF);
  if (rawCur & 0x1000) rawCur = (int16_t)(rawCur - 0x2000);
  b.milliamps = (int16_t)(rawCur / 2);

  // Charge state and VBUS live in STATUS2 (0x01), as XPowersLib reads them: bits[7:5]
  // are 1 = charging, 2 = discharging. The old code took bits[7:5] of STATUS1 and
  // STATUS1 bit3 for VBUS — bit3 is "battery present", so usbPresent was always true
  // and the remaining-time estimate never appeared. VBUS in = bit3 of STATUS2 == 0,
  // and the cable is really live only when STATUS1 bit5 (VBUS good) is set.
  uint8_t chg = (status2 >> 5) & 0x07;
  b.charging = (chg == 1);
  b.usbPresent = (((status2 >> 3) & 0x01) == 0) && (((status1 >> 5) & 0x01) != 0);

  // The percentage: the fuel gauge if it answers plausibly, else the voltage curve. A
  // brand new pack has a gauge that has not learned it (this board answered 10% at
  // 3.85 V): when the two disagree by more than 25 points the voltage wins, because it
  // is physics and the gauge is a counter.
  uint8_t soc = 0;
  uint8_t fromV = percentFromMv(b.millivolts);
  if (readReg8(AXP2101_BAT_PERCENT, soc) && soc >= 1 && soc <= 100 &&
      (soc > fromV ? soc - fromV : fromV - soc) <= 25) {
    b.percent = soc;
  } else {
    b.percent = fromV;
  }

  // A plausible pack voltage is what "valid" means: without a pack the ADC reads a few
  // millivolts, and (0%, red icon) would be a lie.
  b.valid = b.millivolts >= 2800 && b.millivolts <= 4400;
  if (!b.valid) {
    b.percent = 0;
    b.milliamps = 0;
  }
  // On the cable the pack is not "low" in the sense that matters to the user: it is
  // being fed (even when the charge ended and the state is not "charging").
  b.low = b.valid && b.percent <= BATTERY_LOW_PCT && !b.usbPresent;
  return b;
}

// One estimate for the glass and the web (they used to have their own copies). The PMU
// has no capacity register: the minutes are the charge left over the draw, and when the
// ADC answers 0 mA (this board) the average of Config.h is used, so the number is always
// a "~". USB plugged or charging: nothing to estimate.
int batteryEtaMin(const BatteryState &b) {
  if (!b.valid || b.charging || b.usbPresent) return -1;
  int ma = b.milliamps < -20 ? -b.milliamps : BATTERY_AVG_MA;
  if (ma <= 0) return -1;
  int min = (int)((BATTERY_CAPACITY_MAH * (b.percent / 100.0f)) / ma * 60.0f);
  return min > 0 ? min : -1;
}
