#include "Imu.h"

#include <Arduino.h>
#include <Wire.h>

#include "../../Config.h"

// QMI8658 register definitions
#define QMI8658_WHOAMI          0x00
#define QMI8658_REVISION        0x01
#define QMI8658_CTRL1           0x02
#define QMI8658_CTRL2           0x03
#define QMI8658_CTRL3           0x04
#define QMI8658_CTRL4           0x05
#define QMI8658_CTRL5           0x06
#define QMI8658_CTRL6           0x07
#define QMI8658_CTRL7           0x08
#define QMI8658_CTRL8           0x09
#define QMI8658_CTRL9           0x0A
#define QMI8658_CAL1_L          0x0B
#define QMI8658_CAL1_H          0x0C
#define QMI8658_CAL2_L          0x0D
#define QMI8658_CAL2_H          0x0E
#define QMI8658_CAL3_L          0x0F
#define QMI8658_CAL3_H          0x10
#define QMI8658_CAL4_L          0x11
#define QMI8658_CAL4_H          0x12
#define QMI8658_FIFO_WTM_TH     0x13
#define QMI8658_FIFO_CTRL       0x14
#define QMI8658_FIFO_SMPL_CNT   0x15
#define QMI8658_FIFO_STATUS     0x16
#define QMI8658_FIFO_DATA       0x17
#define QMI8658_STATUSINT       0x2D
#define QMI8658_STATUS0         0x2E
#define QMI8658_STATUS1         0x2F
#define QMI8658_TIMESTAMP_L     0x30
#define QMI8658_TIMESTAMP_M     0x31
#define QMI8658_TIMESTAMP_H     0x32
#define QMI8658_TEMPERATURE_L   0x33
#define QMI8658_TEMPERATURE_H   0x34

// CTRL7 bits
#define CTRL7_ACC_EN    0x01
#define CTRL7_GYR_EN    0x02
#define CTRL7_SYNC_EN   0x80

// Accelerometer ranges (CTRL2 bits 4-5)
#define ACC_RANGE_2G    0x00
#define ACC_RANGE_4G    0x10
#define ACC_RANGE_8G    0x20
#define ACC_RANGE_16G   0x30

// Gyroscope ranges (CTRL3 bits 4-5)
#define GYR_RANGE_16DPS   0x00
#define GYR_RANGE_32DPS   0x10
#define GYR_RANGE_64DPS   0x20
#define GYR_RANGE_128DPS  0x30
#define GYR_RANGE_256DPS  0x40
#define GYR_RANGE_512DPS  0x50
#define GYR_RANGE_1024DPS 0x60

// Output data rates (CTRL2 bits 0-3 for accel, CTRL3 bits 0-3 for gyro)
#define ODR_1000HZ   0x03
#define ODR_500HZ    0x04
#define ODR_250HZ    0x05
#define ODR_125HZ    0x06
#define ODR_62_5HZ   0x07
#define ODR_31_25HZ  0x08

Imu::Imu() : initialized_(false), accelScale_(0.0f), gyroScale_(0.0f) {}

bool Imu::begin() {
  // I2C already initialized by hwBoardInit()
  delay(10);

  // Check WHOAMI
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_WHOAMI);
  if (Wire.endTransmission(false) != 0) {
    Serial.println("QMI8658: I2C communication failed");
    return false;
  }
  if (Wire.requestFrom(IMU_ADDR, (uint8_t)1) != 1) {
    Serial.println("QMI8658: WHOAMI read failed");
    return false;
  }
  uint8_t whoami = Wire.read();
  if (whoami != 0x05) {  // QMI8658 WHOAMI value
    Serial.printf("QMI8658: unexpected WHOAMI 0x%02X\n", whoami);
    // Continue anyway, some variants may have different IDs
  }

  // Reset
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_CTRL1);
  Wire.write(0x60);  // Software reset
  Wire.endTransmission();
  delay(10);

  // Enable address auto-increment
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_CTRL1);
  Wire.write(0x40);  // EN_ADDR_AI
  Wire.endTransmission();

  // Configure accelerometer: 4G range, 1000Hz ODR
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_CTRL2);
  Wire.write(ACC_RANGE_4G | ODR_1000HZ);
  Wire.endTransmission();

  // Configure gyroscope: 512DPS range, 1000Hz ODR
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_CTRL3);
  Wire.write(GYR_RANGE_512DPS | ODR_1000HZ);
  Wire.endTransmission();

  // Configure LPF (CTRL5)
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_CTRL5);
  Wire.write(0x00);  // LPF off for both
  Wire.endTransmission();

  // Enable sensors (CTRL7)
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_CTRL7);
  Wire.write(CTRL7_ACC_EN | CTRL7_GYR_EN | CTRL7_SYNC_EN);
  Wire.endTransmission();

  // Calculate scale factors
  // Accel: 4G = 4 * 9.81 m/s^2, 16-bit signed = 32768
  accelScale_ = 4.0f * 9.81f / 32768.0f;  // m/s^2 per LSB
  // Gyro: 512 DPS, 16-bit signed
  gyroScale_ = 512.0f / 32768.0f;  // dps per LSB

  initialized_ = true;
  Serial.println("QMI8658 initialized successfully");
  return true;
}

bool Imu::read(ImuData &out) {
  if (!initialized_) return false;

  // Read accelerometer (6 bytes from 0x35)
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(0x35);  // AX_L
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(IMU_ADDR, (uint8_t)6) != 6) return false;

  uint8_t buf[6];
  for (int i = 0; i < 6; i++) buf[i] = Wire.read();

  int16_t rawAx = (int16_t)(buf[1] << 8 | buf[0]);
  int16_t rawAy = (int16_t)(buf[3] << 8 | buf[2]);
  int16_t rawAz = (int16_t)(buf[5] << 8 | buf[4]);

  out.ax = rawAx * accelScale_;
  out.ay = rawAy * accelScale_;
  out.az = rawAz * accelScale_;

  // Read gyroscope (6 bytes from 0x3B)
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(0x3B);  // GX_L
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(IMU_ADDR, (uint8_t)6) != 6) return false;

  for (int i = 0; i < 6; i++) buf[i] = Wire.read();

  int16_t rawGx = (int16_t)(buf[1] << 8 | buf[0]);
  int16_t rawGy = (int16_t)(buf[3] << 8 | buf[2]);
  int16_t rawGz = (int16_t)(buf[5] << 8 | buf[4]);

  out.gx = rawGx * gyroScale_;
  out.gy = rawGy * gyroScale_;
  out.gz = rawGz * gyroScale_;

  out.valid = true;
  return true;
}

bool Imu::dataReady() {
  if (!initialized_) return false;

  Wire.beginTransmission(IMU_ADDR);
  Wire.write(QMI8658_STATUS0);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(IMU_ADDR, (uint8_t)1) != 1) return false;

  uint8_t status = Wire.read();
  // Bit 0 = accel data ready, Bit 1 = gyro data ready
  return (status & 0x03) == 0x03;
}