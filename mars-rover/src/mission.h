// Sols and the mission log: network time, per-sol totals, and an event log kept in flash.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace mission {

void begin();             // mounts the log storage and loads the mission; call before any event()
void loop(uint32_t now);  // starts network time, rolls over sols, saves totals

// Adds a log entry (printf-style), stamped with the sol, or "SOL --" and uptime if that is unknown.
void event(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void obstacle();          // counts toward the sol totals; not logged on its own

bool landed();
bool land();              // starts the mission now; false if the time is not known yet
bool relandAndClear();    // new mission: clears the log, then lands; false (log kept) if time unknown
void printStatus();       // `sol` command
void printLog(int sol, int maxLines);  // last maxLines entries; sol < 0 = every sol

}  // namespace mission
