#include "Rtc.h"

#include <Arduino.h>
#include <Wire.h>
#include <time.h>

#include "../../Config.h"

// PCF85063A register addresses
#define PCF85063_CTRL1       0x00
#define PCF85063_CTRL2       0x01
#define PCF85063_SECONDS     0x02
#define PCF85063_MINUTES     0x03
#define PCF85063_HOURS       0x04
#define PCF85063_DAYS        0x05
#define PCF85063_WEEKDAYS    0x06
#define PCF85063_MONTHS      0x07
#define PCF85063_YEARS       0x08

void Rtc::begin() {
  // I2C already initialized by hwBoardInit()
  delay(10);

  // Check if RTC is running
  uint8_t ctrl1 = 0;
  if (readReg8(PCF85063_CTRL1, ctrl1)) {
    // If STOP bit (bit 7) is set, the clock is stopped
    if (ctrl1 & 0x80) {
      // Clear STOP bit to start the clock
      writeReg8(PCF85063_CTRL1, ctrl1 & 0x7F);
    }
  }
  Serial.println("PCF85063A RTC initialized");
}

bool Rtc::readReg8(uint8_t reg, uint8_t &out) {
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(RTC_ADDR, (uint8_t)1) != 1) return false;
  out = Wire.read();
  return true;
}

bool Rtc::writeReg8(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool Rtc::bcdToDec(uint8_t bcd, uint8_t &dec) {
  if ((bcd & 0x0F) > 9) return false;
  if ((bcd >> 4) > 9) return false;
  dec = (bcd >> 4) * 10 + (bcd & 0x0F);
  return true;
}

bool Rtc::decToBcd(uint8_t dec, uint8_t &bcd) {
  if (dec > 99) return false;
  bcd = ((dec / 10) << 4) | (dec % 10);
  return true;
}

ClockTime Rtc::read() {
  ClockTime t;

  uint8_t sec = 0, min = 0, hour = 0, day = 0, month = 0, year = 0;
  uint8_t dec = 0;

  if (!readReg8(PCF85063_SECONDS, sec) ||
      !readReg8(PCF85063_MINUTES, min) ||
      !readReg8(PCF85063_HOURS, hour) ||
      !readReg8(PCF85063_DAYS, day) ||
      !readReg8(PCF85063_MONTHS, month) ||
      !readReg8(PCF85063_YEARS, year)) {
    // Fallback to system time if RTC read fails
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    t.valid = set_ || tm.tm_year + 1900 >= 2024;
    t.hour = (uint8_t)tm.tm_hour;
    t.minute = (uint8_t)tm.tm_min;
    t.second = (uint8_t)tm.tm_sec;
    t.day = (uint8_t)tm.tm_mday;
    t.month = (uint8_t)(tm.tm_mon + 1);
    t.year = (uint16_t)(tm.tm_year + 1900);
    return t;
  }

  // Convert BCD to decimal
  bcdToDec(sec & 0x7F, dec); t.second = dec;  // Bit 7 = OS flag
  bcdToDec(min & 0x7F, dec); t.minute = dec;
  bcdToDec(hour & 0x3F, dec); t.hour = dec;    // 24-hour format
  bcdToDec(day & 0x3F, dec); t.day = dec;
  bcdToDec(month & 0x1F, dec); t.month = dec;
  bcdToDec(year, dec); t.year = (uint16_t)(2000 + dec);

  // The RTC ships from the factory at 2000-01-01 and is never written unless we
  // have a time source. Once Wi-Fi/NTP has set the system clock, prefer it so the
  // on-screen clock shows the real time instead of staying blank.
  if (t.year < 2024) {
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    if (tm.tm_year + 1900 >= 2024) {
      t.hour = (uint8_t)tm.tm_hour;
      t.minute = (uint8_t)tm.tm_min;
      t.second = (uint8_t)tm.tm_sec;
      t.day = (uint8_t)tm.tm_mday;
      t.month = (uint8_t)(tm.tm_mon + 1);
      t.year = (uint16_t)(tm.tm_year + 1900);
      t.valid = true;
      return t;
    }
  }

  t.valid = set_ || t.year >= 2024;
  return t;
}

void Rtc::set(const ClockTime &t) {
  uint8_t sec = 0, min = 0, hour = 0, day = 0, month = 0, year = 0;

  decToBcd(t.second, sec);
  decToBcd(t.minute, min);
  decToBcd(t.hour, hour);
  decToBcd(t.day, day);
  decToBcd(t.month, month);
  decToBcd(t.year - 2000, year);

  // Write all registers in sequence
  Wire.beginTransmission(RTC_ADDR);
  Wire.write(PCF85063_SECONDS);
  Wire.write(sec);
  Wire.write(min);
  Wire.write(hour);
  Wire.write(day);
  Wire.write(0);  // weekday (ignored)
  Wire.write(month);
  Wire.write(year);
  Wire.endTransmission();

  // Also set system time
  struct tm tm = {};
  tm.tm_year = t.year - 1900;
  tm.tm_mon = t.month - 1;
  tm.tm_mday = t.day;
  tm.tm_hour = t.hour;
  tm.tm_min = t.minute;
  tm.tm_sec = t.second;
  struct timeval tv = {mktime(&tm), 0};
  settimeofday(&tv, nullptr);

  set_ = true;
}