// VL53L0X time-of-flight distance sensors: front and back, each on its own mux channel (both at 0x29).
#pragma once

namespace distance {

enum class Side { Front, Back };

void begin();     // starts both VL53L0Xs (Wire and mux must already be started); logs and leaves a sensor disabled if it is missing
bool ready(Side s = Side::Front);  // that sensor initialised
constexpr int OUT_OF_RANGE_MM = 8190;  // readMm() value when nothing is in range

int readMm(Side s = Side::Front);  // single-shot range in mm (OUT_OF_RANGE_MM if nothing in range), or -1 on failure/timeout

// Space between that end of the rover and the obstacle, in inches (negative if the reading is below the
// sensor's offset).
float clearanceIn(int mm, Side s = Side::Front);

float bufferIn();           // clearance to keep from obstacles (same for both ends)
void setBufferIn(float in);

}  // namespace distance
