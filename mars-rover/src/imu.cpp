#include "imu.h"
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <math.h>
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

constexpr uint32_t LOOP_MS = 20;            // 50 Hz
constexpr uint32_t MAX_GAP_MS = 100;        // longer than this between reads: do not integrate across it
constexpr float FUSE_ALPHA = 0.98f;         // complementary filter weight on the gyro
constexpr float ACCEL_TRUST_G = 0.2f;       // ignore accel for tilt when |a| is off 1 g by more than this
constexpr float GRAVITY_TAU_S = 1.0f;       // slow average that stands in for gravity when finding vibration
constexpr float VIBE_TAU_S = 0.5f;
constexpr float STILL_MAX_DPS = 3.0f;       // calibrate() rejects a gyro spread wider than this

bool up = false;
bool awake = false;
bool haveBias = false;
float bias[3] = {0, 0, 0};                  // body frame
Sample bodyLast;

float yawTotalDeg = 0, headingDeg = 0, pitchDeg = 0, rollDeg = 0, yawRateDps = 0, accelMag = 1, vibeRms = 0;
float gravLp[3] = {0, 0, 0}, vibeSq = 0, joltPeak = 0, joltShown = 0;
uint32_t lastMs = 0;
bool fresh = true;                          // next sample re-seeds the filters from the accelerometer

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

// One sample in the body frame, gyro bias not removed.
bool readBody(Sample& s) {
  uint8_t b[12];
  if (!up || !readRegs(REG_OUT_G, b, sizeof(b))) return false;
  auto v = [&](int i) { return (int16_t)(b[i] | (b[i + 1] << 8)); };
  float g[3] = {v(0) * DPS_PER_LSB, v(2) * DPS_PER_LSB, v(4) * DPS_PER_LSB};
  float a[3] = {v(6) * G_PER_LSB, v(8) * G_PER_LSB, v(10) * G_PER_LSB};
  float go[3], ao[3];
  for (int r = 0; r < 3; r++) {
    go[r] = ao[r] = 0;
    for (int c = 0; c < 3; c++) {
      go[r] += IMU_ORIENT[r][c] * g[c];
      ao[r] += IMU_ORIENT[r][c] * a[c];
    }
  }
  s.gx = go[0]; s.gy = go[1]; s.gz = go[2];
  s.ax = ao[0]; s.ay = ao[1]; s.az = ao[2];
  return true;
}

void loadBias() {
  Preferences p;
  if (!p.begin("imu", true)) return;
  haveBias = p.isKey("gbx");
  if (haveBias) {
    bias[0] = p.getFloat("gbx");
    bias[1] = p.getFloat("gby");
    bias[2] = p.getFloat("gbz");
  }
  p.end();
}

float wrap180(float d) {
  while (d > 180) d -= 360;
  while (d <= -180) d += 360;
  return d;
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
    loadBias();
  }
  netlog::out.printf("[imu] LSM6DSOX %s\n", up ? "ready" : "not found");
}

bool ready() { return up; }
bool active() { return up && awake; }

void sleep() {
  awake = false;
  if (!up) return;
  writeReg(REG_CTRL1_XL, 0);
  writeReg(REG_CTRL2_G, 0);
}

void wake() {
  if (!up) return;
  writeReg(REG_CTRL1_XL, ACCEL_ON);
  writeReg(REG_CTRL2_G, GYRO_ON);
  awake = true;
  fresh = true;
  lastMs = 0;
}

bool read(Sample& s) {
  if (!readBody(s)) return false;
  s.gx -= bias[0];
  s.gy -= bias[1];
  s.gz -= bias[2];
  return true;
}

bool calibrate(uint16_t ms) {
  if (!up) return false;
  float sum[3] = {0, 0, 0}, lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
  int n = 0;
  uint32_t start = millis();
  while (millis() - start < ms) {
    Sample s;
    if (readBody(s)) {
      float g[3] = {s.gx, s.gy, s.gz};
      for (int i = 0; i < 3; i++) {
        sum[i] += g[i];
        if (g[i] < lo[i]) lo[i] = g[i];
        if (g[i] > hi[i]) hi[i] = g[i];
      }
      n++;
    }
    delay(10);
  }
  if (n < 20) return false;
  for (int i = 0; i < 3; i++) {
    if (hi[i] - lo[i] > STILL_MAX_DPS) return false;
  }
  for (int i = 0; i < 3; i++) bias[i] = sum[i] / n;
  haveBias = true;
  Preferences p;
  if (p.begin("imu", false)) {
    p.putFloat("gbx", bias[0]);
    p.putFloat("gby", bias[1]);
    p.putFloat("gbz", bias[2]);
    p.end();
  }
  fresh = true;
  lastMs = 0;
  return true;
}

bool calibrated() { return haveBias; }

void gyroBias(float& x, float& y, float& z) {
  x = bias[0];
  y = bias[1];
  z = bias[2];
}

void loop(uint32_t now) {
  if (!up || !awake || now - lastMs < LOOP_MS) return;
  Sample s;
  if (!read(s)) return;
  float dt = (now - lastMs) / 1000.0f;
  bool gap = lastMs == 0 || now - lastMs > MAX_GAP_MS;
  lastMs = now;

  float a[3] = {s.ax, s.ay, s.az};
  accelMag = sqrtf(s.ax * s.ax + s.ay * s.ay + s.az * s.az);
  yawRateDps = s.gz;

  float accPitch = atan2f(s.ax, sqrtf(s.ay * s.ay + s.az * s.az)) * RAD_TO_DEG;
  float accRoll = atan2f(s.ay, s.az) * RAD_TO_DEG;
  if (fresh) {
    pitchDeg = accPitch;
    rollDeg = accRoll;
    for (int i = 0; i < 3; i++) gravLp[i] = a[i];
    vibeSq = 0;
    fresh = false;
    return;
  }
  if (gap) return;  // slept or stalled: keep the old state and resume from the next sample

  yawTotalDeg += s.gz * dt;
  headingDeg = wrap180(headingDeg + s.gz * dt);
  // Pitch is rotation about the left axis, which is the opposite sense to a right-hand rotation about y.
  pitchDeg += -s.gy * dt;
  rollDeg += s.gx * dt;
  if (fabsf(accelMag - 1.0f) < ACCEL_TRUST_G) {
    pitchDeg = FUSE_ALPHA * pitchDeg + (1 - FUSE_ALPHA) * accPitch;
    rollDeg = FUSE_ALPHA * rollDeg + (1 - FUSE_ALPHA) * accRoll;
  }

  float kg = dt / (GRAVITY_TAU_S + dt), kv = dt / (VIBE_TAU_S + dt);
  float d2 = 0;
  for (int i = 0; i < 3; i++) {
    gravLp[i] += kg * (a[i] - gravLp[i]);
    float d = a[i] - gravLp[i];
    d2 += d * d;
  }
  joltPeak = fmaxf(joltPeak, sqrtf(d2));
  joltShown = fmaxf(joltShown, sqrtf(d2));
  vibeSq += kv * (d2 - vibeSq);
  vibeRms = sqrtf(vibeSq);
}

float heading() { return headingDeg; }
void zeroHeading() { headingDeg = 0; }
float yawTotal() { return yawTotalDeg; }
float pitch() { return pitchDeg; }
float roll() { return rollDeg; }
float yawRate() { return yawRateDps; }
float accelMagnitude() { return accelMag; }
float jolt() {
  float j = joltPeak;
  joltPeak = 0;
  return j;
}
float joltDisplay() {
  float j = joltShown;
  joltShown = 0;
  return j;
}
float vibration() { return vibeRms; }


}  // namespace imu
