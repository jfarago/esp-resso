#include "safety.h"
#include <Arduino.h>
#include <math.h>
#include "config.h"
#include "drivemode.h"
#include "imu.h"
#include "mission.h"
#include "motors.h"
#include "netlog.h"

namespace safety {

namespace {

bool isTipped = false;
bool tiltEdge = false;  // tilt currently on the "other" side of the threshold, timing it
uint32_t tiltSince = 0, tippedAt = 0;
uint32_t bumpAt = 0, lastBumpEvent = 0;
bool bumpPending = false;
bool climbEdge = false;
uint32_t climbSince = 0;

}  // namespace

bool tipped() { return isTipped; }

bool takeBump() {
  bool b = bumpPending && millis() - bumpAt <= BUMP_REACT_MS;
  bumpPending = false;
  return b;
}

void loop(uint32_t now) {
  if (!imu::ready()) return;
  float jolt = imu::jolt();  // always consume, so a stale peak never shows up later

  float tilt = fmaxf(fabsf(imu::pitch()), fabsf(imu::roll()));
  if (!isTipped) {
    if (tilt <= TIP_DEG) {
      tiltEdge = false;
    } else if (!tiltEdge) {
      tiltEdge = true;
      tiltSince = now;
    } else if (now - tiltSince >= TIP_MS) {
      isTipped = true;
      tiltEdge = false;
      tippedAt = now;
      motors::stop();
      drivemode::set(drivemode::Mode::Stop, now);
      netlog::out.printf("[safety] tipped over (pitch %+.0f, roll %+.0f), motors stopped\n", imu::pitch(), imu::roll());
      mission::event("FAULT: tipped over (pitch %+.0f, roll %+.0f deg)", imu::pitch(), imu::roll());
    }
  } else {
    if (tilt >= RIGHT_DEG) {
      tiltEdge = false;
    } else if (!tiltEdge) {
      tiltEdge = true;
      tiltSince = now;
    } else if (now - tiltSince >= RIGHT_MS) {
      isTipped = false;
      tiltEdge = false;
      netlog::out.println("[safety] upright again, driving allowed");
      mission::event("Righted after %.0f s", (now - tippedAt) / 1000.0f);
    }
    return;
  }

  // Nose climbing: a wheel caught an edge and the front is rising. Back off gently before it tips over.
  float l, r;
  motors::commanded(l, r);
  bool forward = l + r > 0.2f;
  if (forward && imu::pitch() > CLIMB_DEG) {
    if (!climbEdge) {
      climbEdge = true;
      climbSince = now;
    } else if (now - climbSince >= CLIMB_MS) {
      climbEdge = false;
      if (drivemode::climbBackoff(now)) {
        netlog::out.printf("[safety] nose climbing (pitch %+.0f), backing off slowly\n", imu::pitch());
        mission::event("Climbing (pitch %+.0f deg), backing off", imu::pitch());
        return;
      }
    }
  } else {
    climbEdge = false;
  }

  // A collision while driving forward. Only counts once the motors have been steady for a moment.
  if (forward && now - motors::changedAt() > BUMP_SETTLE_MS && jolt >= BUMP_G) {
    bumpAt = now;
    bumpPending = true;
    if (!lastBumpEvent || now - lastBumpEvent >= BUMP_EVENT_GAP_MS) {
      lastBumpEvent = now;
      netlog::out.printf("[safety] bump %.2f g\n", jolt);
      mission::event("Bumped (%.1f g)", jolt);
    }
  }
}

}  // namespace safety
