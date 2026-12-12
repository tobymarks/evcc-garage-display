#pragma once

#include <ArduinoJson.h>
#include <stdio.h>

#include "phase_selection.h"

namespace phases {
inline Selection parse(JsonObjectConst lp) {
  const auto capable = lp["chargerPhases1p3p"];
  const auto single = lp["chargerSinglePhase"];
  const auto configured = lp["phasesConfigured"];
  if (!capable.is<bool>() || !capable.as<bool>() ||
      (!single.isNull() && (!single.is<bool>() || single.as<bool>())) || !configured.is<int>())
    return Selection{};
  const int value = configured.as<int>();
  return valid(value) ? Selection{value} : Selection{};
}

inline bool prepareWrite(char* path, size_t len, Selection state, int before, int target) {
  if (!canChange(state, before, target)) return false;
  const int written = snprintf(path, len, "/phases/%d", target);
  return written > 0 && static_cast<size_t>(written) < len;
}
}  // namespace phases
