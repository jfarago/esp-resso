// Left/right BH1750 ambient light sensors (continuous high-resolution mode), lux. Each sits on its own mux
// channel, so both use address 0x23.
#pragma once

namespace light {

void begin();                       // Wire and mux must already be started; logs if a sensor is missing
bool ready();                       // both sensors responded at begin()
bool read(float& left, float& right);  // latest lux from each; false if either read fails
void sleep();                       // power both sensors down (about 0.01 uA each)
void wake();                        // restart continuous measurement; the first reading needs LIGHT_FIRST_READ_MS

}  // namespace light
