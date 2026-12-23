#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>

// Hinweise zum Laden: wann evcc das nächste günstige oder CO2-arme Zeitfenster sieht und bis wohin geladen wird
namespace hints {
// "2026-12-24T00:00:00+01:00" oder "…Z", auch mit Sekundenbruchteilen → Unixzeit; 0 = keine (brauchbare) Zeit.
// evcc schreibt "kein Zeitpunkt" als null oder als Jahr 1.
inline int64_t parseTime(const char* text) {
  int y, mo, d, h, mi, s, used = 0;
  if (!text || sscanf(text, "%4d-%2d-%2dT%2d:%2d:%2d%n", &y, &mo, &d, &h, &mi, &s, &used) != 6 || !used) return 0;
  if (y < 2020 || y > 2100 || mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 23 || mi < 0 || mi > 59 ||
      s < 0 || s > 60)
    return 0;
  const char* p = text + used;
  if (*p == '.')
    do p++;
    while (*p >= '0' && *p <= '9');
  int offset = 0;
  if (*p == '+' || *p == '-') {
    int oh, om, n = 0;
    if (sscanf(p + 1, "%2d:%2d%n", &oh, &om, &n) != 2 || n != 5 || p[6] || oh < 0 || oh > 14 || om < 0 || om > 59)
      return 0;
    offset = (oh * 60 + om) * (*p == '-' ? -60 : 60);
  } else if (*p != 'Z' || p[1]) {
    return 0;
  }
  // Tage seit 1970 im gregorianischen Kalender; das Jahr beginnt dabei im März
  const int year = y - (mo <= 2);
  const int era = year / 400, yoe = year - era * 400;
  const int doy = (153 * (mo + (mo > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int64_t days = (int64_t)era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
  return days * 86400 + h * 3600 + mi * 60 + s - offset;
}

// Sekunden bis zum Beginn; 0 = kein Hinweis (kein Zeitpunkt, schon vorbei, Uhrzeit noch unbekannt)
inline uint32_t secondsUntil(int64_t start, int64_t now) {
  if (now < 1700000000 || start <= now || start - now > 7 * 86400) return 0;
  return (uint32_t)(start - now);
}

// "2:07 h", unter einer Stunde "45 min"; angefangene Minuten zählen voll
inline void formatWait(char* buf, size_t len, uint32_t seconds) {
  const unsigned minutes = (seconds + 59) / 60;
  if (minutes < 60) snprintf(buf, len, "%u min", minutes);
  else snprintf(buf, len, "%u:%02u h", minutes / 60, minutes % 60);
}

// Tatsächlich geltendes Limit in Prozent: das niedrigere aus evcc und Fahrzeug. 0 = keins oder schon erreicht
inline int targetSoc(float soc, float limitSoc, float vehicleLimitSoc) {
  float target = 100;
  if (limitSoc > 0 && limitSoc < target) target = limitSoc;
  if (vehicleLimitSoc > 0 && vehicleLimitSoc < target) target = vehicleLimitSoc;
  const int percent = (int)lroundf(target);
  return soc > 0 && percent < 100 && lroundf(soc) < percent ? percent : 0;
}

// Phasen, mit denen Smart startet. Bei fest dreiphasigem Ladepunkt meldet evcc zwei aktive Phasen nur,
// wenn das zugeordnete Fahrzeug nicht mehr kann – auch schon vor dem Anstecken.
inline int startPhases(int configured, int active, bool switchable) {
  if (configured == 3 && active == 2) return 2;
  if (configured == 1 || configured == 3) return configured;
  return switchable ? 1 : 3;
}
}  // namespace hints
