#pragma once

#include <stdint.h>

namespace phases {
struct Selection {
  int configured;  // 0 = Auto; -1 = nicht verfügbar
  explicit Selection(int value = -1) : configured(value) {}
};

inline bool valid(int value) { return value == 0 || value == 1 || value == 3; }
inline bool matches(Selection state, int value) { return valid(value) && state.configured == value; }
inline bool canChange(Selection state, int before, int target) {
  return matches(state, before) && valid(target) && before != target;
}
inline bool afterPost(uint32_t polledMs, uint32_t doneMs) { return static_cast<int32_t>(polledMs - doneMs) > 0; }
}  // namespace phases
