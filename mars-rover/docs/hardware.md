# Hardware

## Parts

| Part | Qty | Link |
|---|---|---|
| Seeed XIAO ESP32-C6 | 1 | |
| GA12-N20 6 V DC gear motor (60 or 100 RPM, no encoder) | 6 | 3 per side, wired in parallel |
| TB6612FNG dual H-bridge motor driver module | 1 | |
| Adafruit PCA9548 8-channel I2C mux (STEMMA QT, product 5626) | 1 | powers and isolates the sensors |
| VL53L0X time-of-flight distance sensor module | 2 | front and back |
| BH1750 (GY-302) light sensor module | 2 | left and right |
| 3.7 V Li-ion / LiPo cell (protected) | 1 | |
| CN3065 solar LiPo charger module | 1 | |
| 6 V mini solar panel (1.5-2.5 W) | 1 | |
| DC-DC step-up boost module (MT3608 or fixed 5 V) | 1 | motor supply |
| 220 k resistor | 2 | battery sense divider |
| 100 k resistor | 1 | `STBY` pull-down |
| Adafruit LSM6DSOX 6-DoF accelerometer + gyroscope (STEMMA QT, product 4438) | 1 | main I2C bus |
| 100 nF ceramic capacitor | 7 | 1 per motor, 1 on the battery sense pin |
| 220-470 uF electrolytic capacitor (>= 10 V) | 1 | across `VM` / `GND` |
| SPDT power switch (>= 2 A) | 1 | |

See [project-overview.md](project-overview.md) for buying notes.

## Specs

| Part | Supply | Interface | Notes |
|---|---|---|---|
| XIAO ESP32-C6 | 5 V on `5V`/USB, 3.3 V logic (not 5 V tolerant) | | Wi-Fi, light sleep |
| GA12-N20 motors | 6 V nominal | PWM via TB6612FNG | no encoders, open-loop distance |
| TB6612FNG | `VM` 4.5-13.5 V, `VCC` 2.7-5.5 V | 3.3 V logic, PWM | 1.2 A continuous per channel |
| PCA9548 mux | 3.3 V from `3V3` (the board regulates what the connectors supply) | I2C 0x70 | one channel open at a time, `RST` active low |
| VL53L0X | 2.6-3.5 V (module `VIN` 3.3 V) | I2C 0x29 (both, one per mux channel) | about 2 m max range, narrow cone |
| BH1750 | 3.3 V | I2C 0x23 (both, one per mux channel) | 1-65535 lux, 120 ms per reading |
| LSM6DSOX | 3.3 V | I2C 0x6A (0x6B with the `SDO/ADDR` pad bridged) | main bus, not behind the mux |
| CN3065 | solar 4.4-6 V in | | 500 mA max charge, 4.2 V cutoff |
| Li-ion cell | 3.0-4.2 V | | measured through the 220k/220k divider |


## Wiring

| Signal | Part / wire | XIAO pin | GPIO |
|---|---|---|---|
| Battery sense | Divider midpoint (220k/220k) | MTCK pad (back) | 6 |
| `AIN1` | TB6612FNG, left motors | D6 | 16 |
| `AIN2` | TB6612FNG, left motors | D7 | 17 |
| `PWMA` | TB6612FNG, left motors | D8 | 19 |
| `BIN1` | TB6612FNG, right motors | D9 | 20 |
| `BIN2` | TB6612FNG, right motors | D10 | 18 |
| `PWMB` | TB6612FNG, right motors | D3 | 21 |
| `STBY` | TB6612FNG standby (not tied to 3V3) | D0 | 0 |
| `SDA` (blue) | PCA9548 mux and LSM6DSOX | D4 | 22 |
| `SCL` (yellow) | PCA9548 mux and LSM6DSOX | D5 | 23 |
| Mux `RST` | PCA9548 reset, active low (optional) | D2 | 2 |
| Spare | | D1 | 1 |
| Mux power | `3V3` (red) and `GND` (black) to the mux `VIN`/`GND` | `3V3` / `GND` | |

Mux channels (every sensor except the IMU hangs off the mux through its own STEMMA QT cable or pads):

| Mux channel | Device | Address |
|---|---|---|
| 0 | BH1750 left | 0x23 |
| 1 | BH1750 right | 0x23 |
| 2 | VL53L0X front | 0x29 |
| 3 | VL53L0X back | 0x29 |
| 4-7 | free | |

