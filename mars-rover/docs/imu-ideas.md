# IMU ideas (LSM6DSOX)

The LSM6DSOX is wired and `imu.cpp` returns calibrated-scale accel (g) and gyro (deg/s) at 104 Hz, but nothing in the firmware uses it except the `imu` command. This file lists what it could improve, ordered by payoff for effort.

## What the sensor gives us (and doesn't)

- **Gyro Z** integrates to heading change. It drifts (typically a few deg/min) and there is no magnetometer, so heading is only good over seconds to a minute or two, which is plenty for turns.
- **Accel** gives gravity direction, so **pitch and roll are absolute and drift-free** (when not accelerating hard). Yaw is not observable from it.
- **Accel magnitude and vibration** show whether the chassis is actually moving, shaking, or bumped.
- The chip has built-in features we can use without polling: a **pedometer-style step counter** (not useful), **tilt, wake-up, free-fall, 6D orientation, tap** detection and a **motion-based interrupt**. INT1/INT2 are not wired; STEMMA QT does not expose them. They could go to the spare D1 if wanted.
- Limitations: motor vibration and PWM noise will be on the accel; needs a startup bias calibration; mounting orientation must be set in config.

## Foundation (done)

1. **Calibrate and orient.** *(done: `imucal` saves the bias, `IMU_ORIENT` in `config.h`.)* Average ~1 s at rest on boot (or via an `imucal` command) to get gyro bias. Save to flash like `cal`/`buf`. Add an axis-mapping constant in `config.h` so "forward", "left" and "up" are right for how the board is mounted.
2. **Make `imu::` a real module.** *(done: `imu::loop`, plus `jolt()` for bumps.)* Add `imu::loop(now)` that reads at ~50 Hz while awake and keeps:
   - `heading()` (integrated gyro Z, wraps, zeroable),
   - `pitch()` / `roll()` (complementary filter: gyro short-term, accel long-term),
   - `yawRate()`, `accelMagnitude()`, `vibration()` (rolling RMS of accel minus gravity).
   Only integrate while `power::sensorsWake()` has run; light sleep stops it, which is fine because the rover isn't turning then.
3. **Show it.** *(done: `imu`, `imu live`, `imu zero`.)* Extend the `imu` command to print heading/pitch/roll and bias, and add `imu live` that streams for a few seconds.

## Improving what exists

### Exact turns and scan (replaces timed spins) *(done; needs on-rover tuning, see below)*
Today `Look`, `Turn`, `Scan` and `Align` in `drivemode.cpp` are all timed (`EXPLORE_LOOK_MS`, `SEEK_SCAN_MS`, ...). Battery voltage, floor friction and carpet change how far a given time turns the rover.
- Turn until the gyro says N degrees (with a timeout as a fallback), so a 90 degree turn is 90 degrees at any battery level.
- Seek **Scan**: spin exactly 360 degrees, record lux against heading, **Align** by turning to the heading of the max. No more `SEEK_SCAN_MS` guess, and no scanning past the peak or stopping short. This also fixes the "calibrate the scan time" item in `ideas.md`.
- **Look**: sweep +/- N degrees and record clearance per heading, then turn to the best heading rather than the best time slice.
- A `turn <deg>` command and a `spin` calibration that prints deg/s at 100% power.

### Real stuck detection
Stuck currently means "forward distance didn't change for `STUCK_MS`", which fails facing open space (out of range) and takes seconds.
- Wheels commanded but **vibration is low and gyro/accel show no motion** means wheels spinning on the spot, or high-centered.
- Wheels commanded but **yaw rate is not what the steering predicts** means one side is jammed or the rover is wedged.
- Detect in well under a second instead of `STUCK_MS`. Keep the distance check as the second opinion.

### Better climb and tilt handling
Climb detection is a heuristic on the front distance jump (`CLIMB_JUMP_MM`).
- Use **pitch** directly: pitch above N degrees while driving forward means climbing a wall or ramp, so back off. The distance heuristic stays as fallback.
- The distance sensor looks at the ceiling when nose-up; with pitch known, **ignore or correct distance reads while pitched**, which removes false obstacles and false clears.
- **Rollover / high-tilt safety** *(done, `safety.cpp`)*: roll or pitch beyond about 45 degrees for more than a moment stops the motors, logs `FAULT: tipped over` to the mission log, and refuses to drive until upright again. A flipped rover spinning its wheels wastes battery.
- **Slope awareness for Seek:** panel output depends on tilt toward the light; log pitch/roll with the lux readings.

### Straight driving *(heading hold done; KP/KD need tuning on the rover)*
Both sides are open-loop so the rover drifts.
- **Heading hold:** while driving forward, trim the left/right power from the heading error (a small P controller). Straight lines become straight, odometer drift shrinks, and the rear/front distance readings stay along the same path.
- Same controller can drive **arcs of known angle** for seek steering instead of just scaling wheel power.

