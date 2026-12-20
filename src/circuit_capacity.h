#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>

namespace circuit {
constexpr size_t MAX_CIRCUITS = 8;
constexpr size_t CIRCUIT_TEXT_LEN = 32;

struct State {
  char name[CIRCUIT_TEXT_LEN] = "";
  char title[CIRCUIT_TEXT_LEN] = "";
  float power = 0;
  float current = 0;
  float maxPower = 0;
  float maxCurrent = 0;
  bool hasCurrent = false;
  bool hasMaxPower = false;
  bool hasMaxCurrent = false;
};

struct List {
  bool available = false;
  size_t count = 0;
  size_t total = 0;
  State values[MAX_CIRCUITS];
};

inline bool remainingPower(float power, float maxPower, float& remaining) {
  if (!std::isfinite(power) || !std::isfinite(maxPower) || maxPower <= 0) return false;
  remaining = maxPower > power ? maxPower - power : 0;
  return true;
}

inline bool remainingCurrent(float current, float maxCurrent, float& remaining) {
  if (!std::isfinite(current) || !std::isfinite(maxCurrent) || maxCurrent <= 0) return false;
  remaining = maxCurrent > current ? maxCurrent - current : 0;
  return true;
}
}  // namespace circuit
