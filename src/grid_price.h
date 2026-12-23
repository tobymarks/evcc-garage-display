#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>

// Aktueller Netzstrompreis je kWh aus der Preisprognose von evcc (forecast.grid)
namespace gridprice {
// Der Eintrag, dessen Zeitraum gerade gilt, sonst null. tariffGrid eignet sich nicht: Fällt der Tarif
// aus, lässt evcc dort den letzten Preis stehen. Verglichen wird mit der Uhr von evcc.
constexpr const char* JQ = "(try ([.forecast.grid[]|select(.[0]<=now and .[1]>now)|.[2]][0]) catch null)";

struct Price {
  bool known = false;  // eigener Merker, denn 0 und negative Preise gibt es wirklich
  double value = 0;    // in der Hauptwährung je kWh, z. B. 0,263 €
  char currency[4] = "EUR";
};

template <class JsonObject>
Price parse(JsonObject root) {
  Price out;
  const char* currency = root["cur"] | "EUR";
  if (strlen(currency) == 3) strcpy(out.currency, currency);
  if (root["gp"].template is<float>()) {
    out.value = root["gp"].template as<double>();
    out.known = std::isfinite(out.value);
  }
  return out;
}

// Untereinheit wie in evcc (Faktor 100), soweit die Schrift sie darstellen kann; sonst nullptr
inline const char* subunit(const char* currency) {
  static const char* const UNITS[][2] = {
      {"EUR", "ct"}, {"CHF", "Rp."}, {"GBP", "p"},  {"USD", "c"},  {"CAD", "c"},   {"AUD", "c"}, {"NZD", "c"},
      {"ZAR", "c"},  {"BRL", "c"},   {"PLN", "gr"}, {"BGN", "st"}, {"SEK", "öre"}, {"ILS", "ag"}};
  for (const auto& unit : UNITS)
    if (!strcmp(unit[0], currency)) return unit[1];
  return nullptr;
}

// Von ausführlich bis kurz: "26,3 ct/kWh", "26,3 ct", "26 ct"
enum class Detail { PerKwh, Unit, Rounded };

inline void format(char* buf, size_t len, const Price& price, Detail detail, char decimal) {
  const char* sub = subunit(price.currency);
  const int digits = (sub ? 1 : 2) - (detail == Detail::Rounded);
  // Kaufmännisch gerundet wie in evcc: 26,25 wird 26,3, auch wenn ArduinoJson 0.2625 nur als float ablegt
  const double steps = digits == 2 ? 100 : digits == 1 ? 10 : 1;
  const double scaled = price.value * (sub ? 100 : 1) * steps;
  const double value = std::round(scaled + std::copysign(1e-3, scaled)) / steps;
  char num[24];
  snprintf(num, sizeof(num), "%.*f", digits, value);
  if (num[0] == '-' && !num[strspn(num, "-0.")]) memmove(num, num + 1, strlen(num));  // kein "-0,0"
  if (char* point = strchr(num, '.')) *point = decimal;
  snprintf(buf, len, "%s %s%s", num, sub ? sub : price.currency, detail == Detail::PerKwh ? "/kWh" : "");
}
}  // namespace gridprice
