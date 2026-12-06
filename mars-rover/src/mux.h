// Adafruit PCA9548 8-channel I2C mux. Everything behind it (the BH1750s and VL53L0Xs) must be reached by
// selecting its channel first. One channel is open at a time.
#pragma once
#include <stdint.h>

namespace mux {

bool begin();                 // Wire must already be started; resets the mux and checks that it answers
bool ready();                 // the mux answered at begin()
bool select(uint8_t channel); // open one channel (0-7), closing the others; false if the mux doesn't answer
void deselect();              // close all channels, leaving only the main bus (mux and IMU) visible
void reset();                 // pulse RST (if wired) and forget the selected channel; recovers a hung bus

}  // namespace mux
