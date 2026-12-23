#pragma once

#include <ArduinoJson.h>
#include <cstring>

#include "charge_hints.h"
#include "charge_plan.h"

namespace chargeplan {
// Der einmalige Plan, den das Display ändern darf. Wie in evcc: Prozent nur bei einem Fahrzeug mit bekannter
// Akkugröße, dessen Ladestand evcc kennt.
inline Plan parse(JsonObjectConst root, JsonObjectConst lp) {
  const char* mode = lp["mode"] | "";
  if (!(lp["connected"] | false) || (lp["chargerFeatureHeating"] | false) || !mode[0] || !strcmp(mode, "off")) return {};
  const char* name = lp["vehicleName"] | "";
  if (name[0]) {
    JsonObjectConst vehicle;
    for (JsonObjectConst v : root["veh"].as<JsonArrayConst>())
      if (!strcmp(v["n"] | "", name)) vehicle = v;
    if (vehicle.isNull()) return {};
    if ((vehicle["c"] | 0.0f) > 0 && (!(vehicle["o"] | false) || (lp["vehicleSoc"] | 0.0f) > 0))
      return {true, true, hints::parseTime(vehicle["pt"] | ""), vehicle["ps"] | 0.0f};
  }
  if (!lp["planEnergy"].is<float>()) return {};
  return {true, false, hints::parseTime(lp["planTime"] | ""), lp["planEnergy"] | 0.0f};
}

// Der Plan, nach dem evcc als Nächstes lädt – auch ein wiederkehrender
inline Plan parseNext(JsonObjectConst lp) {
  const int64_t time = hints::parseTime(lp["effectivePlanTime"] | "");
  const float soc = lp["effectivePlanSoc"] | 0.0f;
  return {true, soc > 0, time, soc > 0 ? soc : lp["planEnergy"] | 0.0f};
}
}  // namespace chargeplan
