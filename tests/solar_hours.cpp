#include <cassert>
#include <initializer_list>

#include "solar_hours.h"

static void use(const char* name) {
  const auto* zone = timezones::find(name);
  assert(zone);
  timezones::use(*zone);
}

static time_t at(const char* text) {
  time_t t = 0;
  assert(solarhours::parseTimestamp(text, t));
  return t;
}

// Stunde am Display für einen Zeitstempel von evcc, "now" bestimmt den angezeigten Tag
static int hour(const char* text, const char* now) {
  time_t start, end;
  timezones::localDayBounds(at(now), start, end);
  return solarhours::hourOf(at(text), start, end);
}

int main() {
  assert(at("1970-01-01T00:00:00Z") == 0);
  assert(at("2024-02-29T00:00:00Z") == 1709164800);
  assert(at("2024-03-01T00:00:00Z") == 1709251200);
  assert(at("2026-12-23T10:00:00+01:00") == at("2026-12-23T09:00:00Z"));
  assert(at("2026-12-23T10:00:00-03:30") == at("2026-12-23T13:30:00Z"));
  assert(at("2026-12-23T09:00:00.123Z") == at("2026-12-23T09:00:00Z"));
  time_t t;
  for (const char* bad : {"", "null", "2026-12-23", "2026-12-23T10:00:00", "2026-12-23T10:00:00+", "2026-13-23T10:00:00Z"})
    assert(!solarhours::parseTimestamp(bad, t));

  // evcc und Display in derselben Zeitzone: wie bisher
  use("Europe/Berlin");
  const char* now = "2026-12-23T12:00:00+01:00";
  assert(hour("2026-12-23T00:00:00+01:00", now) == 0);
  assert(hour("2026-12-23T23:00:00+01:00", now) == 23);
  // evcc läuft in UTC, zum Beispiel in Docker ohne TZ
  assert(hour("2026-12-23T09:00:00Z", now) == 10);
  assert(hour("2026-12-22T23:00:00Z", now) == 0);
  assert(hour("2026-07-01T09:00:00Z", "2026-07-01T12:00:00Z") == 11);
  // Slots außerhalb des Tages gehören nicht ans andere Ende des Diagramms
  assert(hour("2026-12-22T22:00:00Z", now) == -1);
  assert(hour("2026-12-23T23:00:00Z", now) == -1);

  use("America/New_York");
  assert(hour("2026-12-23T12:00:00+01:00", now) == 6);
  use("Asia/Kathmandu");  // Viertelstunden-Versatz: der erste Slot beginnt noch am Vortag
  assert(hour("2026-12-23T19:00:00+01:00", "2026-12-23T20:00:00Z") == -1);
  assert(hour("2026-12-23T20:00:00+01:00", "2026-12-23T20:00:00Z") == 0);

  // Prognose: volle Stunden ab Tagesbeginn. Nach der Zeitumstellung zählt die Uhr, nicht die Zahl der Stunden.
  use("Europe/Berlin");
  time_t start, end;
  timezones::localDayBounds(at("2026-03-29T12:00:00+02:00"), start, end);
  assert(solarhours::hourOf(start + 1 * 3600, start, end) == 1);
  assert(solarhours::hourOf(start + 2 * 3600, start, end) == 3);
  assert(solarhours::hourOf(at("2026-03-29T12:00:00+02:00"), start, end) == 12);
  assert(solarhours::hourOf(start + 23 * 3600, start, end) == -1);
  timezones::localDayBounds(at("2026-10-25T12:00:00+01:00"), start, end);
  assert(solarhours::hourOf(start + 3 * 3600, start, end) == 2);
  assert(solarhours::hourOf(start + 24 * 3600, start, end) == 23);
}