- **STBY:** add a ~100 kΩ pull-down to GND so the driver stays disabled while the pin floats during boot/reset. Drive HIGH only after the pins are initialized. GPIO0 is an LP GPIO, so it can be held LOW through deep sleep with `gpio_hold_en()`.
- **Sensor power and sleep:** the mux board powers the sensors (from the XIAO `3V3`) and they stay powered. In idle light sleep and deep sleep the firmware puts each one in its own low-power mode instead (BH1750 power-down, LSM6DSOX power-down; the VL53L0X is single-shot, so it idles on its own). `power::sensorsWake()` brings them back; any new code that reads a sensor must call it first. There is no switched sensor rail any more, so D1 is free.
- **I2C mux:** `select(channel)` opens one channel and closes the others (`src/mux.cpp`). Sensors on different channels can share an address, which is why both BH1750s sit at 0x23 and both VL53L0Xs at 0x29. The mux and the IMU are on the main bus and answer whatever channel is open. If the bus hangs, the firmware pulses `RST` (D2) and re-initializes; leave D2 unwired and everything else still works.
- **Cabling (STEMMA QT):** blue = `SDA`, yellow = `SCL`, red = 3.3 V, black = `GND`.
- **TB6612 power:** `VCC` to 3V3 (logic only), `VM` to the boost output (with the bulk cap), `GND` common.
- **BH1750s:** `ADDR` open/GND on both (0x23). They no longer need the `ADDR` to 3V3 trick, so remove that wire if it is still there (it would put that sensor at 0x5C, where the firmware does not look). Check each channel with `i2c`. D4/D5 are the default `Wire` pins on the XIAO C6.
- **VL53L0X:** both modules on their own mux channel (front 2, back 3) with `XSHUT` and `GPIO1` left open. Both keep the default address 0x29, so no `XSHUT` re-addressing is needed. The back sensor's offset (`DIST_BACK_SENSOR_OFFSET_MM`) is still the front's value: touch the rear against a wall, read `dist`, and set it.
- **LSM6DSOX:** on the main bus at 0x6A, 104 Hz, accel +-4 g, gyro +-500 deg/s. `imu::loop` (50 Hz while awake) keeps heading, pitch, roll, yaw rate and vibration in the body frame set by `IMU_ORIENT` in `config.h`. Gyro bias is measured with `imucal` (rover still) and saved to flash. `imu` prints everything, `imu live` streams 5 s, `imu zero` zeroes heading. `safety.cpp` uses it for two protections: pitch or roll past `TIP_DEG` (45) for 0.5 s stops the motors, ends any drive mode, logs `FAULT: tipped over`, and `motors::set` refuses to drive until the rover is back inside `RIGHT_DEG` (30) for 1 s (`Righted after N s`). A forward-driving accel spike of `BUMP_G` logs `Bumped (x g)` and makes explore/seek back up as an obstacle. `BUMP_G` was tuned from `imu live` peaks (free driving 0.04-0.15 g, wall hit 0.71 g).

Turns use the gyro (`imu::yawTotal()`) when the IMU is present and fall back to the old timers otherwise: explore's Look sweeps +-`EXPLORE_LOOK_DEG` and Turn faces the heading with the most room; seek spins `SEEK_SCAN_DEG` (360) noting lux against heading, then turns back to the brightest heading. Heading hold (`headinghold.cpp`) trims the wheel power while driving forward (explore, seek when not steering toward light, and manual `f`/`d`/`m` with equal forward power): trim = `HOLD_KP` x heading error - `HOLD_KD` x yaw rate, slowing the wheel on the side it should turn toward. `hold on|off` toggles it (saved) for A/B tests; `imu live` shows the current `trim`. Reverse moves are not held.

`turn <deg> [speed]` turns by the gyro (positive = left) and `spin <speed>` reports deg/s at that power.
- **Pull-ups:** the mux board, the IMU and each sensor module have I2C pull-ups. If the bus is flaky at 400 kHz, cut a pull-up jumper on some of the modules.
- **PWM:** only `PWMA`/`PWMB` need PWM; LEDC can route to any GPIO on the C6.

## Power

```
solar panel (6 V) -> CN3065 SOLAR IN
CN3065 BAT+/BAT- <-> Li-ion cell
cell BAT+ -> power switch -> boost module VIN   (motor current bypasses the CN3065 LOAD pin)
boost output (5.2-5.5 V) -> TB6612 VM (+ bulk cap)
cell -> XIAO (connected directly to the battery, not through the booster)
XIAO 3V3 -> TB6612 VCC
XIAO 3V3 -> PCA9548 VIN -> BH1750 x2, VL53L0X x2 (through the mux STEMMA QT connectors); LSM6DSOX on the same SDA/SCL
battery + -> 220k -> GPIO6 -> 220k -> GND  (100 nF from GPIO6 to GND)
```

- **Rails:** battery 3.0-4.2 V, motor rail 5.2-5.5 V, logic 3.3 V from the XIAO regulator.
- **Common ground:** battery -, CN3065, boost, TB6612, XIAO and all sensors share `GND`.
- **Brownouts:** the bulk cap across `VM`/`GND` keeps motor start-up from resetting the ESP32.

Current draw and battery life: [power.md](power.md).

## Cautions

1. **C6 pin restrictions.** Avoid GPIO3 (RF switch power) and GPIO14 (antenna select), and the strapping pins GPIO4/5/8/9/15. See [xiao-esp32c6.md](../../docs/xiao-esp32c6.md).
2. **3.3 V logic.** ESP32-C6 GPIOs are not 5 V tolerant.