### Better odometer
Distance is `power x ips x time` and counts wheel spin when stuck.
- **Gate on motion:** only accumulate when the IMU says the chassis is really moving (vibration above threshold, or not stuck). Stops the "stuck rover logs 40 ft" problem noted in `mission.md`.
- Combine heading with distance for **dead-reckoned position (x, y)** over a run. Accept the drift, but it enables the ideas below.
- Fix arcs: use the gyro yaw rate and the forward speed to compute the actual path instead of assuming both wheels' average.

## New features

### Mission log events
Write to `mission::event(...)` so the sol log tells a story:
- *(done)* `Bumped (0.8 g)` when a sudden accel spike appears while driving, which also catches obstacles the front sensor missed (thin legs, side clips, glass).
- `Picked up` / `Put down` when accel magnitude leaves ~1 g for a while and tilt changes; `Free fall` for drops.
- *(done)* `Tipped over` (logged as `FAULT: tipped over`) / `Righted` with duration.
- Per-sol totals: max tilt, biggest bump, time stationary vs driving, distance estimate vs IMU-gated distance.

### Bump handling (physical backup for the optical sensors) *(done for the forward Forward phase; threshold `BUMP_G` still needs tuning)*
A collision spike on the accel while moving forward means: stop, back up, and treat it as an obstacle in `noteObstacle()`. Covers thin obstacles and ledges the VL53L0X cone misses, which is the "single forward sensor" risk listed in `ideas.md`.

### Cliff / drop awareness
Rover drops off a ledge: free-fall (accel magnitude near 0) then impact. Log it as an event and stop. A forward-looking distance sensor can't see ledges at all, so this is a cheap net.

### Wake on motion / tap
- Use the chip's wake-up detection (needs the INT pin on D1) so a light sleeping rover wakes if it is picked up or kicked, and log it. Without INT, poll accel once per Wi-Fi wake window.
- Tap on the chassis as a physical command: double tap to start `explore`, triple to `stop` (needs INT too, or polling at 104 Hz while idle awake).

### Level / mount check
A `level` command that prints pitch and roll and says "level to 0.5 deg". Useful when mounting the panel and sensors, and for putting the rover on a known surface before a calibration run.

### Panel aiming for seek
With heading and tilt known, seek can log the **compass-free sun direction relative to the starting heading** and, after parking, hold the heading rather than drifting. A later re-seek (idle timer) can start by turning back to the logged best heading, saving a full scan.

### Home and return (needs heading + gated odometer)
Dead-reckon from the start/best-light spot with the IMU heading and gated distance, and `home` turns toward the origin and drives back. Heading drift (~1 deg/min after bias calibration, worse before) caps it at short trips, but it fits the "home and return" item in `ideas.md`.

### Telemetry
- Add pitch, roll, heading, vibration to the web status page idea and the battery log line (one column, rare).
- A `imu log` mode that dumps a CSV over `nc` during a drive for tuning, plus a small script to plot it. Vibration spectrum on the rover itself isn't needed; RMS is enough.
- Log the **battery sag versus motor vibration**: with the gyro showing motion and the voltage dropping, we get a load-vs-voltage curve for the low-battery cutoff in `ideas.md`.

## Suggested order

1. ~~Foundation: bias calibration, axis mapping, `imu::loop`, heading/pitch/roll in the `imu` command.~~ Done.
2. ~~Tip-over safety and bump detection (small, protective, shows up in the log).~~ Done.
3. ~~Gyro-based turns in `Turn` / `Look`, then exact 360 degree scan in Seek.~~ Done, untuned.
4. ~~Heading-hold straight driving.~~ Done, untuned.
5. IMU-gated odometer and stuck detection, then retire the timed constants.
6. Wake on motion/tap, dead reckoning and home, which need INT wired or more experiments.

## Things to check first on the bench

- Axis directions: tilt each way and confirm signs from `imu`; set the mapping constants.
- Noise: look at accel and gyro with the motors running at 100% and with them off. If vibration drowns the signal, set the chip's low-pass filter (CTRL8_XL) or a softer mount.
- Gyro bias at 104 Hz at rest, and how it changes with temperature once the rover has run for a while.
- Whether `LSM6DSOX` clock 104 Hz is fast enough for bump detection (a hit lasts a few ms); raising to 208/416 Hz for the drive modes only is an option, at the cost of current in `docs/power.md`.
- Power: the IMU draws well under 1 mA with both sensors on; check against the sleep budget in `power.md` if `imu::loop` ever runs during light sleep (it shouldn't).
