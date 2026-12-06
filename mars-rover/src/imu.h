// LSM6DSOX 6-axis IMU (accelerometer + gyroscope) on the main I2C bus, address IMU_ADDR.
#pragma once
#include <stdint.h>

namespace imu {

// Body frame (see IMU_ORIENT in config.h): x forward, y left, z up. Angles are in degrees.
struct Sample {
  float ax, ay, az;  // acceleration, g
  float gx, gy, gz;  // rotation rate, degrees per second, gyro bias removed
};

void begin();               // Wire must already be started; logs and stays disabled if the sensor is missing
bool active();              // ready and awake: heading, tilt and yawTotal are being updated
bool ready();               // sensor responded at begin()
bool read(Sample& s);       // latest sample in the body frame; false if not ready or the read fails
void loop(uint32_t now);    // call every pass: reads at ~50 Hz while awake and updates the values below
void sleep();               // power both sensors down
void wake();               // back to 104 Hz; the first sample needs about LIGHT_FIRST_READ_MS

// Gyro bias. calibrate() averages the gyro for `ms` with the rover held still, and saves it to flash.
// It blocks for that long, and returns false (keeping the old bias) if the rover moved or the sensor failed.
bool calibrate(uint16_t ms = 1000);
bool calibrated();                              // a bias was saved or calibrate() has succeeded
void gyroBias(float& x, float& y, float& z);    // current bias, deg/s, in the body frame

// Fused state, updated by loop(). Integrates only while the sensors are awake; a gap longer than
// 100 ms (light sleep) is skipped, not integrated.
float heading();         // gyro Z integrated, degrees in (-180, 180], positive = turning left. Drifts.
void zeroHeading();
float yawTotal();        // gyro Z integrated without wrapping or zeroing: degrees turned, positive = left. For measuring turns
float pitch();           // positive = nose up. Gyro short term, accel long term, no drift
float roll();            // positive = right side down. Same filter
float yawRate();         // deg/s, positive = turning left
float accelMagnitude();  // g, about 1 at rest
float jolt();            // largest accel deviation from its slow average (g) since the last call, then resets
float joltDisplay();     // same peak, but a separate accumulator for `imu live`, so it never steals from jolt()
float vibration();       // g RMS of the accel minus its slow average, over about 0.5 s

}  // namespace imu
