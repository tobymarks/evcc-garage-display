#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include "solar_views.h"

struct Preferences {
  std::map<std::string, unsigned> data;
  bool getBool(const char* key, bool fallback) const { return getUChar(key, fallback); }
  uint8_t getUChar(const char* key, uint8_t fallback) const {
    const auto it = data.find(key);
    return it == data.end() ? fallback : it->second;
  }
  void putBool(const char* key, bool value) { putUChar(key, value); }
  void putUChar(const char* key, uint8_t value) { data[key] = value; }
};

static void testNavigation(int count, int pos, bool primary, bool secondary, bool wantOverview, bool loadManagement) {
  const PageOrder order(count, pos, primary, secondary, wantOverview, loadManagement);
  const bool overview = wantOverview && count == 2;
  const int solarCount = primary ? 1 + secondary : 0;
  const int insert = solarCount && pos < count ? pos : count;
  const int managementPosition = insert + solarCount;
  assert(order.count() == count + solarCount + loadManagement + overview);
  assert(order.count() <= MAX_DISPLAY_PAGES);
  assert(order.contains(SolarView::Primary) == primary);
  assert(order.contains(SolarView::Secondary) == (primary && secondary));
  assert(order.containsLoadManagement() == loadManagement && order.hasOverview() == overview);
  for (int i = 0; i < order.count(); ++i) {
    const auto page = order.at(i);
    assert(order.index(page.loadpoint, page.solar, page.overview, page.loadManagement) == i);
    for (int direction : {-1, 1}) {
      DisplayPage next{};
      const bool moved =
          order.swipe(page.loadpoint, page.solar, direction, next, page.overview, page.loadManagement);
      assert(moved == (i + direction >= 0 && i + direction < order.count()));
      if (moved) assert(order.index(next.loadpoint, next.solar, next.overview, next.loadManagement) == i + direction);
    }
    assert(page.overview == (overview && i == order.count() - 1));
    assert(page.loadManagement == (loadManagement && i == managementPosition));
    if (page.overview || page.loadManagement) {
      assert(page.solar == SolarView::None);
    } else if (i >= insert && i < insert + solarCount) {
      assert(page.solar == static_cast<SolarView>(i - insert + 1));
    } else {
      assert(page.solar == SolarView::None);
      assert(page.loadpoint == i - (i < insert ? 0 : solarCount + loadManagement));
    }
  }
}

static void testNavigation() {
  for (int count = 1; count <= MAX_LOADPOINTS; ++count)
    for (int pos = 0; pos <= MAX_LOADPOINTS; ++pos)
      for (int options = 0; options < 16; ++options)
        testNavigation(count, pos, options & 1, options & 2, options & 4, options & 8);
}

