#include "imu.h"
#include <Arduino.h>
#include <Wire.h>
#include "config.h"
#include "netlog.h"

namespace imu {

namespace {

constexpr uint8_t REG_WHO_AM_I = 0x0F;  // reads 0x6C
constexpr uint8_t REG_CTRL1_XL = 0x10;  // accelerometer rate and range
constexpr uint8_t REG_CTRL2_G = 0x11;   // gyroscope rate and range
constexpr uint8_t REG_CTRL3_C = 0x12;   // BDU, auto-increment, software reset
constexpr uint8_t REG_OUT_G = 0x22;     // gyro X,Y,Z then accel X,Y,Z, 16-bit little endian

// 104 Hz, accel +-4 g, gyro +-500 dps. Rate 0 = power down.
constexpr uint8_t ACCEL_ON = 0x48;
constexpr uint8_t GYRO_ON = 0x44;
constexpr float G_PER_LSB = 0.000122f;      // +-4 g: 0.122 mg/LSB
constexpr float DPS_PER_LSB = 0.0175f;      // +-500 dps: 17.5 mdps/LSB

bool up = false;

bool writeReg(uint8_t reg, uint8_t v) {
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(reg);
  Wire.write(v);
  return Wire.endTransmission() == 0;
}

bool readRegs(uint8_t reg, uint8_t* buf, uint8_t n) {
  Wire.beginTransmission(IMU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(IMU_ADDR, n) != n) return false;
  for (uint8_t i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}

}  // namespace

void begin() {
  uint8_t id = 0;
  up = readRegs(REG_WHO_AM_I, &id, 1) && id == 0x6C;
  if (up) {
    writeReg(REG_CTRL3_C, 0x01);  // software reset
    delay(15);
    up = writeReg(REG_CTRL3_C, 0x44);  // block data update, register auto-increment
    wake();
  }
  netlog::out.printf("[imu] LSM6DSOX %s\n", up ? "ready" : "not found");
}

bool ready() { return up; }

void sleep() {
  if (!up) return;
  writeReg(REG_CTRL1_XL, 0);
  writeReg(REG_CTRL2_G, 0);
}

void wake() {
  if (!up) return;
  writeReg(REG_CTRL1_XL, ACCEL_ON);
  writeReg(REG_CTRL2_G, GYRO_ON);
}

bool read(Sample& s) {
  uint8_t b[12];
  if (!up || !readRegs(REG_OUT_G, b, sizeof(b))) return false;
  auto v = [&](int i) { return (int16_t)(b[i] | (b[i + 1] << 8)); };
  s.gx = v(0) * DPS_PER_LSB;
  s.gy = v(2) * DPS_PER_LSB;
  s.gz = v(4) * DPS_PER_LSB;
  s.ax = v(6) * G_PER_LSB;
  s.ay = v(8) * G_PER_LSB;
  s.az = v(10) * G_PER_LSB;
  return true;
}

}  // namespace imu
