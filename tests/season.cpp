// Host test: c++ -std=c++11 -Wall -Wextra -Werror -Isrc tests/season.cpp -o /tmp/season && /tmp/season
#include <cassert>
#include <cstdio>

#include "season.h"

static void weekdays() {
  assert(season::weekday(2026, 12, 4) == 5);  // Freitag
  assert(season::weekday(2026, 12, 25) == 5);
  assert(season::weekday(2022, 12, 25) == 0);  // Sonntag
  assert(season::weekday(2028, 2, 29) == 2);   // Schalttag, Dienstag
  assert(season::weekday(2000, 1, 1) == 6);
}

// 1. Advent: der Tag davor gehört noch nicht dazu
static void firstSundayOfAdvent(int y, int m, int d) {
  assert(season::christmas(y, m, d));
  if (d > 1)
    assert(!season::christmas(y, m, d - 1));
  else
    assert(!season::christmas(y, 11, 30));
}

static void greetingWindow() {
  assert(season::contactFresh(true, 100, 100, 30000));  // Anlass und Prüfung im selben Durchlauf
  assert(season::contactFresh(true, 0, 0, 30000));      // Millis-Überlauf ist kein fehlender Anlass
  assert(!season::contactFresh(false, 0, 0, 30000));
  assert(season::contactFresh(true, UINT32_MAX, 0, 30000));
  assert(season::contactFresh(true, 100, 30100, 30000));
  assert(!season::contactFresh(true, 100, 30101, 30000));
}

static void lastingPreference() {
  bool enabled = false;
  uint16_t pausedYear = 2026;  // bereits gespeicherte Saisonpause
  assert(season::enabledInSettings(enabled, pausedYear));
  season::setEnabledInSettings(true, enabled, pausedYear);
  assert(!enabled && pausedYear == 2026);  // Speichern ohne Änderung lässt die Pause stehen
  season::setEnabledInSettings(false, enabled, pausedYear);
  assert(!enabled && pausedYear == 0);  // ein Speichervorgang reicht für dauerhaft aus
  assert(!season::enabledInSettings(enabled, pausedYear));
  season::setEnabledInSettings(true, enabled, pausedYear);
  assert(enabled && pausedYear == 0);
}

int main() {
  weekdays();
  greetingWindow();
  lastingPreference();
  firstSundayOfAdvent(2026, 11, 29);
  firstSundayOfAdvent(2022, 11, 27);  // 25. Dezember ist ein Sonntag: 4. Advent am 18.
  firstSundayOfAdvent(2027, 11, 28);
  firstSundayOfAdvent(2028, 12, 3);  // 25. Dezember ist ein Montag: 4. Advent am 24.
  firstSundayOfAdvent(2025, 11, 30);
  assert(season::christmas(2026, 12, 24));
  assert(season::christmas(2026, 12, 27));  // letzter Tag
  assert(!season::christmas(2026, 12, 28));
  assert(!season::christmas(2026, 12, 31));
  assert(!season::christmas(2027, 1, 1));
  assert(!season::christmas(2027, 1, 6));
  assert(!season::christmas(2026, 10, 31));
  // „Ausschalten“ am Display gilt nur bis zum Ende dieser Weihnachtszeit
  assert(!season::optOutOver(0, 2026, 12, 28));
  assert(!season::optOutOver(2026, 2026, 11, 29));
  assert(!season::optOutOver(2026, 2026, 12, 27));
  assert(season::optOutOver(2026, 2026, 12, 28));
  assert(season::optOutOver(2026, 2027, 1, 1));
  assert(season::optOutOver(2026, 2027, 11, 28));
  assert(!season::christmas(2026, 7, 15));
  assert(!season::christmas(2026, 2, 1));
  puts("season: ok");
  return 0;
}
