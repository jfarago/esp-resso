// TB6612FNG dual motor driver: left = channel A, right = channel B.
#pragma once
#include <stdint.h>

namespace motors {

void begin();                      // pins set up, driver stays in standby until set() is called
void set(float left, float right);  // -1..1 (negative = reverse); enables the driver
void adjust(float left, float right);  // like set(), but a small trim: does not restart the bump settle time
void adjust(float left, float right);  // like set(), but for small trims: does not restart the bump settle time
void stop();                       // coast, then put the driver in standby

// What was last commanded (-1..1) and when it last changed, for the safety checks.
void commanded(float& left, float& right);
uint32_t changedAt();

}  // namespace motors
