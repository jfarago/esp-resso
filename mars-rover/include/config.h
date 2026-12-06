#pragma once
#include <stddef.h>
#include <stdint.h>

// Pins (XIAO ESP32-C6)
constexpr int PIN_VBAT = 6;  // battery divider midpoint, GPIO6 (MTCK pad on the back), ADC1_CH6

// Sensors are powered from the PCA9548 mux board (fed from 3V3) and stay on. In light and deep sleep the
// firmware puts them in their own low-power modes instead (see power.cpp).
constexpr uint32_t LIGHT_FIRST_READ_MS = 180;  // BH1750 high-resolution measurement, worst case

// I2C bus (default Wire pins on the XIAO C6): the PCA9548 mux and the LSM6DSOX IMU sit on it directly, the
// light and distance sensors are behind the mux, one per channel.
constexpr int PIN_I2C_SDA = 22;  // D4
constexpr int PIN_I2C_SCL = 23;  // D5
constexpr uint32_t I2C_HZ = 400000;

// Adafruit PCA9548 8-channel I2C mux. RST is active low with a pull-up on the board; the firmware pulses it
// to recover a hung bus. Harmless if left unwired.
constexpr uint8_t MUX_ADDR = 0x70;  // A0-A2 jumpers open
constexpr int PIN_MUX_RESET = 2;    // D2
constexpr uint8_t MUX_CH_LIGHT_LEFT = 0;
constexpr uint8_t MUX_CH_LIGHT_RIGHT = 1;
constexpr uint8_t MUX_CH_DIST_FRONT = 2;
constexpr uint8_t MUX_CH_DIST_BACK = 3;
// Channels 4-7 are free for more sensors.

constexpr uint16_t DIST_TIMEOUT_MS = 500;  // VL53L0X read timeout

// Distance sensor placement: the VL53L0X reading when the rover's end is touching a wall (measured).
// Clearance = reading - offset. The buffer is how much clearance to keep from obstacles; this is only
// the default, change it at runtime with the `buf` command (saved to flash).
constexpr int DIST_SENSOR_OFFSET_MM = 58;       // front sensor
constexpr int DIST_BACK_SENSOR_OFFSET_MM = 58;  // rear sensor. TODO: measure with the rear touching a wall (`dist`)
constexpr float DIST_BUFFER_IN = 5.0f; // originally 1.0f, increased for more clearance

// BH1750 light sensors, one per mux channel, so both use the default address (ADDR open/GND).
constexpr uint8_t LIGHT_ADDR = 0x23;

// LSM6DSOX 6-axis IMU on the main bus (not behind the mux). 0x6A default, 0x6B with the SDO/ADDR pad bridged.
constexpr uint8_t IMU_ADDR = 0x6A;
// Mounting: each row says which sensor axis (columns X, Y, Z) is the rover's forward, left and up direction.
// Entries are 0, +1 or -1 and the matrix must be a proper rotation (determinant +1). Identity means the chip's
// X points forward, Y left and Z up. Check with `imu` while tilting the rover and edit to match.
constexpr int8_t IMU_ORIENT[3][3] = {
    {1, 0, 0},  // forward
    {0, 1, 0},  // left
    {0, 0, 1},  // up
};

// Tip-over safety (safety.cpp). Pitch or roll beyond TIP_DEG for TIP_MS stops the motors and blocks driving
// until both are back inside RIGHT_DEG for RIGHT_MS.
constexpr float TIP_DEG = 45.0f;
constexpr uint32_t TIP_MS = 500;
constexpr float RIGHT_DEG = 30.0f;
constexpr uint32_t RIGHT_MS = 1000;

