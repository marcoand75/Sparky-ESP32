// AXP2101 PMU (Power Management Unit) for battery monitoring and power control.
// I2C address 0x34
#ifndef HW_BATTERY_H
#define HW_BATTERY_H

#include <stdint.h>

struct BatteryState {
  bool valid = false;
  uint16_t millivolts = 0;
  int16_t milliamps = 0;   // negative while discharging
  uint8_t percent = 0;
  bool charging = false;
  bool usbPresent = false;
  bool low = false;        // below BATTERY_LOW_PCT
};

// Estimated minutes left on the current charge: percent of BATTERY_CAPACITY_MAH over the
// current draw (or BATTERY_AVG_MA when the PMU reports no current). -1 when the gauge is
// missing, the pack is charging, or the USB is plugged in (there is nothing to estimate).
int batteryEtaMin(const BatteryState &b);

class Battery {
 public:
  void begin();
  // Reads the PMU (about 1-2 ms on the bus). Call every second or two.
  BatteryState read();

 private:
  bool readReg16(uint8_t reg, uint16_t &out);
  bool readReg8(uint8_t reg, uint8_t &out);
  uint8_t fails_ = 0;
};

#endif