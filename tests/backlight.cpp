// Host test: c++ -std=c++11 -Wall -Wextra -Werror -Isrc tests/backlight.cpp -o "$TMPDIR/backlight" && "$TMPDIR/backlight"
#include <cassert>
#include <cstring>
#include <initializer_list>
#include "backlight.h"
#include "screen_schedule.h"

static void changesTargetWithoutChangingSavedBrightness() {
  const uint8_t saved = 80;
  backlight::Brightness brightness;
  assert(brightness.target(true, saved) == 204);
  assert(brightness.setPercent(1, "10", 2));
  assert(brightness.percent(saved) == 10);
  assert(brightness.target(true, saved) == 25);
  assert(brightness.setPercent(1, "100", 3));
  assert(brightness.target(true, saved) == 255);
  assert(backlight::Brightness{}.target(true, saved) == 204);  // New boot, same saved setting.
}

static void rejectsInvalidOrMixedArgumentsWithoutChangingTarget() {
  backlight::Brightness brightness;
  assert(brightness.setPercent(1, "37", 2));
  for (const char* invalid : {"", "0", "9", "101", "-10", "+10", "10.0", "1e2", " 10", "10 ",
                              "10%", "10foo", "99999999999999999999999999"})
    assert(!brightness.setPercent(1, invalid, std::strlen(invalid)));
  assert(!brightness.setPercent(1, "10\0x", 4));
  assert(!brightness.setPercent(2, "10", 2));  // hz, save, another pct, or another argument.
  assert(brightness.percent(80) == 37);
}

static void brightnessDoesNotWakeOrExtendWake() {
  using screen::Mode;
  backlight::Brightness brightness;
  screen::Power power;
  const auto target = [&](Mode mode, uint32_t now, uint32_t activity, bool deliberateWake) {
    return brightness.target(power.keepOn(mode, now, activity, 1, false, deliberateWake), 80);
  };

  assert(brightness.setPercent(1, "30", 2));
  assert(target(Mode::Legacy, 60000, 0, false) == 0);  // Idle timeout.
  assert(target(Mode::Outside, 61000, 0, false) == 0);
  assert(target(Mode::Inside, 62000, 0, false) == 76);  // Schedule opens normally.
  power.sleep(0);
  assert(brightness.setPercent(1, "40", 2));
  assert(target(Mode::Legacy, 63000, 0, false) == 0);
  assert(target(Mode::Inside, 64000, 0, false) == 0);
  assert(power.isForcedAsleep());
  assert(target(Mode::Outside, 65000, 65000, true) == 102);  // Explicit wake.
  assert(brightness.setPercent(1, "50", 2));
  assert(target(Mode::Outside, 124999, 65000, false) == 127);
  assert(target(Mode::Outside, 125000, 65000, false) == 0);
}

int main() {
  changesTargetWithoutChangingSavedBrightness();
  rejectsInvalidOrMixedArgumentsWithoutChangingTarget();
  brightnessDoesNotWakeOrExtendWake();
}
