#pragma once

// Weihnachtszeit für die saisonale Deko: vom 1. Advent bis einschließlich 27. Dezember – danach schaltet sie sich
// von selbst ab. Nur Datumsrechnung, damit der Hosttest (tests/season.cpp) ohne Arduino auskommt.
namespace season {

// Wochentag nach Sakamoto, 0 = Sonntag; m: 1–12
inline int weekday(int y, int m, int d) {
  static const int OFFSET[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
  if (m < 3) y -= 1;
  return (y + y / 4 - y / 100 + y / 400 + OFFSET[m - 1] + d) % 7;
}

// Tag des 1. Advents als Tag im Dezember; 0 und kleiner liegen im November (0 = 30., −1 = 29. November …).
// Der 4. Advent ist der letzte Sonntag vor dem 25. Dezember, der 1. drei Wochen davor.
inline int firstAdvent(int y) {
  const int w = weekday(y, 12, 25);
  return 25 - (w == 0 ? 7 : w) - 21;
}

constexpr int LAST_DAY = 27;  // letzter Tag der Deko im Dezember

inline bool christmas(int y, int m, int d) {
  if (m == 11) return d - 30 >= firstAdvent(y);
  if (m == 12) return d >= firstAdvent(y) && d <= LAST_DAY;
  return false;
}

// „Ausschalten“ beim Weihnachtsgruß gilt nur für die Weihnachtszeit des Jahres offYear (0 = nicht ausgeschaltet):
// true, sobald sie vorbei ist – dann ist die Deko wieder an, und im nächsten Advent fragt das Display neu
inline bool optOutOver(int offYear, int y, int m, int d) { return offYear && !(y == offYear && christmas(y, m, d)); }

}  // namespace season
