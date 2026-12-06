#include "commands.h"
#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include "config.h"
#include "distance.h"
#include "drivemode.h"
#include "headinghold.h"
#include "imu.h"
#include "light.h"
#include "mission.h"
#include "motors.h"
#include "mux.h"
#include "netlog.h"
#include "odometer.h"
#include "power.h"
#include "safety.h"

namespace commands {

namespace {

bool moving = false;
uint32_t moveStart = 0, moveMs = 0;
float curL = 0, curR = 0;
bool wasConnected = false;
Preferences prefs;
constexpr uint32_t IMU_LIVE_MS = 5000, IMU_LIVE_EVERY_MS = 200;
uint32_t imuLiveUntil = 0, imuLiveNext = 0;  // `imu live` streams until imuLiveUntil (0 = off)
// `turn` spins until the gyro has turned turnGoalDeg (signed, + = left); `spin` times a 1 s spin to report deg/s.
bool turning = false, spinning = false;
bool holding = false;  // a straight forward move is being heading-held
float turnGoalDeg = 0, turnStartYaw = 0;
uint32_t turnReportAt = 0;  // after the spin stops, wait for it to coast to rest before reporting

void startMove(uint32_t now, float l, float r, uint32_t ms) {
  motors::set(l, r);
  curL = l;
  curR = r;
  moveStart = now;
  moveMs = ms;
  moving = true;
  holding = l == r && l > 0 && headinghold::enabled();
  if (holding) {
    power::sensorsWake();
    headinghold::capture();
  }
  turning = spinning = false;  // a new move cancels any turn/spin; those set their flags after calling this
  turnReportAt = 0;
}

void stopMove() {
  holding = false;
  motors::stop();
  curL = curR = 0;
  moving = false;
}

void help() {
  netlog::out.println(
      "commands (speed 0-100 %, ms = duration in milliseconds, max " + String(MOVE_MAX_MS) + "):\n"
      "  f <speed> <ms>          both sides forward\n"
      "  b <speed> <ms>          both sides backward\n"
      "  l <speed> <ms>          left side only (negative = reverse), right stopped\n"
      "  r <speed> <ms>          right side only (negative = reverse), left stopped\n"
      "  m <left> <right> <ms>   both sides, signed -100..100\n"
      "  d <speed> <inches>      drive a distance (negative inches = backward), uses calibration\n"
      "  cal <speed> <ms> <in>   calibrate: you drove <speed>% for <ms> and it went <in> inches\n"
      "  odo [reset]             distance travelled estimate (mission feet: 1 real inch = 1 ft)\n"
      "  sol                     mission sol, sol clock and today's totals\n"
      "  log [n]                 last n mission log entries (default 20)\n"
      "  log sol <n>             mission log entries from sol n\n"
      "  note <text>             add your own mission log entry\n"
      "  mission land [confirm]  start the mission; confirm restarts it and clears the log\n"
      "  dist                    distance ahead and behind from the two VL53L0Xs\n"
      "  hold [on|off]           heading hold: trim the wheels from the gyro to drive straight (saved)\n"
      "  turn <deg> [speed]      turn by the gyro: positive = left, negative = right (speed 1-100, default 60)\n"
      "  spin <speed>            spin left for 1 s at that power and report the measured deg/s\n"
      "  imu [live|zero]         accel, gyro, heading, pitch, roll, vibration; live streams 5 s, zero resets heading\n"
      "  imucal                  hold the rover still: measure and save the gyro bias (1 s)\n"
      "  lux                     left/right light levels from the BH1750s\n"
      "  cfg [reset]             show all saved settings (cal, buf, arc); reset restores defaults\n"
      "  arc [0-2]               show/set how sharply seek steers toward light (saved)\n"
      "  i2c                     scan the I2C bus and each mux channel (0x70 = mux, 0x6A = IMU, 0x23 = BH1750, 0x29 = VL53L0X)\n"
      "  buf [inches]            show/set the clearance kept from obstacles (saved)\n"
      "  explore                 drive around, backing up and turning to avoid obstacles\n"
      "  seek                    find the brightest spot (to recharge), then stop\n"
      "  deepsleep <minutes>     deep sleep (max 60), then reboot; unreachable until it wakes\n"
      "  stop (or s)             stop motors, leave explore/sleep\n"
      "  sleep                   light sleep until stop/explore/a move command\n"
      "  ?                       this list and motor state");
}

bool parseFloat(const char* tok, float& v) {
  if (!tok) return false;
  char* end;
  v = strtof(tok, &end);
  return end != tok && *end == 0 && isfinite(v);
}

void printOdo() {
  float l = odometer::leftIn(), r = odometer::rightIn();
  netlog::out.printf("odo: net %.1f ft (L %.1f, R %.1f), total %.1f ft, cal %.2f in/s at 100%%\n",
                     (l + r) / 2, l, r, odometer::totalIn(), odometer::inchesPerSecFull());
}

bool parseInt(const char* tok, long& v) {
  if (!tok) return false;
  char* end;
  v = strtol(tok, &end, 10);
  return end != tok && *end == 0;
}

void handle(const char* line, uint32_t now) {
  char buf[96];
  strlcpy(buf, line, sizeof(buf));
  char* save;
  char* cmd = strtok_r(buf, " \t", &save);
  if (!cmd) return;
  char* args[3];
  int n = 0;
  while (n < 3 && (args[n] = strtok_r(nullptr, " \t", &save))) n++;
  if (strtok_r(nullptr, " \t", &save)) n = 99;  // too many arguments

  if (!strcmp(cmd, "?")) {
    help();
    netlog::out.printf("state: %s L=%.0f%% R=%.0f%%, mode %s\n", moving ? "moving" : "stopped",
                       curL * 100, curR * 100, drivemode::name());
    return;
  }
  if (!strcmp(cmd, "s") || !strcmp(cmd, "stop")) {
    if (n != 0) { netlog::out.println("err: usage: stop"); return; }
    stopMove();
    drivemode::set(drivemode::Mode::Stop, now);
    netlog::out.println("ok stop");
    return;
  }
  if (!strcmp(cmd, "explore")) {
    if (n != 0) { netlog::out.println("err: usage: explore"); return; }
    stopMove();
    if (drivemode::set(drivemode::Mode::Explore, now)) netlog::out.println("ok explore");
    else netlog::out.println("err: VL53L0X not found, will not drive blind");
    return;
  }
  if (!strcmp(cmd, "seek")) {
    if (n != 0) { netlog::out.println("err: usage: seek"); return; }
    stopMove();
    if (drivemode::set(drivemode::Mode::Seek, now)) netlog::out.println("ok seek");
    else netlog::out.println("err: need the VL53L0X and both BH1750 sensors (check wiring)");
    return;
  }
  if (!strcmp(cmd, "deepsleep")) {
    float min;
    if (n != 1 || !parseFloat(args[0], min) || min < 0.1f || min > 60) {
      netlog::out.println("err: usage: deepsleep <minutes 0.1-60>");
      return;
    }
    stopMove();
    drivemode::set(drivemode::Mode::Stop, now);
    mission::event("Entering deep sleep for %.1f min", min);
    netlog::out.printf("ok deepsleep %.1f min (offline until it reboots)\n", min);
    power::deepSleep((uint32_t)(min * 60000.0f));
  }
  if (!strcmp(cmd, "sleep")) {
    if (n != 0) { netlog::out.println("err: usage: sleep"); return; }
    stopMove();
    drivemode::set(drivemode::Mode::Sleep, now);
    netlog::out.println("ok sleep (send stop, explore or a move command to wake)");
    return;
  }
  // Mission commands never interrupt driving.
  if (!strcmp(cmd, "sol")) {
    if (n != 0) { netlog::out.println("err: usage: sol"); return; }
    mission::printStatus();
    return;
  }
  if (!strcmp(cmd, "log")) {
    long v = MISSION_LOG_DEFAULT_LINES;
    if (n == 2 && !strcmp(args[0], "sol") && parseInt(args[1], v) && v >= 0 && v <= 100000) {
      mission::printLog((int)v, MISSION_LOG_MAX_LINES);
    } else if (n == 0 || (n == 1 && parseInt(args[0], v) && v > 0)) {
      mission::printLog(-1, (int)min(v, (long)MISSION_LOG_MAX_LINES));
    } else {
      netlog::out.println("err: usage: log [n]  or  log sol <n>");
    }
    return;
  }
  if (!strcmp(cmd, "note")) {
    const char* text = line + (cmd - buf) + strlen("note");  // the untokenized rest of the line
    while (*text == ' ' || *text == '\t') text++;
    if (!*text) { netlog::out.println("err: usage: note <text>"); return; }
    mission::event("NOTE: %s", text);
    return;
  }
  if (!strcmp(cmd, "mission")) {
    bool confirm = n == 2 && !strcmp(args[1], "confirm");
    if ((n != 1 && !confirm) || strcmp(args[0], "land")) {
      netlog::out.println("err: usage: mission land [confirm]");
    } else if (mission::landed() && !confirm) {
      netlog::out.println("err: already landed. `mission land confirm` starts over and CLEARS the log");
    } else if (!(mission::landed() ? mission::relandAndClear() : mission::land())) {
      netlog::out.println("err: no network time yet, try again shortly");
    } else {
      netlog::out.println("ok mission landed");
    }
    return;
  }
  // Any other command (manual driving etc.) takes over from explore/sleep.
  if (drivemode::current() != drivemode::Mode::Stop && strcmp(cmd, "?") && strcmp(cmd, "dist") &&
      strcmp(cmd, "buf") && strcmp(cmd, "arc") && strcmp(cmd, "i2c") && strcmp(cmd, "odo") &&
      strcmp(cmd, "lux") && strcmp(cmd, "imu") && strcmp(cmd, "imucal") && strcmp(cmd, "turn") && strcmp(cmd, "spin") && strcmp(cmd, "hold") && strcmp(cmd, "cfg")) {
    drivemode::set(drivemode::Mode::Stop, now);
  }
  if (!strcmp(cmd, "i2c")) {
    power::sensorsWake();
    if (n != 0) { netlog::out.println("err: usage: i2c"); return; }
    // The main bus first with every mux channel closed, then each channel on its own. An open channel is
    // joined onto the main bus, so main-bus devices answer on every channel too: don't list those again.
    int total = 0;
    bool onMain[0x78] = {};
    for (int ch = -1; ch < 8; ch++) {
      if (ch < 0) mux::deselect();
      else if (!mux::select(ch)) { netlog::out.printf("i2c: channel %d: mux not answering\n", ch); continue; }
      char where[16];
      if (ch < 0) strcpy(where, "main bus");
      else snprintf(where, sizeof(where), "channel %d", ch);
      for (uint8_t a = 0x08; a < 0x78; a++) {
        if (ch >= 0 && onMain[a]) continue;
        Wire.beginTransmission(a);
        if (Wire.endTransmission() == 0) {
          netlog::out.printf("i2c: %s: found 0x%02X\n", where, a);
          if (ch < 0) onMain[a] = true;
          total++;
        }
      }
    }
    mux::deselect();
    netlog::out.printf("i2c: %d device(s)\n", total);
    return;
  }
  if (!strcmp(cmd, "lux")) {
    power::sensorsWake();
    if (n != 0) { netlog::out.println("err: usage: lux"); return; }
    float l, r;
    if (!light::read(l, r)) { netlog::out.println("err: BH1750 not ready or read failed (try i2c)"); return; }
    netlog::out.printf("lux: left %.0f, right %.0f, diff %+.0f (left - right), avg %.0f\n", l, r, l - r, (l + r) / 2);
    return;
  }
  if (!strcmp(cmd, "cfg")) {
    if (n == 1 && !strcmp(args[0], "reset")) {
      odometer::setInchesPerSecFull(INCHES_PER_SEC_FULL);
      distance::setBufferIn(DIST_BUFFER_IN);
      drivemode::setSeekArc(SEEK_ARC);
      prefs.remove("ips");
      prefs.remove("buf");
      prefs.remove("arc");
      netlog::out.println("ok cfg reset to config.h defaults");
    } else if (n != 0) {
      netlog::out.println("err: usage: cfg [reset]");
      return;
    }
    netlog::out.printf("cfg: cal %.2f in/s at 100%%, buf %.2f in, arc %.2f\n", odometer::inchesPerSecFull(), distance::bufferIn(),
                       drivemode::seekArc());
    return;
  }
  if (!strcmp(cmd, "arc")) {
    float a;
    if (n == 1 && parseFloat(args[0], a) && a >= 0 && a <= 2) {
      drivemode::setSeekArc(a);
      prefs.putFloat("arc", a);
      netlog::out.printf("ok arc: %.2f (saved)\n", a);
    } else if (n != 0) {
      netlog::out.println("err: usage: arc [0-2]  (0 = no steering, 1 = inner side stops, 2 = pivot)");
      return;
    } else {
      netlog::out.printf("arc: %.2f\n", drivemode::seekArc());
    }
    return;
  }
  if (!strcmp(cmd, "buf")) {
    float in;
    if (n == 1 && parseFloat(args[0], in) && in >= 0 && in <= 20) {
      distance::setBufferIn(in);
      prefs.putFloat("buf", in);
      netlog::out.printf("ok buf: %.2f in (saved)\n", in);
    } else if (n != 0) {
      netlog::out.println("err: usage: buf [inches 0-20]");
      return;
    } else {
      netlog::out.printf("buf: %.2f in\n", distance::bufferIn());
    }
    return;
  }

  if (!strcmp(cmd, "dist")) {
    power::sensorsWake();
    if (n != 0) { netlog::out.println("err: usage: dist"); return; }
    for (distance::Side side : {distance::Side::Front, distance::Side::Back}) {
      const char* name = side == distance::Side::Front ? "front" : "back";
      if (!distance::ready(side)) { netlog::out.printf("dist %s: VL53L0X not found (check wiring)\n", name); continue; }
      int mm = distance::readMm(side);
      if (mm < 0) netlog::out.printf("dist %s: no reading (timeout)\n", name);
      else if (mm == distance::OUT_OF_RANGE_MM) netlog::out.printf("dist %s: out of range\n", name);
      else netlog::out.printf("dist %s: %d mm (%.1f in), clearance %.1f in, buffer %.1f in\n", name, mm,
                              mm / 25.4f, distance::clearanceIn(mm, side), distance::bufferIn());
    }
    return;
  }
  if (!strcmp(cmd, "hold")) {
    if (n == 1 && (!strcmp(args[0], "on") || !strcmp(args[0], "off"))) {
      headinghold::setEnabled(!strcmp(args[0], "on"));
      prefs.putBool("hold", headinghold::enabled());
      netlog::out.printf("ok hold %s (saved)\n", args[0]);
    } else if (n != 0) {
      netlog::out.println("err: usage: hold [on|off]");
    } else {
      netlog::out.printf("hold: %s\n", headinghold::enabled() ? "on" : "off");
    }
    return;
  }
  if (!strcmp(cmd, "turn") || !strcmp(cmd, "spin")) {
    bool isTurn = !strcmp(cmd, "turn");
    float deg = 0, sp = isTurn ? EXPLORE_TURN_SPEED * 100 : 0;
    bool ok = isTurn ? (n >= 1 && n <= 2 && parseFloat(args[0], deg) && fabsf(deg) >= 1 && fabsf(deg) <= 720 &&
                        (n == 1 || parseFloat(args[1], sp)))
                     : (n == 1 && parseFloat(args[0], sp));
    if (!ok || sp < 1 || sp > 100) {
      netlog::out.println(isTurn ? "err: usage: turn <degrees 1-720, negative = right> [speed 1-100]"
                                 : "err: usage: spin <speed 1-100>");
      return;
    }
    power::sensorsWake();
    if (!imu::ready()) { netlog::out.println("err: LSM6DSOX not ready (try i2c)"); return; }
    if (safety::tipped()) { netlog::out.println("err: tipped over, not driving"); return; }
    float v = sp / 100.0f;
    turnStartYaw = imu::yawTotal();
    turnGoalDeg = deg;
    if (isTurn) {
      startMove(now, deg > 0 ? -v : v, deg > 0 ? v : -v, 10000);  // 10 s limit in case the gyro never sees the turn
      turning = true;
      netlog::out.printf("ok turning %+.0f deg at %.0f%%\n", deg, sp);
    } else {
      startMove(now, -v, v, 1000);
      spinning = true;
      netlog::out.printf("ok spinning left at %.0f%% for 1 s\n", sp);
    }
    return;
  }
  if (!strcmp(cmd, "imucal")) {
    power::sensorsWake();
    if (n != 0) { netlog::out.println("err: usage: imucal"); return; }
    if (!imu::ready()) { netlog::out.println("err: LSM6DSOX not ready (try i2c)"); return; }
    netlog::out.println("imucal: keep the rover still...");
    if (!imu::calibrate()) { netlog::out.println("err: imucal failed, the rover moved or the read failed; old bias kept"); return; }
    float bx, by, bz;
    imu::gyroBias(bx, by, bz);
    netlog::out.printf("ok imucal: gyro bias %+.3f %+.3f %+.3f deg/s (saved)\n", bx, by, bz);
    return;
  }
  if (!strcmp(cmd, "imu")) {
    power::sensorsWake();
    if (n > 1 || (n == 1 && strcmp(args[0], "live") && strcmp(args[0], "zero"))) {
      netlog::out.println("err: usage: imu [live|zero]");
      return;
    }
    if (n == 1 && !strcmp(args[0], "zero")) {
      imu::zeroHeading();
      netlog::out.println("ok heading zeroed");
      return;
    }
    if (n == 1) {
      if (!imu::ready()) { netlog::out.println("err: LSM6DSOX not ready (try i2c)"); return; }
      imuLiveUntil = now + IMU_LIVE_MS;
      imuLiveNext = now;
      return;
    }
    imu::Sample s;
    if (!imu::read(s)) { netlog::out.println("err: LSM6DSOX not ready or read failed (try i2c)"); return; }
    float bx, by, bz;
    imu::gyroBias(bx, by, bz);
    netlog::out.printf("imu: accel %+.2f %+.2f %+.2f g, gyro %+.1f %+.1f %+.1f deg/s\n", s.ax, s.ay, s.az, s.gx, s.gy, s.gz);
    netlog::out.printf("     heading %+.1f, pitch %+.1f, roll %+.1f deg, vibration %.3f g, |a| %.2f g\n", imu::heading(), imu::pitch(),
                       imu::roll(), imu::vibration(), imu::accelMagnitude());
    netlog::out.printf("     gyro bias %+.3f %+.3f %+.3f deg/s (%s)\n", bx, by, bz, imu::calibrated() ? "calibrated" : "not calibrated, run imucal");
    return;
  }
  if (!strcmp(cmd, "odo")) {
    if (n == 1 && !strcmp(args[0], "reset")) {
      odometer::reset();
      netlog::out.println("ok odo reset");
    } else if (n != 0) {
      netlog::out.println("err: usage: odo [reset]");
      return;
    }
    printOdo();
    return;
  }
  if (!strcmp(cmd, "cal")) {
    long sp, ms;
    float in;
    if (n != 3 || !parseInt(args[0], sp) || !parseInt(args[1], ms) || !parseFloat(args[2], in) ||
        sp < 1 || sp > 100 || ms <= 0 || in <= 0) {
      netlog::out.println("err: usage: cal <speed 1-100> <ms> <inches>  (all > 0)");
      return;
    }
    float cal = in / (ms / 1000.0f) / (sp / 100.0f);
    odometer::setInchesPerSecFull(cal);
    prefs.putFloat("ips", cal);
    netlog::out.printf("ok cal: %.2f in/s at 100%% (saved)\n", cal);
    return;
  }
  if (!strcmp(cmd, "d")) {
    long sp;
    float in;
    if (n != 2 || !parseInt(args[0], sp) || !parseFloat(args[1], in) || sp < 1 || sp > 100 || in == 0) {
      netlog::out.println("err: usage: d <speed 1-100> <inches>  (negative inches = backward)");
      return;
    }
    float ips = odometer::inchesPerSecFull() * sp / 100.0f;
    float ms = fabsf(in) / ips * 1000.0f;
    bool clamped = ms > MOVE_MAX_MS;
    if (clamped) ms = MOVE_MAX_MS;
    float v = (in > 0 ? sp : -sp) / 100.0f;
    startMove(now, v, v, (uint32_t)(ms + 0.5f));
    netlog::out.printf("ok L=%.0f%% R=%.0f%% for %.0f ms (~%.1f in%s)\n", v * 100, v * 100, ms,
                       (in > 0 ? 1 : -1) * ms / 1000.0f * ips, clamped ? ", clamped to max time" : "");
    return;
  }

  char c = cmd[0];
  bool known = cmd[1] == 0 && strchr("fblrm", c);
  if (!known) { netlog::out.printf("err: unknown command '%s' (? for help)\n", cmd); return; }

  int need = (c == 'm') ? 3 : 2;
  long a = 0, b = 0, ms = 0;
  bool ok = n == need && parseInt(args[0], a) && (c != 'm' || parseInt(args[1], b)) &&
            parseInt(args[need - 1], ms);
  if (!ok) {
    netlog::out.println(c == 'm' ? "err: usage: m <left> <right> <ms>" : "err: usage: <f|b|l|r> <speed> <ms>");
    return;
  }
  if (ms <= 0) { netlog::out.println("err: ms must be > 0"); return; }
  if (ms > (long)MOVE_MAX_MS) ms = MOVE_MAX_MS;

  if ((c == 'f' || c == 'b') && a < 0) {
    netlog::out.println("err: speed must be 0-100 for f/b (use m or l/r for signed)");
    return;
  }
  a = constrain(a, -100L, 100L);
  b = constrain(b, -100L, 100L);

  float l = 0, r = 0;
  switch (c) {
    case 'f': l = r = a / 100.0f; break;
    case 'b': l = r = -a / 100.0f; break;
    case 'l': l = a / 100.0f; break;
    case 'r': r = a / 100.0f; break;
    case 'm': l = a / 100.0f; r = b / 100.0f; break;
  }
  startMove(now, l, r, (uint32_t)ms);
  netlog::out.printf("ok L=%.0f%% R=%.0f%% for %ld ms\n", l * 100, r * 100, ms);
}

}  // namespace

bool isMoving() { return moving; }

void begin() {
  prefs.begin("rover", false);
  odometer::setInchesPerSecFull(prefs.getFloat("ips", INCHES_PER_SEC_FULL));
  distance::setBufferIn(prefs.getFloat("buf", DIST_BUFFER_IN));
  drivemode::setSeekArc(prefs.getFloat("arc", SEEK_ARC));
  headinghold::begin(prefs.getBool("hold", true));
  netlog::out.printf("[commands] buffer %.2f in\n", distance::bufferIn());
  netlog::out.printf("[commands] calibration %.2f in/s at 100%%\n", odometer::inchesPerSecFull());
}

void loop(uint32_t now) {
  bool connected = netlog::clientConnected();
  if (wasConnected && !connected && moving) {
    stopMove();
    netlog::out.println("[commands] client disconnected, motors stopped");
  }
  wasConnected = connected;

  if (holding && moving) headinghold::apply(curL, curR);
  if (turning && moving && fabsf(imu::yawTotal() - turnStartYaw) >= fabsf(turnGoalDeg)) {
    stopMove();
    turnReportAt = now + 400;
  }
  if (turning && turnReportAt && now >= turnReportAt) {
    netlog::out.printf("done: turned %+.1f deg (asked %+.0f)\n", imu::yawTotal() - turnStartYaw, turnGoalDeg);
    turning = false;
    turnReportAt = 0;
  }
  if (moving && now - moveStart >= moveMs) {
    stopMove();
    if (spinning) {
      turnReportAt = now + 400;  // reuse the coast-to-rest wait
    } else {
      netlog::out.println(turning ? "timed out: the gyro did not see the full turn" : "done");
      turning = false;
    }
  }
  if (spinning && turnReportAt && now >= turnReportAt) {
    float d = imu::yawTotal() - turnStartYaw;
    netlog::out.printf("done: spun %+.0f deg in 1 s (about %.0f deg/s; includes spin-up, coast not counted)\n", d, fabsf(d));
    spinning = false;
    turnReportAt = 0;
  }

  if (imuLiveUntil) {
    if ((int32_t)(now - imuLiveUntil) >= 0) {
      imuLiveUntil = 0;
      netlog::out.println("imu live: done");
    } else if ((int32_t)(now - imuLiveNext) >= 0) {
      imuLiveNext = now + IMU_LIVE_EVERY_MS;
      netlog::out.printf("imu: head %+7.1f pitch %+6.1f roll %+6.1f yaw %+6.1f deg/s vib %.3f g peak %.2f g (bump at %.2f) |a| %.2f g trim %+.2f\n", imu::heading(),
                         imu::pitch(), imu::roll(), imu::yawRate(), imu::vibration(), imu::joltDisplay(), BUMP_G,
                         imu::accelMagnitude(), headinghold::trim());
    }
  }

  char line[96];
  while (netlog::readLine(line, sizeof(line))) handle(line, now);
}

}  // namespace commands
