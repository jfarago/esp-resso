// LSM6DSOX 6-axis IMU (accelerometer + gyroscope) on the main I2C bus, address IMU_ADDR.
#pragma once

namespace imu {

struct Sample {
  float ax, ay, az;  // acceleration, g
  float gx, gy, gz;  // rotation rate, degrees per second
};

void begin();               // Wire must already be started; logs and stays disabled if the sensor is missing
bool ready();               // sensor responded at begin()
bool read(Sample& s);       // latest sample; false if not ready or the read fails
void sleep();               // power both sensors down
void wake();               // back to 104 Hz; the first sample needs about LIGHT_FIRST_READ_MS

}  // namespace imu
