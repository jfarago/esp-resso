# Sols and the mission log

## Commands (over `nc`; none of them interrupt driving)

| Command | What it does |
|---|---|
| `mission land` | Starts the mission (needs network time) |
| `mission land confirm` | Starts a new mission and **clears the log** |
| `sol` | Sol, sol clock and today's totals |
| `log [n]` | Last `n` entries (default 20, at most 100) |
| `log sol <n>` | Entries from sol `n` (the last 100) |
| `note <text>` | Adds your own entry (the whole command line is limited to 95 characters) |

## How sols work
- A sol is 88,775 s (24 h 39 m 35 s). Landing day is sol 0.
- `SOL 14 +06:12` is 6 h 12 min (ordinary hours) since that sol began. Sols start at the landing time, not at Martian midnight.
- Time comes from NTP over Wi-Fi. Until the rover has landed and has the time, entries read `SOL -- [uptime]`.
- A `SUMMARY` entry (distance, obstacles, battery range) is written when the rover first notices a new sol. Sols it never saw get none. Totals are saved at each log entry and every 5 minutes, so a sudden power cut can lose recent changes.

## Storage
LittleFS on the default `spiffs` partition: `/log.txt` and `/log.old`, 64 KB each; the older one is dropped. Landing time and sol totals are in NVS (`mission` namespace). The first boot formats the partition. A USB full erase removes everything.

## Distance
For fun, `odo` and the sol totals show each real inch as one foot (`ft`). Commands that take a distance (`d`, `cal`, `buf`) still use real inches. Log entries saved before this change keep `in`.

`odometer.cpp` follows every motor power change, so manual moves, explore and seek all count. Spinning in place adds nothing. It is open-loop: arcs are rough, and a stuck rover's spinning wheels still count.

## Testing on the rover
Not yet verified on hardware:
1. `mission land`, `sol`, `note hello`, `log`.
2. Reboot, `deepsleep 1`, and a wireless flash: `sol` and `log` should keep their data.
3. `explore` for a while, then `stop`: check `odo`, `sol` and the run entries. `log` and `note` during `explore` should not stop it.
4. For summaries, set `SOL_SECONDS` to `300` in `include/config.h`, flash, wait past a boundary, then restore it. Land again afterward, since changing the length renumbers sols.