static void testPersistence() {
  Preferences prefs;
  auto old = readSolarSettings(prefs);
  assert(!old.enabled && !old.secondEnabled && old.startPage == 0 && old.position == MAX_LOADPOINTS);
  prefs.data = {{"solar", 1}, {"solarsur", 1}, {"solar1st", 1}, {"st1", SOLAR_TILE_GRID}};
  old = readSolarSettings(prefs);
  assert(old.enabled && !old.secondEnabled && old.startPage == START_SOLAR && old.position == 0);
  assert(old.homeSolarView() == SolarView::Primary);
  assert(old.autoSwitch == SolarSwitch::Manual);
  assert(!old.setAutoSwitch(-1) && !old.setAutoSwitch(5) && old.setAutoSwitch(4));
  assert(old.autoSwitch == SolarSwitch::Every60 && old.switching() == SolarSwitch::Manual);  // ohne zweite Seite
  old.secondEnabled = true;
  assert(old.switching() == SolarSwitch::Every60);
  assert(old.homeSolarView() == SolarView::Primary);
  old.enabled = false;
  assert(old.homeSolarView() == SolarView::None);
  assert(old.primary.big == SOLAR_BIG_SURPLUS && old.primary.mid == SOLAR_MID_AUTO);
  assert(old.primary.tile[0] == SOLAR_TILE_GRID && old.primary.tile[1] == SOLAR_TILE_REST);
  assert(old.secondary.big == SOLAR_BIG_HOME && old.secondary.mid == SOLAR_MID_FLOW);
  prefs.data["startpage"] = 42;
  prefs.data["solarpos"] = 2;
  prefs.data["sbig"] = SOLAR_BIG_BATTERY;
  prefs.data["smid"] = SOLAR_MID_PLANTS;
  prefs.data["st3"] = SOLAR_TILE_BATTERY_POWER;
  prefs.data["pvpeaks1"] = 17;  // independently stored plant settings must not be overwritten
  auto settings = readSolarSettings(prefs);
  assert(settings.startPage == 42 && settings.position == 2);
  assert(settings.homeSolarView() == SolarView::None);
  assert(settings.primary.big == SOLAR_BIG_BATTERY && settings.primary.mid == SOLAR_MID_PLANTS);
  assert(settings.primary.tile[2] == SOLAR_TILE_BATTERY_POWER);
  settings.secondEnabled = true;
  settings.autoSwitch = SolarSwitch::Production;
  settings.layout(SolarView::Secondary) = {SOLAR_BIG_GRID, SOLAR_MID_CHART,
      {SOLAR_TILE_NONE, SOLAR_TILE_HOME, SOLAR_TILE_PV}};
  writeSolarSettings(prefs, settings);
  auto boot = readSolarSettings(prefs);
  assert(boot.autoSwitch == SolarSwitch::Production);
  assert(boot.enabled && boot.secondEnabled && boot.startPage == 42 && boot.position == 2);
  assert(boot.primary.big == SOLAR_BIG_BATTERY && boot.primary.mid == SOLAR_MID_PLANTS);
  assert(!std::memcmp(boot.primary.tile, settings.primary.tile, 3));
  assert(boot.secondary.big == SOLAR_BIG_GRID && boot.secondary.mid == SOLAR_MID_CHART);
  assert(!std::memcmp(boot.secondary.tile, settings.secondary.tile, 3));
  assert(prefs.data.at("pvpeaks1") == 17);
  boot.enabled = false;
  boot.secondEnabled = false;
  writeSolarSettings(prefs, boot);
  boot = readSolarSettings(prefs);
  assert(!boot.enabled && !boot.secondEnabled && boot.secondary.big == SOLAR_BIG_GRID);
  boot.primary.tile[1] = SOLAR_TILE_PRICE;
  writeSolarSettings(prefs, boot);
  assert(prefs.data.at("st2") == 11);  // gespeicherte Nummern dürfen sich nie verschieben
  assert(readSolarSettings(prefs).primary.tile[1] == SOLAR_TILE_PRICE);
  prefs.data["s2big"] = prefs.data["s2mid"] = prefs.data["s2t1"] = 255;
  boot = readSolarSettings(prefs);
  assert(boot.secondary.big == SOLAR_BIG_HOME && boot.secondary.mid == SOLAR_MID_FLOW);
  assert(boot.secondary.tile[0] == SOLAR_TILE_NONE);
}

static void testOverviewNavigation() {
  const PageOrder probe(2, 1, true, true, true);
  assert(probe.count() == 5);  // two detail pages, two solar pages and the optional overview
  for (int count = 1; count <= MAX_LOADPOINTS; ++count) {
    for (int pos = 0; pos <= MAX_LOADPOINTS; ++pos) {
      const PageOrder previous(count, pos, true, true);
      const PageOrder enabled(count, pos, true, true, true);
      assert(enabled.hasOverview() == (count == 2));
      assert(enabled.count() == previous.count() + (count == 2));
      for (int i = 0; i < previous.count(); ++i) {
        const auto page = enabled.at(i);
        assert(!page.overview);
        assert(page.loadpoint == previous.at(i).loadpoint && page.solar == previous.at(i).solar);
      }
      if (count != 2) continue;
      DisplayPage next{};
      auto last = enabled.at(previous.count() - 1);
      assert(enabled.swipe(last.loadpoint, last.solar, 1, next) && next.overview);
      assert(enabled.index(0, SolarView::None, true) == previous.count());
      assert(!enabled.swipe(0, SolarView::None, 1, next, true));
      assert(enabled.swipe(0, SolarView::None, -1, next, true) && !next.overview);
      assert(next.loadpoint == last.loadpoint && next.solar == last.solar);
    }
  }
}

int main() {
  testOverviewNavigation();
  testNavigation();
  testPersistence();
}
