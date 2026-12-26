#include "update_schedule.h"

#include <cassert>
#include <cstdint>

int main() {
  constexpr uint32_t first = 2 * 60000UL;
  constexpr uint32_t shortInterval = 6 * 3600000UL;
  constexpr uint32_t longInterval = 24 * 3600000UL;

  updater::CheckSchedule schedule;
  assert(!schedule.due(first - 1, false));
  assert(!schedule.due(first - 1, true));
  assert(schedule.due(first, false));
  assert(schedule.due(first, true));

  schedule.afterAttempt(first);
  assert(!schedule.due(first + shortInterval - 1, false));
  assert(schedule.due(first + shortInterval, false));
  assert(!schedule.due(first + shortInterval, true));
  assert(!schedule.due(first + longInterval - 1, true));
  assert(schedule.due(first + longInterval, true));

  // Manual checks remain immediate and start a fresh interval after dispatch.
  const uint32_t manual = first + 1000;
  schedule.checkNow();
  assert(schedule.due(manual, true));
  schedule.afterAttempt(manual);
  assert(!schedule.due(manual + longInterval - 1, true));
  assert(schedule.due(manual + longInterval, true));

  // If the update task cannot start, retain the two-minute retry.
  schedule.retrySoon(manual);
  assert(!schedule.due(manual + first - 1, true));
  assert(schedule.due(manual + first, true));

  // millis() wraps without skipping or advancing the periodic check.
  const uint32_t beforeWrap = UINT32_MAX - 1000;
  schedule.afterAttempt(beforeWrap);
  assert(!schedule.due(beforeWrap + longInterval - 1, true));
  assert(schedule.due(beforeWrap + longInterval, true));
}
