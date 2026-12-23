#pragma once

#include <stdint.h>

#include "solar_views.h"

// Automatischer Wechsel zwischen den beiden Solarseiten (#79)
class SolarAuto {
 public:
  // Zwei Schwellen und Wartezeiten, damit die Seite bei Wolken und in der Dämmerung nicht hin und her springt
  static constexpr float PRODUCING_W = 100;
  static constexpr float IDLE_W = 50;
  static constexpr uint32_t PRODUCING_AFTER_MS = 2 * 60000UL;
  static constexpr uint32_t IDLE_AFTER_MS = 10 * 60000UL;
  static constexpr uint32_t PAUSE_MS = 60000;  // so lange bleibt eine von Hand gewählte Seite stehen

  // Mit jedem Durchlauf; valid = aktueller Wert aus evcc. Ohne ihn bleibt es bei der letzten Entscheidung.
  void observe(bool valid, float pvPower, uint32_t now) {
    if (!valid || pvPower < 0) {
      changing_ = false;
      return;
    }
    if (!known_) {
      known_ = true;
      producing_ = pvPower >= PRODUCING_W;
      return;
    }
    const bool other = producing_ ? pvPower < IDLE_W : pvPower >= PRODUCING_W;
    if (!other) {
      changing_ = false;
    } else if (!changing_) {
      changing_ = true;
      changingSince_ = now;
    } else if (now - changingSince_ >= (producing_ ? IDLE_AFTER_MS : PRODUCING_AFTER_MS)) {
      producing_ = !producing_;
      changing_ = false;
    }
  }

  void swiped(uint32_t now) {
    paused_ = true;
    pausedSince_ = now;
  }

  // Solarseite, mit der das Display startet und zu der es zurückkehrt
  SolarView home(SolarSwitch mode) const {
    return mode == SolarSwitch::Production && known_ && !producing_ ? SolarView::Secondary : SolarView::Primary;
  }

  // Liefert die Seite, die zu sehen sein soll. Andere Seiten (None) bleiben unberührt.
  SolarView next(SolarSwitch mode, SolarView shown, bool screenOn, uint32_t now) {
    if (shown != shown_ || !screenOn) {
      shown_ = shown;
      shownSince_ = now;
    }
    if (paused_ && now - pausedSince_ >= PAUSE_MS) paused_ = false;
    if (shown == SolarView::None || mode == SolarSwitch::Manual || paused_) return shown;
    if (mode == SolarSwitch::Production) return known_ ? home(mode) : shown;
    if (now - shownSince_ < interval(mode)) return shown;
    return shown == SolarView::Primary ? SolarView::Secondary : SolarView::Primary;
  }

  static constexpr uint32_t interval(SolarSwitch mode) {
    return mode == SolarSwitch::Every15 ? 15000 : mode == SolarSwitch::Every30 ? 30000 : 60000;
  }

 private:
  bool known_ = false, producing_ = false, changing_ = false, paused_ = false;
  uint32_t changingSince_ = 0, pausedSince_ = 0, shownSince_ = 0;
  SolarView shown_ = SolarView::None;
};
