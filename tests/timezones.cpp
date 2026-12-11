#include <cassert>
#include <cstring>

#include "screen_schedule.h"
#include "timezones.h"

static time_t utc(int year, int month, int day, int hour = 0, int minute = 0) {
  struct tm date{};
  date.tm_year = year - 1900;
  date.tm_mon = month - 1;
  date.tm_mday = day;
  date.tm_hour = hour;
  date.tm_min = minute;
  return timegm(&date);
}

static void use(const char* name) {
  const auto* zone = timezones::find(name);
  assert(zone);
  timezones::use(*zone);
}

int main() {
  assert(timezones::OPTION_COUNT == 597);
  assert(timezones::MENU_OPTION_COUNT == 93);
  assert(!timezones::find("Invalid/Zone"));
  assert(std::strcmp(timezones::defaultZone().name, "Europe/Berlin") == 0);
  for (size_t i = 0; i < timezones::OPTION_COUNT; ++i)
    assert(timezones::find(timezones::OPTIONS[i].name) == &timezones::OPTIONS[i]);

  bool hasUtc = false;
  bool hasLisbon = false;
  bool hasBerlin = false;
  for (size_t i = 0; i < timezones::MENU_OPTION_COUNT; ++i) {
    const auto* zone = timezones::MENU_OPTIONS[i];
    assert(zone != timezones::find("US/Eastern"));
    hasBerlin |= zone == &timezones::defaultZone();
    hasUtc |= zone == timezones::find("Etc/UTC");
    hasLisbon |= zone == timezones::find("Europe/Lisbon");
    if (i) assert(std::strcmp(timezones::MENU_OPTIONS[i - 1]->name, zone->name) < 0);
  }
  assert(hasUtc && hasLisbon && hasBerlin);

  use("Europe/Lisbon");
  assert(timezones::offsetSeconds(utc(2026, 1, 15)) == 0);
  assert(timezones::offsetSeconds(utc(2100, 7, 15)) == 3600);
  time_t start, end;
  timezones::localDayBounds(utc(2026, 3, 29, 12), start, end);
  assert(start == utc(2026, 3, 29) && end == start + 23 * 3600);
  timezones::localDayBounds(utc(2026, 10, 25, 12), start, end);
  assert(start == utc(2026, 10, 24, 23) && end == start + 25 * 3600);

  const screen::Window window{true, 2 * 60, 3 * 60};
  assert(window.modeAt(utc(2026, 3, 29, 0, 59), true, timezones::localTime) == screen::Mode::Outside);
  assert(window.modeAt(utc(2026, 3, 29, 1, 0), true, timezones::localTime) == screen::Mode::Inside);

  use("Africa/Casablanca");
  assert(timezones::offsetSeconds(utc(2026, 1, 15)) == 3600);
  assert(timezones::offsetSeconds(utc(2026, 3, 5)) == 0);
  use("Asia/Kathmandu");
  assert(timezones::offsetSeconds(utc(2026, 12, 6)) == 20700);
  use("US/Eastern");
  assert(timezones::offsetSeconds(utc(2026, 12, 6)) == -18000);
  use("America/Santiago");
  timezones::localDayBounds(utc(2026, 9, 6, 12), start, end);
  assert(start == utc(2026, 9, 6, 4) && end == start + 23 * 3600);
}
