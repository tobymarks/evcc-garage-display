#pragma once

#include <cmath>

#include "co2_limit.h"
#include "smart_cost.h"

namespace co2 {
inline Limit parse(JsonObjectConst root, JsonObjectConst lp) {
  if (strcmp(root["smartCostType"] | "", "co2") || !smartcost::editable(root, lp)) return {};
  const auto value = lp["smartCostLimit"];
  if (value.isUnbound()) return {};  // fehlt ≠ explizit null
  if (value.isNull()) return {true, UNSET};
  if (!value.is<double>()) return {};
  const double limit = value.as<double>();
  if (!std::isfinite(limit) || limit < 0 || limit > MAX_VALUE) return {};
  return {true, limit};
}
}  // namespace co2
