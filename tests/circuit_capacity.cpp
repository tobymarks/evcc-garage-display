#include "circuit_capacity.h"

#include <cassert>
#include <cstring>
#include <limits>

static void set(circuit::List& list, size_t index, const char* name, const char* parent) {
  std::strcpy(list.values[index].name, name);
  std::strcpy(list.values[index].parent, parent);
}

int main() {
  assert(circuit::loadState(-1) == circuit::LoadState::Unavailable);
  assert(circuit::loadState(std::numeric_limits<float>::quiet_NaN()) == circuit::LoadState::Unavailable);
  assert(circuit::loadState(0) == circuit::LoadState::Normal);
  assert(circuit::loadState(0.949f) == circuit::LoadState::Normal);
  assert(circuit::loadState(0.95f) == circuit::LoadState::Warning);
  assert(circuit::loadState(1.0f) == circuit::LoadState::Warning);
  assert(circuit::loadState(1.001f) == circuit::LoadState::Exceeded);

  circuit::List list;
  list.count = 6;
  set(list, 0, "wallbox", "garage");
  set(list, 1, "garage", "house");
  set(list, 2, "other", "");
  set(list, 3, "house", "");
  set(list, 4, "garden", "house");
  set(list, 5, "orphan", "missing");
  circuit::Order order(list);
  assert(order.count() == 6);
  const size_t expected[] = {2, 3, 1, 0, 4, 5};
  const uint8_t depths[] = {0, 0, 1, 2, 1, 0};
  for (size_t i = 0; i < 6; ++i) {
    assert(order.at(i).index == expected[i]);
    assert(order.at(i).depth == depths[i]);
  }

  circuit::List cyclic;
  cyclic.count = 3;
  set(cyclic, 0, "a", "b");
  set(cyclic, 1, "b", "a");
  set(cyclic, 2, "self", "self");
  circuit::Order cycleOrder(cyclic);
  assert(cycleOrder.count() == 3);
  assert(cycleOrder.at(0).index == 0 && cycleOrder.at(0).depth == 0);
  assert(cycleOrder.at(1).index == 1 && cycleOrder.at(1).depth == 1);
  assert(cycleOrder.at(2).index == 2 && cycleOrder.at(2).depth == 0);
}
