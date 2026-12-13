#pragma once

#include <stddef.h>
#include <stdint.h>
#include "config.h"

namespace backlight {
class Brightness {
 public:
  // In /backlight gilt pct allein; Taktung und Speichern sind eigene Befehle.
  bool setPercent(int argCount, const char* text, size_t length) {
    if (argCount != 1 || length == 0) return false;
    int pct = 0;
    for (size_t i = 0; i < length; ++i) {
      if (text[i] < '0' || text[i] > '9') return false;
      pct = pct * 10 + (text[i] - '0');
      if (pct > 100) return false;
    }
    if (pct < MIN_BRIGHTNESS_PCT) return false;
    overridePct_ = pct;
    return true;
  }

  uint8_t percent(uint8_t saved) const { return overridePct_ ? overridePct_ : saved; }
  uint8_t target(bool on, uint8_t saved) const { return on ? uint16_t(percent(saved)) * 255 / 100 : 0; }

 private:
  uint8_t overridePct_ = 0;  // 0 = Einstellung verwenden; der Wert lebt nur im RAM.
};
}  // namespace backlight
