#include "mission.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <battery.h>
#include <esp_system.h>
#include <stdarg.h>
#include <time.h>
#include "config.h"
#include "net.h"
#include "netlog.h"
#include "odometer.h"
#include "solmath.h"

namespace mission {

namespace {

const char* LOG_PATH = "/log.txt";
const char* OLD_PATH = "/log.old";
constexpr int64_t TIME_VALID_AFTER = 1700000000;  // the clock starts near 0 until it is set

// Running totals for one sol, saved as a blob so a reboot keeps them.
struct Totals {
  int32_t sol;  // -1 = none yet
  float inches;
  uint32_t obstacles;
  float vMin, vMax;  // 0 = no battery reading yet
};

Preferences prefs;
bool fsUp = false;
int64_t landing = 0;  // epoch seconds, 0 = not landed
Totals totals = {-1, 0, 0, 0, 0};
bool dirty = false;
bool ntpStarted = false;
bool bootLogged = false;
uint32_t lastTickMs = 0, savedAt = 0;

bool timeKnown() { return time(nullptr) > TIME_VALID_AFTER; }

solmath::SolTime nowSol() { return solmath::solTime(landing, time(nullptr), SOL_SECONDS); }

void saveTotals() {
  prefs.putBytes("totals", &totals, sizeof(totals));
  dirty = false;
  savedAt = millis();
}

void append(const char* line) {
  netlog::out.printf("[mission] %s\n", line);
  if (!fsUp) return;
  File f = LittleFS.open(LOG_PATH, "a");
  if (f && f.size() + strlen(line) + 1 > MISSION_LOG_FILE_BYTES) {
    f.close();
    LittleFS.remove(OLD_PATH);
    LittleFS.rename(LOG_PATH, OLD_PATH);
    f = LittleFS.open(LOG_PATH, "a");
  }
  if (!f || f.printf("%s\n", line) == 0) netlog::out.println("[mission] could not write the log");
  if (f) f.close();
}

void summaryText(char* buf, size_t n) {
  int len = snprintf(buf, n, "%.0f ft, %lu obstacles", totals.inches, (unsigned long)totals.obstacles);
  if (totals.vMax > 0 && len > 0 && (size_t)len < n)
    snprintf(buf + len, n - len, ", battery %.2f-%.2f V", totals.vMin, totals.vMax);
}

// Brings the totals up to date and, on a new sol, writes the previous one's summary.
void updateTotals() {
  if (!landing || !timeKnown()) return;  // distance waits in the odometer until the sol is known
  int32_t sol = nowSol().sol;
  float in = odometer::takeInches();
  if (totals.sol < 0 || sol > totals.sol) {
    if (totals.sol >= 0) {
      char s[80], line[112];
      summaryText(s, sizeof(s));
      snprintf(line, sizeof(line), "SOL %ld SUMMARY: %s", (long)totals.sol, s);
      append(line);
    }
    totals = {sol, 0, 0, 0, 0};
    saveTotals();
  }
  if (in > 0) {
    totals.inches += in;
    dirty = true;
  }
  float v = battery::volts();
  if (battery::present() && v > 0) {
    if (totals.vMax == 0 || v < totals.vMin) {
      totals.vMin = v;
      dirty = true;
    }
    if (v > totals.vMax) {
      totals.vMax = v;
      dirty = true;
    }
  }
}

void stampText(char* buf, size_t n) {
  if (landing && timeKnown()) {
    solmath::SolTime t = nowSol();
    snprintf(buf, n, "SOL %ld +%02lu:%02lu", (long)t.sol, (unsigned long)t.hours, (unsigned long)t.minutes);
  } else {
    char up[16];
    netlog::stamp(up, sizeof(up));
    snprintf(buf, n, "SOL -- %s", up);
  }
}

void write(const char* text) {
  updateTotals();  // so a new sol's summary comes before its first entry
  char stamp[32], line[160];
  stampText(stamp, sizeof(stamp));
  snprintf(line, sizeof(line), "%s %s", stamp, text);
  append(line);
  if (dirty) saveTotals();
}

const char* resetCause() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_DEEPSLEEP: return "woke from deep sleep";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    default: return "reset";
  }
}

