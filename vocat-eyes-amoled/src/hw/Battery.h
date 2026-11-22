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

// Estimated minutes left on the current charge. The PMU's current ADC answers 0 mA on
// this board, so the number comes from the discharge rate the device measured on itself
// (see batteryEtaObserve); until it has one, from BATTERY_CAPACITY_MAH / BATTERY_AVG_MA.
// -1 when the gauge is missing, the pack is charging, or the USB is plugged in.
int batteryEtaMin(const BatteryState &b);
// Called once a second with the fresh state: samples the percent, learns the discharge
// rate (%/hour, least squares over ~32 minutes) and saves it when it settles, so the
// estimate survives a reboot. Does nothing while on USB.
void batteryEtaObserve(const BatteryState &b, uint32_t nowMs);
// The learned rate in %/hour (0 = not learned yet): diagnostics and /api/info.
float batteryEtaRate();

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