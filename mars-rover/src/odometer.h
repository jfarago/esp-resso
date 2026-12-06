// Open-loop distance estimate. motors.cpp reports every power change, so manual moves, explore and seek
// all count. Totals are saved in flash ("rover" namespace), which a normal flash does not erase.
#pragma once
#include <stdint.h>

// Values are real inches. `odo` and the sol totals display them as "mission feet" (1 inch = 1 ft).

namespace odometer {

void begin();                              // loads totals and calibration; call before the motors run
void motorsChanged(float left, float right);  // new motor power, -1..1 (0, 0 = stopped)
void loop(uint32_t now);                   // saves now and then during long drives

float leftIn();   // inches per side, signed (forward positive)
float rightIn();
float totalIn();  // inches the rover's center travelled, either direction (spinning in place adds nothing)
void reset();

float inchesPerSecFull();  // calibration: ground speed at 100% power
void setInchesPerSecFull(float ips);  // does not save; commands.cpp owns the "ips" setting

float takeInches();  // center distance since the last call (for per-sol totals); unaffected by reset()

}  // namespace odometer