// The boot entry waits a while for network time, but always comes before any other entry.
void logBoot() {
  if (bootLogged) return;
  bootLogged = true;
  char text[64];
  snprintf(text, sizeof(text), "Systems online (cause: %s)", resetCause());
  write(text);
}

// Calls fn for each stored line, oldest first, that belongs to `sol` (any sol if negative).
template <typename Fn>
void eachLine(int sol, Fn fn) {
  char prefix[20];
  snprintf(prefix, sizeof(prefix), "SOL %d ", sol);
  const char* paths[] = {OLD_PATH, LOG_PATH};
  for (const char* path : paths) {
    if (!LittleFS.exists(path)) continue;
    File f = LittleFS.open(path, "r");
    char line[160];
    while (f && f.available()) {
      size_t len = f.readBytesUntil('\n', line, sizeof(line) - 1);
      line[len] = 0;
      if (len && (sol < 0 || !strncmp(line, prefix, strlen(prefix)))) fn(line);
    }
    if (f) f.close();
  }
}

}  // namespace

void begin() {
  fsUp = LittleFS.begin(true);  // formats the data partition on first use
  if (!fsUp) netlog::out.println("[mission] log storage unavailable, entries will not be saved");
  prefs.begin("mission", false);
  landing = prefs.getLong64("landing", 0);
  if (prefs.getBytesLength("totals") == sizeof(totals)) prefs.getBytes("totals", &totals, sizeof(totals));
}

void loop(uint32_t now) {
  if (!ntpStarted && net::connected()) {
    configTime(0, 0, NTP_SERVER_1, NTP_SERVER_2);  // UTC; resyncs periodically on its own
    ntpStarted = true;
  }
  if (!bootLogged && (timeKnown() || now >= MISSION_BOOT_WAIT_MS)) logBoot();
  if (now - lastTickMs < MISSION_TICK_MS) return;
  lastTickMs = now;
  if (bootLogged) updateTotals();
  if (dirty && now - savedAt >= MISSION_SAVE_MS) saveTotals();
}

void event(const char* fmt, ...) {
  char text[128];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof(text), fmt, ap);
  va_end(ap);
  logBoot();
  write(text);
}

void obstacle() {
  updateTotals();
  if (totals.sol < 0) return;  // no mission day to count it toward
  totals.obstacles++;
  dirty = true;
}

bool landed() { return landing != 0; }

bool land() {
  if (!timeKnown()) return false;
  logBoot();
  landing = time(nullptr);
  prefs.putLong64("landing", landing);
  odometer::takeInches();  // distance driven before landing does not count
  totals = {0, 0, 0, 0, 0};
  saveTotals();
  float v = battery::volts();
  if (battery::present() && v > 0) event("TOUCHDOWN. Battery %.2f V", v);
  else event("TOUCHDOWN.");
  return true;
}

bool relandAndClear() {
  if (!timeKnown()) return false;
  logBoot();
  LittleFS.remove(OLD_PATH);
  LittleFS.remove(LOG_PATH);
  return land();
}

void printStatus() {
  if (!landing) {
    netlog::out.printf("sol: not landed (send `mission land`), time %s\n", timeKnown() ? "synced" : "not synced yet");
    return;
  }
  if (!timeKnown()) {
    netlog::out.println("sol: unknown, waiting for network time");
    return;
  }
  updateTotals();
  char stamp[32], s[80];
  stampText(stamp, sizeof(stamp));
  summaryText(s, sizeof(s));
  netlog::out.printf("%s | today: %s\n", stamp, s);
}

void printLog(int sol, int maxLines) {
  if (!fsUp) {
    netlog::out.println("err: log storage unavailable");
    return;
  }
  int count = 0;
  eachLine(sol, [&](const char*) { count++; });
  if (!count) {
    netlog::out.println("log: no entries");
    return;
  }
  int skip = count > maxLines ? count - maxLines : 0;
  if (skip) netlog::out.printf("log: showing the last %d of %d entries\n", maxLines, count);
  int i = 0;
  eachLine(sol, [&](const char* line) {
    if (i++ >= skip) netlog::out.println(line);
  });
}

}  // namespace mission
