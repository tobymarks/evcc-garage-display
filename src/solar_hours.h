#pragma once

#include <cstdio>
#include <ctime>

#include "timezones.h"

// Ordnet die Stundenwerte von evcc den Stunden des Displays zu.
namespace solarhours {

// "2026-12-23T10:00:00+01:00" oder "…Z". Der Versatz gehört zum evcc-Server, nicht zum Display.
inline bool parseTimestamp(const char* text, time_t& out) {
  int year, month, day, hour, minute, second, end = 0;
  if (sscanf(text, "%4d-%2d-%2dT%2d:%2d:%2d%n", &year, &month, &day, &hour, &minute, &second, &end) != 6) return false;
  const char* zone = text + end;
  if (*zone == '.')  // Sekundenbruchteile
    do ++zone;
    while (*zone >= '0' && *zone <= '9');
  int offset = 0;
  if (*zone == '+' || *zone == '-') {
    int hours, minutes;
    if (sscanf(zone + 1, "%2d:%2d", &hours, &minutes) != 2) return false;
    offset = (hours * 60 + minutes) * (*zone == '-' ? -60 : 60);
  } else if (*zone != 'Z') {
    return false;
  }
  if (month < 1 || month > 12) return false;
  // Tage seit 1970; das Jahr beginnt hier im März, damit der Schalttag am Ende liegt
  const int y = year - (month <= 2);
  const int dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const long days = 365L * y + y / 4 - y / 100 + y / 400 + dayOfYear - 719468L;
  out = (time_t)days * 86400 + hour * 3600 + minute * 60 + second - offset;
  return true;
}

// Stunde am Display (0…23), -1 außerhalb des angezeigten Tages
inline int hourOf(time_t at, time_t dayStart, time_t dayEnd) {
  struct tm local;
  if (at < dayStart || at >= dayEnd || !timezones::localTime(&at, &local)) return -1;
  return local.tm_hour;
}

}  // namespace solarhours
