// Host test: c++ -std=c++11 -Isrc tests/charge_hints.cpp -o /path/to/charge-hints
#include <cassert>
#include <cstring>
#include <initializer_list>

#include "charge_hints.h"

static bool wait(uint32_t seconds, const char* expected) {
  char buf[16];
  hints::formatWait(buf, sizeof(buf), seconds);
  return !strcmp(buf, expected);
}

int main() {
  using namespace hints;
  assert(parseTime("1970-01-01T00:00:00Z") == 0);
  assert(parseTime("2026-12-24T00:00:00Z") == 1798070400);
  assert(parseTime("2026-12-24T00:00:00+01:00") == 1798070400 - 3600);
  assert(parseTime("2026-12-23T19:30:00-03:30") == 1798070400 - 3600);
  assert(parseTime("2026-12-24T00:00:00.123456+01:00") == 1798070400 - 3600);
  assert(parseTime("2028-02-29T12:00:00Z") == 1835438400);
  for (const char* bad : {"", "0001-01-01T00:00:00Z", "null", "2026-12-24", "2026-12-24T00:00:00", "2026-13-24T00:00:00Z",
                          "2026-12-24T00:00:00+01", "2026-12-24T00:00:00+01:00x", "2026-12-24T00:00:00Zx"})
    assert(!parseTime(bad));
  assert(!parseTime(nullptr));

  const int64_t now = 1798070400;
  assert(secondsUntil(now + 7620, now) == 7620);
  assert(!secondsUntil(now, now) && !secondsUntil(now - 1, now) && !secondsUntil(0, now));
  assert(!secondsUntil(now, 1000));               // Uhr noch nicht gestellt
  assert(!secondsUntil(now + 8 * 86400, now));    // unplausibel weit weg

  assert(wait(1, "1 min") && wait(60, "1 min") && wait(61, "2 min") && wait(59 * 60, "59 min"));
  assert(wait(59 * 60 + 1, "1:00 h") && wait(7620, "2:07 h") && wait(26 * 3600, "26:00 h"));

  assert(targetSoc(82, 90, 0) == 90 && targetSoc(82, 90, 85) == 85 && targetSoc(82, 100, 85) == 85);
  assert(!targetSoc(82, 100, 0) && !targetSoc(82, 0, 0) && !targetSoc(0, 80, 0));
  assert(!targetSoc(80, 80, 0) && !targetSoc(79.6f, 80, 0) && !targetSoc(90, 80, 0));

  assert(startPhases(3, 2, false) == 2 && startPhases(3, 3, false) == 3 && startPhases(3, 0, false) == 3);
  assert(startPhases(3, 1, false) == 3 && startPhases(1, 2, false) == 1);
  assert(startPhases(0, 2, true) == 1 && startPhases(0, 3, false) == 3);
}
