#include "odometer.h"
#include <Arduino.h>
#include <Preferences.h>
#include "config.h"

namespace odometer {

namespace {

Preferences prefs;
float ipsFull = INCHES_PER_SEC_FULL;
float curL = 0, curR = 0;
float odoL = 0, odoR = 0, total = 0, pending = 0;
uint32_t lastMs = 0, savedAt = 0;

// Adds the distance covered at the current power since the last call.
void account() {
  uint32_t now = millis();
  float k = ipsFull * (now - lastMs) / 1000.0f;
  lastMs = now;
  odoL += curL * k;
  odoR += curR * k;
  float center = fabsf(curL + curR) / 2 * k;
  total += center;
  pending += center;
}

void save() {
  prefs.putFloat("odoL", odoL);
  prefs.putFloat("odoR", odoR);
  prefs.putFloat("odoT", total);
  savedAt = millis();
}

bool driving() { return curL != 0 || curR != 0; }

}  // namespace

void begin() {
  prefs.begin("rover", false);
  odoL = prefs.getFloat("odoL", 0);
  odoR = prefs.getFloat("odoR", 0);
  total = prefs.getFloat("odoT", 0);
  lastMs = millis();
}

void motorsChanged(float left, float right) {
  account();
  bool was = driving();
  curL = constrain(left, -1.0f, 1.0f);
  curR = constrain(right, -1.0f, 1.0f);
  if (!was && driving()) savedAt = millis();
  if (was && !driving()) save();
}

void loop(uint32_t now) {
  if (driving() && now - savedAt >= ODO_SAVE_MS) {
    account();
    save();
  }
}

float leftIn() { account(); return odoL; }
float rightIn() { account(); return odoR; }
float totalIn() { account(); return total; }

void reset() {
  account();
  odoL = odoR = total = 0;
  save();
}

float inchesPerSecFull() { return ipsFull; }

void setInchesPerSecFull(float ips) {
  account();  // distance so far used the old calibration
  ipsFull = ips;
}

float takeInches() {
  account();
  float v = pending;
  pending = 0;
  return v;
}

}  // namespace odometer
