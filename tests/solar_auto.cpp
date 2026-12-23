#include <cassert>
#include <initializer_list>

#include "solar_auto.h"

constexpr float SolarAuto::PRODUCING_W, SolarAuto::IDLE_W;
constexpr uint32_t MIN = 60000;
using V = SolarView;
using M = SolarSwitch;

static void testProduction() {
  SolarAuto a;
  assert(a.next(M::Production, V::Secondary, true, 0) == V::Secondary);  // noch keine Werte: nichts tun
  assert(a.home(M::Production) == V::Primary);
  a.observe(true, 0, 0);  // der erste Wert entscheidet sofort
  assert(a.home(M::Production) == V::Secondary && a.home(M::Manual) == V::Primary && a.home(M::Every15) == V::Primary);
  assert(a.next(M::Production, V::Primary, true, 0) == V::Secondary);
  assert(a.next(M::Production, V::None, true, 0) == V::None);
  assert(a.next(M::Manual, V::Primary, true, 0) == V::Primary);

  // Morgens: erst nach zwei Minuten über der Schwelle, eine Lücke beginnt von vorn
  a.observe(true, 150, 1 * MIN);
  a.observe(true, 80, 2 * MIN);
  a.observe(true, 150, 3 * MIN);
  a.observe(true, 150, 5 * MIN - 1);
  assert(a.home(M::Production) == V::Secondary);
  a.observe(true, 150, 5 * MIN);
  assert(a.home(M::Production) == V::Primary);

  // Wolken und Ausfälle wechseln nicht, abends geht es nach zehn Minuten zurück
  a.observe(true, 10, 6 * MIN);
  a.observe(true, 60, 15 * MIN);
  a.observe(true, 10, 16 * MIN);
  a.observe(false, 0, 25 * MIN);
  a.observe(true, -1, 26 * MIN);
  a.observe(true, 10, 27 * MIN);
  a.observe(true, 10, 37 * MIN - 1);
  assert(a.next(M::Production, V::Primary, true, 37 * MIN) == V::Primary);
  a.observe(true, 10, 37 * MIN);
  assert(a.next(M::Production, V::Primary, false, 37 * MIN) == V::Secondary);  // auch bei dunklem Bildschirm
}

static void testPause() {
  SolarAuto a;
  a.observe(true, 0, 0);
  a.swiped(1000);
  assert(a.next(M::Production, V::Primary, true, 1000) == V::Primary);
  assert(a.next(M::Production, V::Primary, true, 1000 + SolarAuto::PAUSE_MS - 1) == V::Primary);
  assert(a.next(M::Production, V::Primary, true, 1000 + SolarAuto::PAUSE_MS) == V::Secondary);
}

static void testInterval(M mode, uint32_t ms, uint32_t start) {
  SolarAuto a;
  assert(a.next(mode, V::Primary, true, start) == V::Primary);
  assert(a.next(mode, V::Primary, true, start + ms - 1) == V::Primary);
  assert(a.next(mode, V::Primary, true, start + ms) == V::Secondary);
  assert(a.next(mode, V::Secondary, true, start + ms) == V::Secondary);
  assert(a.next(mode, V::Secondary, true, start + 2 * ms - 1) == V::Secondary);
  assert(a.next(mode, V::Secondary, true, start + 2 * ms) == V::Primary);
  // Dunkler Bildschirm: Die Zeit läuft erst nach dem Aufwecken
  assert(a.next(mode, V::Primary, false, start + 9 * ms) == V::Primary);
  assert(a.next(mode, V::Primary, true, start + 10 * ms - 1) == V::Primary);
  assert(a.next(mode, V::Primary, true, start + 10 * ms) == V::Secondary);
  // Wischen hält die Seite eine Minute, danach geht es weiter
  a.swiped(start + 11 * ms);
  assert(a.next(mode, V::Primary, true, start + 11 * ms) == V::Primary);
  assert(a.next(mode, V::Primary, true, start + 11 * ms + SolarAuto::PAUSE_MS - 1) == V::Primary);
  assert(a.next(mode, V::Primary, true, start + 11 * ms + SolarAuto::PAUSE_MS) == V::Secondary);
}

int main() {
  testProduction();
  testPause();
  for (uint32_t start : {0u, 0xffffffffu - 20000u}) {  // auch über den Überlauf von millis()
    testInterval(M::Every15, 15000, start);
    testInterval(M::Every30, 30000, start);
    testInterval(M::Every60, 60000, start);
  }
}
