#include "power.h"
#include <Arduino.h>
#include <WiFi.h>
#include <Wire.h>
#include <esp_sleep.h>
#include "config.h"
#include "distance.h"
#include "drivemode.h"
#include "imu.h"
#include "light.h"
#include "mux.h"
#include "net.h"
#include "netlog.h"

namespace power {

namespace {

uint32_t lastActiveMs = 0;
bool idle = false;
bool forced = false;
uint32_t wifiWakes = 0;
bool sensorsAwake = false;  // sensors are measuring (not in their low-power modes)
bool initialized = false;   // Wire is started and the sensors have had one bring-up attempt

}  // namespace

void begin() {
  // MAX_MODEM wakes for every Nth beacon (listen interval, SDK default 3 = ~300 ms) instead of every
  // DTIM beacon. Costs up to that much latency on the first nc/OTA packet after idle.
  WiFi.setSleep(WIFI_PS_MAX_MODEM);
  lastActiveMs = millis();
}

void setForced(bool f) {
  forced = f;
  lastActiveMs = millis();  // leaves time to flush the reply before sleeping
}

bool sleeping() { return idle; }

uint32_t takeWifiWakes() {
  uint32_t n = wifiWakes;
  wifiWakes = 0;
  return n;
}

namespace {

// The sensors stay powered (from the mux board), so "off" means each one's own low-power mode.
void sensorsSleep() {
  if (!sensorsAwake) return;
  light::sleep();
  imu::sleep();
  mux::deselect();
  sensorsAwake = false;
}

bool allReady() { return mux::ready() && distance::ready() && light::ready() && imu::ready(); }

}  // namespace

void sensorsWake() {
  if (sensorsAwake) {
    if (allReady() || drivemode::active()) return;
    // Something failed to start earlier: try the whole bring-up again, resetting the mux first.
  } else if (initialized && allReady()) {
    light::wake();
    imu::wake();
    sensorsAwake = true;
    delay(LIGHT_FIRST_READ_MS);  // a BH1750 reads 0 until its first measurement finishes
    return;
  }
  if (!initialized) {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_HZ);
    initialized = true;
  }
  if (mux::begin()) {
    distance::begin();
    light::begin();
  }
  imu::begin();  // on the main bus, independent of the mux
  sensorsAwake = true;
  delay(LIGHT_FIRST_READ_MS);
}

void deepSleepQuiet(uint32_t ms) {
  sensorsSleep();
  esp_sleep_enable_timer_wakeup((uint64_t)ms * 1000);
  esp_deep_sleep_start();
}

void deepSleep(uint32_t ms) {
  netlog::loop();
  delay(300);  // let the reply reach the nc client
  Serial.flush();
  WiFi.disconnect(true);
  deepSleepQuiet(ms);
}

void loop(uint32_t now, bool busy) {
  // Without Wi-Fi there is nothing to wake for (and the reconnect timer needs the CPU), so stay awake.
  uint32_t idleMs = forced ? POWER_WAKE_WINDOW_MS : POWER_IDLE_MS;
  if (busy || !net::connected()) {
    if (idle) {
      char ts[16];
      netlog::stamp(ts, sizeof(ts));
      netlog::out.printf("%s [power] active, light sleep off\n", ts);
    }
    idle = false;
    lastActiveMs = now;
    return;
  }
  if (now - lastActiveMs < idleMs) return;
  if (!idle) {
    idle = true;
    char ts[16];
    netlog::stamp(ts, sizeof(ts));
    netlog::out.printf("%s [power] %s, light sleep (wake on Wi-Fi or every %lu s)\n", ts,
                       forced ? "sleep mode" : "idle", (unsigned long)(POWER_SLEEP_TIMER_MS / 1000));
  }

  sensorsSleep();  // stay in low-power mode across wakes; sensorsWake() restores them on demand

  Serial.flush();
  esp_sleep_enable_timer_wakeup((uint64_t)POWER_SLEEP_TIMER_MS * 1000);
  esp_sleep_enable_wifi_wakeup();
  esp_light_sleep_start();

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  if (cause == ESP_SLEEP_WAKEUP_WIFI) {
    // Traffic for us (maybe a new nc connection): stay awake long enough for lwIP/loop() to see it.
    lastActiveMs = millis() - idleMs + POWER_WAKE_WINDOW_MS;
    wifiWakes++;
  }
}

}  // namespace power
