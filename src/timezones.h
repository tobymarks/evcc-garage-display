#pragma once

#include <cstdint>

#include <cstring>

#include "config.h"

namespace timezones {

struct Zone {
  const char* name;
  const char* rule;
};

// Use stable IANA names in saved settings. ESP-IDF's clock uses POSIX rules;
// it does not have a zoneinfo database.
inline constexpr Zone DEFAULT_ZONE{"Europe/Berlin", TIMEZONE};
inline constexpr Zone OPTIONS[] = {
    {"Etc/UTC", "UTC0"},
    {"Atlantic/Azores", "AZOT1AZOST,M3.5.0/0,M10.5.0/1"},
    {"Europe/Lisbon", "WET0WEST,M3.5.0/1,M10.5.0/2"},
    {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0/2"},
    DEFAULT_ZONE,
    {"Europe/Warsaw", DEFAULT_ZONE.rule},
    {"Europe/Helsinki", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0"},
    {"America/Denver", "MST7MDT,M3.2.0,M11.1.0"},
    {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0"},
    {"Asia/Tokyo", "JST-9"},
    {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
};

inline const Zone* find(const char* name) {
  for (const auto& zone : OPTIONS) {
    if (std::strcmp(zone.name, name) == 0) return &zone;
  }
  return nullptr;
}

}  // namespace timezones
