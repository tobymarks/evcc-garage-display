#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>

namespace timezones {

struct Zone {
  const char* name;
  uint16_t first;
  uint16_t count;
};

extern const Zone OPTIONS[];
extern const size_t OPTION_COUNT;
extern const Zone* const MENU_OPTIONS[];
extern const size_t MENU_OPTION_COUNT;
const Zone* find(const char* name);
const Zone& defaultZone();

// Call during setup, before starting the evcc task. Changes apply after reboot.
void use(const Zone& zone);
int32_t offsetSeconds(time_t utc);
struct tm* localTime(const time_t* utc, struct tm* local);
void localDayBounds(time_t now, time_t& start, time_t& end);

}  // namespace timezones
