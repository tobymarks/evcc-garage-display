#pragma once

#include <stdint.h>
#include "config.h"

// 0 folgt dem ersten Listen-Eintrag, 1…99 sind Ladepunktnummern.
constexpr uint8_t START_SOLAR = 100;
constexpr uint8_t SOLAR_LAST = MAX_LOADPOINTS;
constexpr int MAX_DISPLAY_PAGES = MAX_LOADPOINTS + 3;

enum class SolarView : uint8_t { None, Primary, Secondary };
// Wechsel zwischen den beiden Solarseiten; die Nummern stehen in den Einstellungen
enum class SolarSwitch : uint8_t { Manual, Production, Every15, Every30, Every60, Count };

struct SolarLayout {
  uint8_t big, mid, tile[3];
};

struct SolarSettings {
  bool enabled = false;
  bool secondEnabled = false;
  SolarSwitch autoSwitch = SolarSwitch::Manual;
  uint8_t startPage = 0;
  uint8_t position = SOLAR_LAST;
  SolarLayout primary = {SOLAR_BIG_PV, SOLAR_MID_AUTO, {SOLAR_TILE_TODAY, SOLAR_TILE_REST, SOLAR_TILE_TOMORROW}};
  SolarLayout secondary = {SOLAR_BIG_HOME, SOLAR_MID_FLOW, {SOLAR_TILE_PV, SOLAR_TILE_GRID, SOLAR_TILE_BATTERY}};

  SolarView homeSolarView() const { return enabled && startPage == START_SOLAR ? SolarView::Primary : SolarView::None; }
  SolarSwitch switching() const { return enabled && secondEnabled ? autoSwitch : SolarSwitch::Manual; }
  bool setAutoSwitch(int value) {
    if (value < 0 || value >= static_cast<int>(SolarSwitch::Count)) return false;
    autoSwitch = static_cast<SolarSwitch>(value);
    return true;
  }
  SolarLayout& layout(SolarView view) { return view == SolarView::Secondary ? secondary : primary; }
  const SolarLayout& layout(SolarView view) const { return view == SolarView::Secondary ? secondary : primary; }
};

namespace solar_storage {
constexpr const char* PRIMARY[] = {"sbig", "smid", "st1", "st2", "st3"};
constexpr const char* SECONDARY[] = {"s2big", "s2mid", "s2t1", "s2t2", "s2t3"};

template <class Preferences>
void readLayout(Preferences& prefs, const char* const (&keys)[5], SolarLayout& layout, uint8_t missingBig) {
  const uint8_t big = prefs.getUChar(keys[0], missingBig);
  const uint8_t mid = prefs.getUChar(keys[1], layout.mid);
  if (big < SOLAR_BIG_COUNT) layout.big = big;
  if (mid < SOLAR_MID_COUNT) layout.mid = mid;
  for (int i = 0; i < 3; ++i) {
    const uint8_t tile = prefs.getUChar(keys[i + 2], layout.tile[i]);
    layout.tile[i] = tile < SOLAR_TILE_COUNT ? tile : uint8_t(SOLAR_TILE_NONE);
  }
}

template <class Preferences>
void writeLayout(Preferences& prefs, const char* const (&keys)[5], const SolarLayout& layout) {
  prefs.putUChar(keys[0], layout.big);
  prefs.putUChar(keys[1], layout.mid);
  for (int i = 0; i < 3; ++i) prefs.putUChar(keys[i + 2], layout.tile[i]);
}
}  // namespace solar_storage

