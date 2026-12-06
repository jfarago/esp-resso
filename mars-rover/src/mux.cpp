#include "mux.h"
#include <Arduino.h>
#include <Wire.h>
#include "config.h"
#include "netlog.h"

namespace mux {

namespace {

constexpr int NONE = -1;
int current = NONE;  // channel last written, to skip redundant writes (-1 = unknown or none)
bool up = false;

bool write(uint8_t mask) {
  Wire.beginTransmission(MUX_ADDR);
  Wire.write(mask);
  return Wire.endTransmission() == 0;
}

}  // namespace

void reset() {
  pinMode(PIN_MUX_RESET, OUTPUT);
  digitalWrite(PIN_MUX_RESET, LOW);
  delayMicroseconds(10);  // datasheet minimum is a few hundred ns
  digitalWrite(PIN_MUX_RESET, HIGH);
  delayMicroseconds(10);
  current = NONE;
}

bool begin() {
  reset();
  up = write(0);
  netlog::out.println(up ? "[mux] PCA9548 ready" : "[mux] PCA9548 not found");
  return up;
}

bool ready() { return up; }

bool select(uint8_t channel) {
  if (channel > 7) return false;
  if (current == channel) return true;
  if (!write(1 << channel)) {
    current = NONE;  // unknown state now
    return false;
  }
  current = channel;
  return true;
}

void deselect() {
  if (write(0)) current = NONE;
}

}  // namespace mux
