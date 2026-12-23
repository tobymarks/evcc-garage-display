#include "timezones.h"

#include <algorithm>
#include <cstring>

namespace timezones {

struct Transition {
  uint32_t utc;
  int32_t offset;
};

#include "timezone_data.inc"

const size_t OPTION_COUNT = sizeof(OPTIONS) / sizeof(OPTIONS[0]);
const size_t MENU_OPTION_COUNT = sizeof(MENU_OPTIONS) / sizeof(MENU_OPTIONS[0]);
static const Zone* selected;
static constexpr int SECONDS_PER_DAY = 86400;

const Zone* find(const char* name) {
  const Zone* end = OPTIONS + OPTION_COUNT;
  const Zone* it = std::lower_bound(OPTIONS, end, name,
                                    [](const Zone& zone, const char* key) { return std::strcmp(zone.name, key) < 0; });
  return it != end && std::strcmp(it->name, name) == 0 ? it : nullptr;
}

const Zone& defaultZone() { return *find("Europe/Berlin"); }

void use(const Zone& zone) { selected = &zone; }

static const Zone& activeZone() { return selected ? *selected : defaultZone(); }

static const Transition* transitionAt(const Zone& zone, time_t utc) {
  const Transition* first = TRANSITIONS + zone.first;
  const auto* next = std::upper_bound(first, first + zone.count, utc,
                                      [](time_t epoch, const Transition& step) { return epoch < step.utc; });
  return next == first ? first : next - 1;
}

int32_t offsetSeconds(time_t utc) { return transitionAt(activeZone(), utc)->offset; }

struct tm* localTime(const time_t* utc, struct tm* local) {
  const time_t wall = *utc + offsetSeconds(*utc);
  return gmtime_r(&wall, local);
}

static time_t startOfDay(const Zone& zone, time_t midnight) {
  // A local midnight can repeat or be skipped. Use the first UTC instant
  // on or after it, testing each offset segment around the boundary.
  time_t begin = midnight - SECONDS_PER_DAY;
  const auto* step = transitionAt(zone, begin);
  const auto* end = TRANSITIONS + zone.first + zone.count;
  for (; step + 1 != end; ++step) {
    const time_t candidate = std::max(begin, midnight - step->offset);
    const time_t next = (step + 1)->utc;
    if (candidate < next) return candidate;
    begin = next;
  }
  return std::max(begin, midnight - step->offset);
}

void localDayBounds(time_t now, time_t& start, time_t& end) {
  const Zone& zone = activeZone();
  const time_t wall = now + transitionAt(zone, now)->offset;
  const time_t midnight = wall - (wall % SECONDS_PER_DAY + SECONDS_PER_DAY) % SECONDS_PER_DAY;
  start = startOfDay(zone, midnight);
  end = startOfDay(zone, midnight + SECONDS_PER_DAY);
}

}  // namespace timezones
