// QMI8658 six-axis IMU (accelerometer + gyroscope) on I2C 0x6B
#ifndef HW_IMU_H
#define HW_IMU_H

#include <stdint.h>

struct ImuData {
  float ax = 0, ay = 0, az = 0;  // acceleration in g
  float gx = 0, gy = 0, gz = 0;  // angular velocity in dps
  bool valid = false;
};

class Imu {
 public:
  Imu();
  bool begin();
  // Read latest accelerometer and gyroscope data
  bool read(ImuData &out);
  // Check if new data is ready
  bool dataReady();

 private:
  bool initialized_ = false;
  // Scale factors for raw to physical units
  float accelScale_ = 0.0f;
  float gyroScale_ = 0.0f;
};

#endif