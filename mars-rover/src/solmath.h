// Mission time arithmetic. No Arduino dependencies, so it can be compiled and checked on a computer.
#pragma once
#include <stdint.h>

namespace solmath {

struct SolTime {
  int32_t sol;       // landing day is sol 0
  uint32_t hours;    // since this sol began, ordinary hours (a sol reaches 24:39)
  uint32_t minutes;
};

// `solSeconds` is the sol length. A clock that reads earlier than the landing counts as the landing.
inline SolTime solTime(int64_t landing, int64_t now, uint32_t solSeconds) {
  int64_t el = now > landing ? now - landing : 0;
  uint32_t into = (uint32_t)(el % solSeconds);
  return {(int32_t)(el / solSeconds), into / 3600, into / 60 % 60};
}

}  // namespace solmath
