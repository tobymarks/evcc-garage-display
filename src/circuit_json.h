#pragma once

#include <ArduinoJson.h>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "circuit_capacity.h"

namespace circuit {
inline void parseCircuits(JsonObjectConst root, List& out) {
  out = List();
  JsonArrayConst circuits = root["circuits"].as<JsonArrayConst>();
  if (circuits.isNull()) return;

  out.available = true;
  out.total = circuits.size();
  for (JsonObjectConst value : circuits) {
    if (out.count >= MAX_CIRCUITS) break;
    State& state = out.values[out.count];
    const char* name = value["n"] | "";
    std::snprintf(state.name, sizeof(state.name), "%s", name);
    std::snprintf(state.title, sizeof(state.title), "%s", value["t"] | name);
    state.hasPower = value["p"].is<float>();
    state.power = value["p"] | 0.0f;
    state.hasPower = state.hasPower && std::isfinite(state.power);
    state.hasCurrent = value["a"].is<float>();
    state.current = value["a"] | 0.0f;
    state.hasCurrent = state.hasCurrent && std::isfinite(state.current);
    state.hasMaxPower = value["mp"].is<float>();
    state.maxPower = value["mp"] | 0.0f;
    state.hasMaxPower = state.hasMaxPower && std::isfinite(state.maxPower);
    state.hasMaxCurrent = value["ma"].is<float>();
    state.maxCurrent = value["ma"] | 0.0f;
    state.hasMaxCurrent = state.hasMaxCurrent && std::isfinite(state.maxCurrent);
    // evcc omits a zero current, and its own circuit display treats that omission as zero.
    if (value["a"].isNull() && value["ap"].is<bool>() && !value["ap"].as<bool>() &&
        state.hasMaxCurrent && state.maxCurrent > 0) {
      state.current = 0;
      state.hasCurrent = true;
    }
    out.count++;
  }
  for (size_t i = 0; i < out.count; ++i) {
    const char* parent = circuits[i]["pr"] | "";
    if (!*parent) continue;
    for (size_t j = 0; j < out.count; ++j) {
      const char* name = circuits[j]["n"] | "";
      if (*name && !std::strcmp(parent, name)) {
        out.values[i].parentIndex = static_cast<int8_t>(j);
        break;
      }
    }
  }
}
}  // namespace circuit
