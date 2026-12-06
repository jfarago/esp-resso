// IMU-based protection: tip-over (stops and blocks the motors) and bump detection (collision while driving).
#pragma once
#include <stdint.h>

namespace safety {

void loop(uint32_t now);  // call every pass, after imu::loop
bool tipped();            // rolled or pitched past TIP_DEG; motors::set() refuses to drive until righted
bool takeBump();          // true once per bump while driving forward, if it happened within BUMP_REACT_MS

}  // namespace safety
