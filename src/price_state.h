#pragma once

#include "price_limit.h"
#include "smart_cost.h"

namespace pricelimit {
inline Limit parse(JsonObjectConst root, JsonObjectConst lp) {
  // pricestatic, pricedynamic oder priceforecast
  if (strncmp(root["smartCostType"] | "", "price", 5) || !smartcost::editable(root, lp)) return {};
  const auto value = lp["smartCostLimit"];
  if (value.isUnbound()) return {};  // fehlt ≠ explizit null
  if (value.isNull()) return {true};
  if (!value.is<double>()) return {};
  const double limit = value.as<double>();
  // Mit Spielraum: 99.999 kommt als float knapp darüber an
  if (!std::isfinite(limit) || limit * 1000 < MIN_MILLI - 0.5 || limit * 1000 > MAX_MILLI + 0.5) return {};
  return {true, true, limit};
}
}  // namespace pricelimit