// Climb recovery: driving forward with the nose pitched up past CLIMB_DEG for CLIMB_MS means a wheel caught an edge
// and the rover is starting to climb. Well before TIP_DEG it backs up slowly (CLIMB_BACKUP_SPEED) until the pitch has
// been under CLIMB_CLEAR_DEG for CLIMB_CLEAR_MS, or CLIMB_BACKUP_MAX_MS passes, then carries on as after any obstacle.
constexpr float CLIMB_DEG = 25.0f;
constexpr uint32_t CLIMB_MS = 100;
constexpr float CLIMB_CLEAR_DEG = 10.0f;
constexpr uint32_t CLIMB_CLEAR_MS = 300;
constexpr float CLIMB_BACKUP_SPEED = 0.30f;
constexpr uint32_t CLIMB_BACKUP_MAX_MS = 3000;

// Heading hold (headinghold.cpp): while driving forward the wheel power is trimmed from the gyro heading error.
// trim = HOLD_KP x error (deg) - HOLD_KD x yaw rate (deg/s), limited to HOLD_MAX; it slows the wheel on the side
// to turn toward. Raise KP if it still drifts, lower it if it weaves; KD damps the weaving.
constexpr float HOLD_KP = 0.02f;
constexpr float HOLD_KD = 0.002f;
constexpr float HOLD_MAX = 0.5f;
constexpr uint32_t HOLD_EVERY_MS = 20;

// Bump detection: while driving forward, an accel spike of BUMP_G (away from its slow average) is a collision.
// Ignored for BUMP_SETTLE_MS after the motors change, since starting and stopping jerk the chassis. Tuned from `imu live` peaks:
// free driving peaks at 0.04 to 0.15 g, a wall hit gave 0.71 g. Raise it if normal driving logs false bumps.
constexpr float BUMP_G = 0.4f;
constexpr uint32_t BUMP_SETTLE_MS = 300;
constexpr uint32_t BUMP_EVENT_GAP_MS = 3000;  // at most one mission log entry per this long
constexpr uint32_t BUMP_REACT_MS = 500;       // drive modes only act on a bump this recent

// Seek mode (find the brightest spot to recharge, see drivemode.cpp). Spins to scan, aligns on the
// brightest direction, then drives toward the brighter side, stopping once brightness stops improving.
constexpr float SEEK_SPEED = 0.45f;             // forward power
constexpr float SEEK_ARC = 0.7f;                // default steering strength, set at runtime with `arc`: the inner side runs at (1 - arc) x speed (1 = stopped, 2 = full reverse pivot)
constexpr uint32_t SEEK_SCAN_MS = 4000;         // timed scan/align, used only when the IMU is missing
constexpr float SEEK_SCAN_DEG = 360.0f;         // with the IMU: spin exactly this far, noting lux against heading
constexpr uint32_t SEEK_SCAN_TIMEOUT_MS = 12000;  // give up on the scan angle after this long (wheels slipping?)
constexpr float SEEK_ALIGN_TOL_DEG = 6.0f;      // stop turning back to the brightest heading within this
constexpr float SEEK_ALIGN_FRAC = 0.9f;         // after the scan, keep spinning until lux >= this x scan best
constexpr float SEEK_BAND_FRAC = 0.08f;         // left/right difference ignored below this fraction of average lux
constexpr float SEEK_BAND_MIN_LUX = 20.0f;      // ...and never below this
constexpr float SEEK_SMOOTH_ALPHA = 0.3f;       // lux smoothing (1 = none)
constexpr float SEEK_IMPROVE = 1.03f;           // a new best must beat the old by this factor
constexpr uint32_t SEEK_PLATEAU_MS = 10000;     // no new best for this long = arrived, stop
constexpr float SEEK_STEER_RANGE_FRAC = 0.25f;  // steering ramps from 0 to full `arc` as the left/right gap grows from the band to this fraction of average lux beyond it
constexpr uint32_t SEEK_LOG_MS = 2000;          // seek status line interval while driving

