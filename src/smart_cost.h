#pragma once

#include <ArduinoJson.h>
#include <cstring>

// Preis- und CO2-Grenze teilen sich in evcc denselben Wert (smartCostLimit) und dieselben Bedingungen
namespace smartcost {
// Ob evcc die Grenze an diesem Ladepunkt gerade beachtet: nur dann bietet das Display sie an
inline bool editable(JsonObjectConst root, JsonObjectConst lp) {
  if (!root["smartCostAvailable"].is<bool>() || !root["smartCostAvailable"].as<bool>() ||
      strcmp(lp["mode"] | "", "smart") || strcmp(lp["alwaysCharge"] | "", "off") ||
      (lp["chargerFeatureHeating"] | false))
    return false;

  const auto optimizer = lp["optimizerControlled"];
  if (!optimizer.isUnbound()) return optimizer.is<bool>() && !optimizer.as<bool>();
  // Die offiziellen Releases 0.316.0–0.317.3 haben noch keinen Ladepunkt-Optimierer.
  const char* version = root["ver"] | "";
  constexpr const char* legacy[] = {"0.316.0", "0.316.1", "0.316.2", "0.317.0", "0.317.1", "0.317.2", "0.317.3"};
  for (const char* release : legacy)
    if (!strcmp(version, release)) return true;
  return false;
}
}  // namespace smartcost
