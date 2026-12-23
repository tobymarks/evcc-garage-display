#pragma once

#include <climits>
#include <cmath>
#include <cstdio>

// Preisgrenze eines Ladepunkts (smartCostLimit bei einem Preistarif): Smart lädt, solange der Preis
// höchstens so hoch ist. Das Display rechnet in Tausendsteln der Hauptwährung, also 0,1 ct.
namespace pricelimit {
constexpr int NONE = INT_MIN;  // keine Grenze; 0 und negative Preise sind gültige Grenzen
constexpr int MIN_MILLI = -1000, MAX_MILLI = 99999;  // Eingabebereich des Displays

struct Limit {
  bool supported;
  bool set;
  double value;  // in der Hauptwährung je kWh, z. B. 0,19 €
  Limit(bool supported = false, bool set = false, double value = 0) : supported(supported), set(set), value(value) {}
};

inline bool same(const Limit& a, const Limit& b) {
  return a.supported == b.supported && a.set == b.set && (!a.set || a.value == b.value);
}

inline int toMilli(const Limit& limit) { return limit.set ? static_cast<int>(std::lround(limit.value * 1000)) : NONE; }

// Mit Toleranz, weil ArduinoJson 0.19 nur als float ablegt
inline bool confirmed(const Limit& readback, int target) {
  if (!readback.supported) return false;
  if (target == NONE || !readback.set) return target == NONE && !readback.set;
  return std::fabs(readback.value * 1000 - target) < 0.05;
}

// Schritte der Tasten: 10 / 1 / 0,1 ct, bei Währungen ohne Untereinheit 1 / 0,1 / 0,01
inline int step(int index, bool subunit) {
  constexpr int STEPS[] = {100, 10, 1};
  return (index < 3 ? -1 : 1) * STEPS[index % 3] * (subunit ? 1 : 10);
}

inline int add(int draft, int step) {
  const int value = (draft == NONE ? 0 : draft) + step;
  return value < MIN_MILLI ? MIN_MILLI : value > MAX_MILLI ? MAX_MILLI : value;
}

// Nur schreiben, wenn evcc noch den Wert hat, den das Display gezeigt hat. Ohne Grenze ist der Pfad mit
// DELETE aufzurufen, sonst mit POST.
inline bool prepareWrite(char* path, size_t len, const Limit& fresh, const Limit& before, int target) {
  if (!fresh.supported || !same(fresh, before) || confirmed(fresh, target)) return false;
  if (target != NONE && (target < MIN_MILLI || target > MAX_MILLI)) return false;
  const int n = target == NONE ? snprintf(path, len, "/smartcostlimit")
                               : snprintf(path, len, "/smartcostlimit/%.3f", target / 1000.0);
  return n > 0 && static_cast<size_t>(n) < len;
}
}  // namespace pricelimit
