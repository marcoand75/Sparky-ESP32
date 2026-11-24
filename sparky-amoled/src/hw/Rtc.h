// PCF85063A Real-Time Clock (I2C 0x51)
// Provides accurate timekeeping with battery backup
#ifndef HW_RTC_H
#define HW_RTC_H

#include <stdint.h>

struct ClockTime {
  bool valid = false;  // false = the time was never set since power up
  uint8_t hour = 0, minute = 0, second = 0;
  uint8_t day = 1, month = 1;
  uint16_t year = 2026;
};

class Rtc {
 public:
  void begin();
  ClockTime read();
  void set(const ClockTime &t);

 private:
  bool bcdToDec(uint8_t bcd, uint8_t &dec);
  bool decToBcd(uint8_t dec, uint8_t &bcd);
  bool readReg8(uint8_t reg, uint8_t &out);
  bool writeReg8(uint8_t reg, uint8_t val);
  bool set_ = false;
};

#endif