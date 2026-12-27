#pragma once

#include <cstdint>

#include "config.h"

namespace updater {

class CheckSchedule {
 public:
  bool due(uint32_t now, bool daily) const {
    if (mode == Mode::Immediate) return true;
    const uint32_t delay = mode == Mode::Periodic
        ? (daily ? UPDATE_DAILY_CHECK_INTERVAL_MS : UPDATE_CHECK_INTERVAL_MS)
        : UPDATE_FIRST_CHECK_MS;
    return now - since >= delay;
  }

  void checkNow() { mode = Mode::Immediate; }
  void retrySoon(uint32_t now) { since = now; mode = Mode::Soon; }
  void afterAttempt(uint32_t now) { since = now; mode = Mode::Periodic; }

 private:
  enum class Mode : uint8_t { Soon, Immediate, Periodic };
  uint32_t since = 0;
  Mode mode = Mode::Soon;
};

} // namespace updater