// Explore mode (see drivemode.cpp)
constexpr float EXPLORE_SPEED = 0.50f;          // forward/backward power, fraction of full duty
constexpr float EXPLORE_TURN_SPEED = 0.60f;     // spin-in-place power
constexpr uint32_t EXPLORE_READ_MS = 60;        // distance read interval (each read blocks ~30 ms)
constexpr uint32_t EXPLORE_BACKUP_MS = 600;     // reverse after hitting the buffer, before turning
constexpr uint32_t EXPLORE_TURN_MIN_MS = 300;   // always turn at least this long
constexpr uint32_t EXPLORE_TURN_MAX_MS = 5000;  // give up (stop) if still blocked after this long turning
constexpr float EXPLORE_CLEAR_MARGIN_IN = 18.0f; // turn until clearance exceeds buffer + this
// After backing up it looks around before turning: spins right for LOOK_MS, then left for 2 x LOOK_MS,
// and turns toward the side with more clearance (alternating from last time if within LOOK_TIE_IN).
constexpr uint32_t EXPLORE_LOOK_MS = 350;       // timed look, used only when the IMU is missing
constexpr float EXPLORE_LOOK_DEG = 30.0f;       // with the IMU: sweep this far right, then this far left of the start
constexpr float EXPLORE_TURN_MIN_DEG = 20.0f;   // never turn less than this after a look when the target is behind us
constexpr float EXPLORE_ESCAPE_TURN_DEG = 150.0f;  // extra turn when bouncing between obstacles (replaces the long time)
constexpr float EXPLORE_TURN_TOL_DEG = 5.0f;    // a turn counts as reached within this of the target heading
constexpr float EXPLORE_LOOK_TIE_IN = 2.0f;
// Boxed in: a turn that finds no way out within TURN_MAX_MS backs up and tries again (looking around
// afresh, with a lower bar for "clear") up to BOXED_RETRIES times before giving up and stopping.
// Driving forward for BOXED_RESET_MS afterward clears the count.
constexpr uint8_t EXPLORE_BOXED_RETRIES = 4;
constexpr uint32_t EXPLORE_BOXED_RESET_MS = 3000;
// Oscillation guard: QUICK_HITS obstacles each within QUICK_HIT_MS of the last triggers one turn of at
// least ESCAPE_TURN_MS, so it breaks out of bouncing between two obstacles.
constexpr uint32_t EXPLORE_QUICK_HIT_MS = 6000;
constexpr uint8_t EXPLORE_QUICK_HITS = 3;
constexpr uint32_t EXPLORE_ESCAPE_TURN_MS = 1500;

// Stuck detection (see drivemode.cpp): driving forward with the distance reading changing by less than
// STUCK_MIN_MM for STUCK_MS means the wheels are spinning without moving. Backs up and turns.
constexpr uint32_t STUCK_MS = 1000;
constexpr int STUCK_MIN_MM = 12;  // well above sensor noise; normal driving covers several inches in STUCK_MS

// Climb detection: while driving forward, a reading that jumps up by CLIMB_JUMP_MM from one below
// CLIMB_NEAR_MM means the rover has driven up a wall and the sensor is looking at the ceiling.
constexpr int CLIMB_NEAR_MM = 400;
constexpr int CLIMB_JUMP_MM = 300;

// Motor driver (TB6612FNG), see docs/hardware.md. Left = A channel, right = B channel.
constexpr int PIN_MOT_AIN1 = 16;  // D6
constexpr int PIN_MOT_AIN2 = 17;  // D7
constexpr int PIN_MOT_PWMA = 19;  // D8
constexpr int PIN_MOT_BIN1 = 20;  // D9
constexpr int PIN_MOT_BIN2 = 18;  // D10
constexpr int PIN_MOT_PWMB = 21;  // D3
constexpr int PIN_MOT_STBY = 0;   // D0, 100k pull-down to GND
constexpr uint32_t MOTOR_PWM_HZ = 20000;
// Left motors are mounted mirrored, so they must spin the opposite way for the rover to go forward.
constexpr bool MOTOR_LEFT_INVERT = true;
constexpr bool MOTOR_RIGHT_INVERT = false;

// Boot motor self-test: spin both sides forward after setup.
constexpr float MOTOR_TEST_POWER = 0.50f;  // fraction of full duty
constexpr uint32_t MOTOR_TEST_MS = 250;

