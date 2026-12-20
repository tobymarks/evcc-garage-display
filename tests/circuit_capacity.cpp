#include "circuit_capacity.h"

#include <cassert>
#include <cmath>
#include <limits>

int main() {
  float remaining = -1;
  assert(circuit::remainingPower(4200, 11000, remaining));
  assert(std::fabs(remaining - 6800) < 0.01f);
  assert(circuit::remainingPower(12000, 11000, remaining) && remaining == 0);
  assert(!circuit::remainingPower(1000, 0, remaining));
  assert(!circuit::remainingPower(std::numeric_limits<float>::quiet_NaN(), 1000, remaining));

  assert(circuit::remainingCurrent(8, 16, remaining));
  assert(std::fabs(remaining - 8) < 0.01f);
  assert(circuit::remainingCurrent(20, 16, remaining) && remaining == 0);
  assert(!circuit::remainingCurrent(8, 0, remaining));
  assert(!circuit::remainingCurrent(8, std::numeric_limits<float>::infinity(), remaining));
}
