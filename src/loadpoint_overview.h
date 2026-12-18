#pragma once

#include <cmath>
#include <cstring>
#include "config.h"
#include "evcc_client.h"

namespace overview {
constexpr int ROWS = 2;
constexpr char SETTINGS_KEY[] = "lpoverview";

template <class Preferences>
bool readEnabled(Preferences& prefs) { return prefs.getBool(SETTINGS_KEY, false); }

template <class Preferences>
void writeEnabled(Preferences& prefs, bool enabled) { prefs.putBool(SETTINGS_KEY, enabled); }

// Keep the detail view's defaults; the overview additionally needs to know what evcc actually sent.
template <class Object>
void readReportedState(const Object& lp, EvccState& s) {
  const auto power = lp["chargePower"];
  const auto charging = lp["charging"];
  const auto connected = lp["connected"];
  s.chargePower = power | 0.0f;
  s.charging = charging | false;
  s.connected = connected | false;
  s.hasChargePower = power.template is<float>() && std::isfinite(s.chargePower);
  s.hasCharging = charging.template is<bool>();
  s.hasConnected = connected.template is<bool>();
}

enum class Status { Missing, Stale, Unknown, Off, Disconnected, Connected, Charging, Heating };
struct Row {
  char title[sizeof(EvccState::title)] = "";
  unsigned number = 0;
  Status status = Status::Missing;
  bool hasPower = false;
  float watts = 0;
};

inline bool stale(const EvccState& s, bool wifi, uint32_t now) {
  return s.valid && (!wifi || now - s.updatedMs > STALE_AFTER_MS);
}

inline Row row(const EvccState& s, unsigned number, bool wifi, uint32_t now) {
  Row out;
  out.number = number;
  if (!s.valid) return out;
  std::memcpy(out.title, s.title, sizeof(out.title));
  if (stale(s, wifi, now)) {
    out.status = Status::Stale;
    return out;
  }
  out.hasPower = s.hasChargePower;
  out.watts = s.chargePower;
  if (s.hasCharging && s.charging) out.status = s.heating ? Status::Heating : Status::Charging;
  else if (s.mode == ChargeMode::Off) out.status = Status::Off;
  else if (s.hasConnected && !s.connected) out.status = Status::Disconnected;
  else if (s.hasConnected && s.hasCharging) out.status = Status::Connected;
  else out.status = Status::Unknown;
  return out;
}
}  // namespace overview