// Remote drive commands over the log connection (see commands.cpp)
constexpr uint32_t MOVE_MAX_MS = 10000;  // longest single move; longer requests are clamped
// Open-loop distance estimate: ground speed at 100% power, assumed linear in power.
// Default from a measured run: 50% for 7400 ms = 20 in. Override at runtime with the `cal` command (saved to flash).
constexpr float INCHES_PER_SEC_FULL = 20.0f / 7.4f / 0.5f;

constexpr uint32_t ODO_SAVE_MS = 60000;  // save the odometer this often during a long drive

// Sols and the mission log (see mission.cpp). To test sol summaries, temporarily shorten SOL_SECONDS.
constexpr uint32_t SOL_SECONDS = 88775;             // one Mars sol: 24 h 39 m 35 s
#define NTP_SERVER_1 "pool.ntp.org"
#define NTP_SERVER_2 "time.nist.gov"
constexpr uint32_t MISSION_BOOT_WAIT_MS = 20000;    // longest the boot entry waits for network time
constexpr uint32_t MISSION_TICK_MS = 1000;
constexpr uint32_t MISSION_SAVE_MS = 300000;        // save changed sol totals this often
constexpr size_t MISSION_LOG_FILE_BYTES = 65536;    // two files are kept, the older one is dropped
constexpr int MISSION_LOG_DEFAULT_LINES = 20;
constexpr int MISSION_LOG_MAX_LINES = 100;

// Battery: BAT+ -> 220k -> PIN_VBAT -> 220k -> GND (ratio 2). A 100 nF cap from PIN_VBAT to GND
// steadies the ADC reading. Same wiring as ro-system-monitor; see ../lib/battery.
constexpr float VBAT_DIVIDER = 2.0f;
constexpr float VBAT_CAL = 1.0088f;         // tuned on this board: 4.062 V on a multimeter
constexpr int VBAT_SAMPLES = 64;
constexpr uint32_t VBAT_SAMPLE_MS = 1000;
constexpr float VBAT_SMOOTH_ALPHA = 0.2f;
constexpr uint32_t VBAT_LOG_MS = 900000;
constexpr float VBAT_PRESENT_MIN_V = 2.0f;

// Power modes (see docs/project-overview.md section 6). Hysteresis: Drive <-> Sun-seek uses 3.5/3.6 V.
constexpr float MODE_DRIVE_MIN_V = 3.6f;       // Sun-seek -> Drive at or above this
constexpr float MODE_SEEK_BELOW_V = 3.5f;      // Drive -> Sun-seek below this
constexpr float MODE_SLEEP_BELOW_V = 3.3f;     // any mode -> Deep-sleep charge below this (protects the cell)
constexpr float MODE_SLEEP_EXIT_V = 3.4f;      // Deep-sleep -> Sun-seek at or above this
constexpr uint32_t LOWBATT_SLEEP_MS = 3600000;  // deep-sleep charge: sleep 1 hour, wake, re-check the battery

// Wi-Fi / OTA (credentials and OTA password live in secrets.h)
#define MDNS_HOSTNAME "mars-rover"
constexpr uint32_t WIFI_RETRY_MIN_MS = 10000;  // reconnect backoff 10 s, 20 s, 40 s, capped at 60 s
constexpr uint32_t WIFI_RETRY_MAX_MS = 60000;

// Wi-Fi log mirror: `nc mars-rover.local 23`
constexpr uint16_t LOG_TCP_PORT = 23;
constexpr size_t LOG_BACKLOG_BYTES = 32768;  // history replayed to a new client

// Light sleep (see power.cpp): after POWER_IDLE_MS with no nc client and no motion, the CPU sleeps and
// wakes on Wi-Fi traffic or every POWER_SLEEP_TIMER_MS (battery sample/log). After a Wi-Fi wake it
// stays up POWER_WAKE_WINDOW_MS so an incoming nc connection can be accepted.
constexpr uint32_t POWER_IDLE_MS = 30000;
constexpr uint32_t POWER_SLEEP_TIMER_MS = 300000;
constexpr uint32_t POWER_WAKE_WINDOW_MS = 100;