template <class Preferences>
SolarSettings readSolarSettings(Preferences& prefs) {
  SolarSettings out;
  out.enabled = prefs.getBool("solar", false);
  out.secondEnabled = prefs.getBool("solar2", false);
  out.setAutoSwitch(prefs.getUChar("solarauto", 0));
  const bool first = prefs.getBool("solar1st", false);
  out.startPage = prefs.getUChar("startpage", first ? START_SOLAR : 0);
  out.position = prefs.getUChar("solarpos", first ? 0 : SOLAR_LAST);
  const bool surplus = prefs.getBool("solarsur", false);
  solar_storage::readLayout(prefs, solar_storage::PRIMARY, out.primary, surplus ? SOLAR_BIG_SURPLUS : SOLAR_BIG_PV);
  solar_storage::readLayout(prefs, solar_storage::SECONDARY, out.secondary, out.secondary.big);
  return out;
}

template <class Preferences>
void writeSolarSettings(Preferences& prefs, const SolarSettings& settings) {
  prefs.putBool("solar", settings.enabled);
  prefs.putBool("solar2", settings.secondEnabled);
  prefs.putUChar("solarauto", static_cast<uint8_t>(settings.autoSwitch));
  prefs.putUChar("startpage", settings.startPage);
  prefs.putUChar("solarpos", settings.position);
  // Alte Firmware kann nach einem Rollback weiterhin die erste Solarseite lesen.
  prefs.putBool("solar1st", settings.startPage == START_SOLAR);
  prefs.putBool("solarsur", settings.primary.big == SOLAR_BIG_SURPLUS);
  solar_storage::writeLayout(prefs, solar_storage::PRIMARY, settings.primary);
  solar_storage::writeLayout(prefs, solar_storage::SECONDARY, settings.secondary);
}

struct DisplayPage {
  int loadpoint;
  SolarView solar;
  bool overview;
  bool loadManagement;
};

// Die zweite Solarseite steht direkt hinter der ersten, Lastmanagement dahinter, die Übersicht am Ende.
class PageOrder {
 public:
  PageOrder(int loadpoints, int position, bool primary, bool secondary, bool overview = false,
            bool loadManagement = false)
      : loadpoints_(loadpoints), position_(position < loadpoints ? position : loadpoints),
        solarCount_(primary ? 1 + secondary : 0), overview_(overview && loadpoints == 2),
        loadManagement_(loadManagement) {}

  bool hasOverview() const { return overview_; }
  int count() const { return loadpoints_ + solarCount_ + loadManagement_ + overview_; }
  int solarPosition() const { return position_; }
  bool contains(SolarView view) const { return static_cast<int>(view) <= solarCount_; }
  bool containsLoadManagement() const { return loadManagement_; }
  int index(int loadpoint, SolarView view, bool overview = false, bool loadManagement = false) const {
    if (overview && overview_) return count() - 1;
    if (loadManagement && loadManagement_) return loadManagementPosition();
    if (view != SolarView::None) return position_ + static_cast<int>(view) - 1;
    int index = loadpoint + (loadpoint >= position_ ? solarCount_ : 0);
    if (loadManagement_ && index >= loadManagementPosition()) index++;
    return index;
  }
  bool swipe(int loadpoint, SolarView view, int delta, DisplayPage& next, bool overview = false,
             bool loadManagement = false) const {
    if (!contains(view) || (overview && !overview_) || (loadManagement && !loadManagement_)) return false;
    const int target = index(loadpoint, view, overview, loadManagement) + delta;
    if (target < 0 || target >= count()) return false;
    next = at(target);
    return true;
  }
  DisplayPage at(int index) const {
    if (overview_ && index == count() - 1) return {0, SolarView::None, true, false};
    if (index < position_) return {index, SolarView::None, false, false};
    if (index < position_ + solarCount_)
      return {0, static_cast<SolarView>(index - position_ + 1), false, false};
    if (loadManagement_ && index == loadManagementPosition()) return {0, SolarView::None, false, true};
    const int afterManagement = loadManagement_ && index > loadManagementPosition() ? 1 : 0;
    return {index - solarCount_ - afterManagement, SolarView::None, false, false};
  }

 private:
  int loadManagementPosition() const { return solarCount_ ? position_ + solarCount_ : loadpoints_; }
  int loadpoints_, position_, solarCount_;
  bool overview_, loadManagement_;
};
