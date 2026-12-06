#include "headinghold.h"
#include <Arduino.h>
#include "config.h"
#include "imu.h"
#include "motors.h"

namespace headinghold {

namespace {
bool on = true;
float targetYaw = 0, lastTrim = 0;
uint32_t lastMs = 0;
}  // namespace

void begin(bool enabled) { on = enabled; }
bool enabled() { return on; }
void setEnabled(bool e) { on = e; }

void capture() {
  targetYaw = imu::yawTotal();
  lastTrim = 0;
}

void apply(float left, float right) {
  uint32_t now = millis();
  if (!on || !imu::active()) {
    lastTrim = 0;
    motors::adjust(left, right);
    return;
  }
  if (now - lastMs < HOLD_EVERY_MS) return;  // the IMU only updates at 50 Hz
  lastMs = now;
  // Positive error: the rover has turned right of the target, so it must turn left.
  float u = HOLD_KP * (targetYaw - imu::yawTotal()) - HOLD_KD * imu::yawRate();
  u = constrain(u, -HOLD_MAX, HOLD_MAX);
  lastTrim = u;
  // Slow the wheel on the side it should turn toward.
  if (u > 0) left *= 1 - u;
  else right *= 1 + u;
  motors::adjust(left, right);
}

float trim() { return lastTrim; }

}  // namespace headinghold
