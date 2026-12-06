#include "light.h"
#include <Arduino.h>
#include <Wire.h>
#include "config.h"
#include "mux.h"
#include "netlog.h"

namespace light {

namespace {

bool up = false;

bool command(uint8_t channel, uint8_t op) {
  if (!mux::select(channel)) return false;
  Wire.beginTransmission(LIGHT_ADDR);
  Wire.write(op);
  return Wire.endTransmission() == 0;
}

bool start(uint8_t channel) {
  return command(channel, 0x01) &&  // power on
         command(channel, 0x10);    // continuous high-resolution mode, 120 ms per measurement
}

bool readOne(uint8_t channel, float& lux) {
  if (!mux::select(channel)) return false;
  if (Wire.requestFrom(LIGHT_ADDR, (uint8_t)2) != 2) return false;
  uint16_t raw = (uint16_t)Wire.read() << 8;
  raw |= Wire.read();
  lux = raw / 1.2f;
  return true;
}

}  // namespace

void begin() {
  bool l = start(MUX_CH_LIGHT_LEFT), r = start(MUX_CH_LIGHT_RIGHT);
  up = l && r;
  netlog::out.printf("[light] BH1750 left %s, right %s\n", l ? "ready" : "missing", r ? "ready" : "missing");
}

bool ready() { return up; }

bool read(float& left, float& right) {
  return up && readOne(MUX_CH_LIGHT_LEFT, left) && readOne(MUX_CH_LIGHT_RIGHT, right);
}

void sleep() {
  if (!up) return;
  command(MUX_CH_LIGHT_LEFT, 0x00);  // power down
  command(MUX_CH_LIGHT_RIGHT, 0x00);
}

void wake() {
  if (!up) return;
  start(MUX_CH_LIGHT_LEFT);
  start(MUX_CH_LIGHT_RIGHT);
}

}  // namespace light
