#pragma once

#include <cstddef>
#include <cstdint>

namespace circuit {
constexpr size_t MAX_CIRCUITS = 8;
constexpr size_t CIRCUIT_TEXT_LEN = 32;

struct State {
  char name[CIRCUIT_TEXT_LEN] = "";
  char title[CIRCUIT_TEXT_LEN] = "";
  int8_t parentIndex = -1;
  float power = 0;
  float current = 0;
  float maxPower = 0;
  float maxCurrent = 0;
  bool hasPower = false;
  bool hasCurrent = false;
  bool hasMaxPower = false;
  bool hasMaxCurrent = false;
};

struct List {
  bool available = false;
  uint32_t updatedMs = 0;
  size_t count = 0;
  size_t total = 0;
  State values[MAX_CIRCUITS];
};

enum class LoadState { Unavailable, Normal, Warning, Exceeded };

inline LoadState loadState(float ratio) {
  if (!(ratio >= 0)) return LoadState::Unavailable;
  if (ratio > 1.0f) return LoadState::Exceeded;
  return ratio >= 0.95f ? LoadState::Warning : LoadState::Normal;
}

struct OrderedCircuit {
  size_t index;
  uint8_t depth;
};

class Order {
 public:
  explicit Order(const List& list) : list_(list) {
    for (size_t i = 0; i < list_.count; ++i) {
      if (!hasParent(i)) append(i, 0);
    }
    for (size_t i = 0; i < list_.count; ++i) append(i, 0);
  }

  size_t count() const { return count_; }
  OrderedCircuit at(size_t index) const { return entries_[index]; }

 private:
  bool hasParent(size_t index) const {
    const int parent = list_.values[index].parentIndex;
    return parent >= 0 && static_cast<size_t>(parent) < list_.count;
  }

  void append(size_t index, uint8_t depth) {
    if (visited_[index]) return;
    visited_[index] = true;
    entries_[count_++] = {index, depth};
    for (size_t i = 0; i < list_.count; ++i)
      if (list_.values[i].parentIndex == static_cast<int>(index)) append(i, depth + 1);
  }

  const List& list_;
  OrderedCircuit entries_[MAX_CIRCUITS]{};
  bool visited_[MAX_CIRCUITS]{};
  size_t count_ = 0;
};
}  // namespace circuit
