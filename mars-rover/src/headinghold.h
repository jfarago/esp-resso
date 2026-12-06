// Straight-line driving: trims the left/right power from the gyro heading error, so open-loop drift is corrected.
#pragma once
#include <stdint.h>

namespace headinghold {

void begin(bool enabled);     // saved setting from flash
bool enabled();
void setEnabled(bool on);
void capture();               // aim at the heading the rover has right now
// Drive `left`/`right` (-1..1 base power) corrected toward the captured heading. Call every pass while driving
// forward; without a running IMU or when disabled it just drives the base power.
void apply(float left, float right);
float trim();                 // last correction, -1..1, positive = steering left (for `imu live`)

}  // namespace headinghold
