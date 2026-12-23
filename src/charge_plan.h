#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>

// Einmaliger Ladeplan: bis zur Abfahrt soll das Auto ein Ladeziel erreichen. Kennt evcc den Ladestand,
// gehört der Plan zum Fahrzeug und das Ziel ist in Prozent, sonst zum Ladepunkt und in kWh.
namespace chargeplan {
constexpr int DAY = 86400;
constexpr int DEFAULT_MINUTE = 7 * 60, DEFAULT_SOC = 80, DEFAULT_ENERGY = 20;
constexpr int MIN_SOC = 5, MAX_SOC = 100, MIN_ENERGY = 1, MAX_ENERGY = 200;

struct Plan {
  bool supported;
  bool soc;      // Ziel in Prozent statt in kWh
  int64_t time;  // Unixzeit der Abfahrt, 0 = kein Plan
  float goal;
  Plan(bool supported = false, bool soc = false, int64_t time = 0, float goal = 0)
      : supported(supported), soc(soc), time(goal > 0 ? time : 0), goal(time ? goal : 0) {}
};

inline bool same(const Plan& a, const Plan& b) {
  return a.supported == b.supported && a.soc == b.soc && a.time == b.time && std::fabs(a.goal - b.goal) < 0.05f;
}
inline bool confirmed(const Plan& readback, const Plan& target) { return readback.supported && same(readback, target); }

using Offset = int32_t (*)(time_t utc);  // Abstand der Ortszeit zu UTC, in der Firmware timezones::offsetSeconds

inline int64_t localDay(int64_t utc, Offset offset) {
  const int64_t local = utc + offset(utc);
  return local / DAY;
}
inline int minuteOfDay(int64_t utc, Offset offset) { return (int)((utc + offset(utc)) % DAY / 60); }

// Nächster Zeitpunkt, zu dem es in Ortszeit minute Uhr ist
inline int64_t next(int64_t now, int minute, Offset offset) {
  for (int64_t day = localDay(now, offset);; ++day) {
    const int64_t local = day * DAY + minute * 60;
    const int64_t utc = local - offset(local - offset(now));
    if (utc > now + 60) return utc;
  }
}

// Verschiebt die Abfahrt und bleibt dabei in den nächsten 24 Stunden. Ein in evcc für später gesetzter
// Plan springt dadurch nicht, sondern lässt sich normal verschieben.
inline int64_t shift(int64_t time, int minutes, int64_t now) {
  int64_t out = time + minutes * 60;
  if (out <= now + 60) out += DAY;
  else if (out > now + 60 + DAY && time <= now + 60 + DAY) out -= DAY;
  return out <= now + 60 ? now - now % 900 + 1800 : out;
}

inline float adjust(float goal, int step, bool soc) {
  const int value = (int)std::lround(goal) + step, low = soc ? MIN_SOC : MIN_ENERGY, high = soc ? MAX_SOC : MAX_ENERGY;
  return (float)(value < low ? low : value > high ? high : value);
}

// Pfad hinter /api/vehicles/<Name> (Prozent) bzw. /api/loadpoints/<n> (kWh); ohne Zeit mit DELETE aufzurufen.
// Nur schreiben, wenn evcc noch den Plan hat, den das Display gezeigt hat.
inline bool prepareWrite(char* path, size_t len, const Plan& fresh, const Plan& before, const Plan& target, int64_t now) {
  if (!fresh.supported || !same(fresh, before) || target.soc != fresh.soc || confirmed(fresh, target)) return false;
  const char* kind = target.soc ? "soc" : "energy";
  int n;
  if (!target.time) {
    n = snprintf(path, len, "/plan/%s", kind);
  } else {
    const int goal = (int)std::lround(target.goal);
    if (target.time <= now || goal < (target.soc ? MIN_SOC : MIN_ENERGY) || goal > (target.soc ? MAX_SOC : MAX_ENERGY))
      return false;
    const time_t at = (time_t)target.time;
    struct tm utc;
    char text[24];
    if (!gmtime_r(&at, &utc) || !strftime(text, sizeof(text), "%Y-%m-%dT%H:%M:%SZ", &utc)) return false;
    n = snprintf(path, len, "/plan/%s/%d/%s", kind, goal, text);
  }
  return n > 0 && static_cast<size_t>(n) < len;
}
}  // namespace chargeplan
