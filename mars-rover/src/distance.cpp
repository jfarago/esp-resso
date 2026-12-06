#include "distance.h"
#include <Arduino.h>
#include <VL53L0X.h>
#include <Wire.h>
#include "config.h"
#include "mux.h"
#include "netlog.h"

namespace distance {

namespace {

struct Unit {
  VL53L0X dev;
  uint8_t channel;
  int offsetMm;
  const char* name;
  bool up;
};

Unit front{{}, MUX_CH_DIST_FRONT, DIST_SENSOR_OFFSET_MM, "front", false};
Unit back{{}, MUX_CH_DIST_BACK, DIST_BACK_SENSOR_OFFSET_MM, "back", false};
float buffer = DIST_BUFFER_IN;

Unit& unit(Side s) { return s == Side::Front ? front : back; }

void init(Unit& u) {
  u.up = mux::select(u.channel);
  if (u.up) {
    u.dev.setTimeout(DIST_TIMEOUT_MS);
    u.up = u.dev.init();
  }
  netlog::out.printf("[distance] VL53L0X %s %s\n", u.name, u.up ? "ready" : "not found");
}

}  // namespace

void begin() {
  init(front);
  init(back);
}

bool ready(Side s) { return unit(s).up; }

int readMm(Side s) {
  Unit& u = unit(s);
  if (!u.up || !mux::select(u.channel)) return -1;
  uint16_t mm = u.dev.readRangeSingleMillimeters();
  if (u.dev.timeoutOccurred()) return -1;
  return mm >= OUT_OF_RANGE_MM ? OUT_OF_RANGE_MM : mm;
}

float clearanceIn(int mm, Side s) { return (mm - unit(s).offsetMm) / 25.4f; }
float bufferIn() { return buffer; }
void setBufferIn(float in) { buffer = in; }

}  // namespace distance
