#pragma once

#include <atomic>
#include <cstdint>

namespace eth2ro {
// Single event-task writer, independent readers on both cores. Publish carrier,
// DHCP readiness and generation together so a missed down/up still invalidates data.
class Link {
 public:
  uint32_t snapshot() const { return state.load(); }
  static bool ready(uint32_t token) { return (token & flags) == flags; }
  bool accepts(uint32_t token) const { return ready(token) && snapshot() == token; }

  void carrier(bool up) {
    const uint32_t old = snapshot();
    if (!up || !(old & carrierBit)) publish(old, up ? carrierBit : 0);
  }
  void address(bool valid) {
    const uint32_t old = snapshot();
    if (old & carrierBit) publish(old, valid ? flags : carrierBit);
  }

 private:
  static constexpr uint32_t carrierBit = 1, flags = 3;
  std::atomic<uint32_t> state{0};
  void publish(uint32_t old, uint32_t bits) {
    if ((old & flags) != bits) state.store(((old + 4) & ~flags) | bits);
  }
};
}  // namespace eth2ro
