#include <cassert>
#include <cstring>
#include <map>
#include <string>
#include <ArduinoJson.h>
#include "loadpoint_overview.h"

using overview::Status;

static EvccState sample(const char* json) {
  JsonDocument doc;
  assert(!deserializeJson(doc, json));
  EvccState s;
  s.valid = true;
  s.updatedMs = 100;
  s.mode = ChargeMode::Smart;
  const JsonObject lp = doc.as<JsonObject>();
  overview::readReportedState(lp, s);
  return s;
}

static void testSamples() {
  auto charging = sample(R"({"charging":true,"connected":true,"chargePower":4200})");
  auto zero = sample(R"({"charging":false,"connected":true,"chargePower":0})");
  auto absent = sample(R"({"charging":false,"connected":true})");
  auto unknown = sample(R"({"chargePower":0})");
  strcpy(charging.title, "Garage");
  const auto left = overview::row(charging, 4, true, 101);
  const auto right = overview::row(zero, 1, true, 101);
  assert(!strcmp(left.title, "Garage") && left.number == 4 && right.number == 1);
  assert(left.status == Status::Charging && left.hasPower && left.watts == 4200);
  assert(right.status == Status::Connected && right.hasPower && right.watts == 0);
  assert(!overview::row(absent, 1, true, 101).hasPower);
  assert(overview::row(unknown, 1, true, 101).status == Status::Unknown);
  assert(overview::row(unknown, 1, true, 101).hasPower);
  for (const char* json : {R"({"chargePower":null})", R"({"chargePower":"0"})", R"({"chargePower":false})"})
    assert(!overview::row(sample(json), 1, true, 101).hasPower);
  auto idle = sample(R"({"charging":false,"connected":false,"chargePower":0})");
  assert(overview::row(idle, 1, true, 101).status == Status::Disconnected);
  idle.mode = ChargeMode::Off;
  assert(overview::row(idle, 1, true, 101).status == Status::Off);
  assert(overview::row(EvccState{}, 1, true, 101).status == Status::Missing);
  const auto stale = overview::row(charging, 4, true, charging.updatedMs + STALE_AFTER_MS + 1);
  assert(stale.status == Status::Stale && !stale.hasPower && !strcmp(stale.title, "Garage"));
  assert(overview::row(charging, 4, true, charging.updatedMs + STALE_AFTER_MS).hasPower);
  const auto offline = overview::row(charging, 4, false, 101);
  assert(offline.status == Status::Stale && !offline.hasPower);
  assert(overview::row(zero, 1, true, 102).hasPower);  // the other row is independently fresh
}

struct Preferences {
  std::map<std::string, bool> data;
  bool getBool(const char* key, bool fallback) const {
    auto found = data.find(key);
    return found == data.end() ? fallback : found->second;
  }
  void putBool(const char* key, bool value) { data[key] = value; }
};

static void testMigration() {
  Preferences prefs;
  assert(!overview::readEnabled(prefs));
  prefs.data = {{"solar", true}, {"lps", true}};
  const auto before = prefs.data;
  assert(!overview::readEnabled(prefs));
  assert(prefs.data == before);  // reading legacy preferences does not rewrite them
  overview::writeEnabled(prefs, true);
  assert(overview::readEnabled(prefs) && prefs.data.at("solar") && prefs.data.at("lps"));
  overview::writeEnabled(prefs, false);
  assert(!overview::readEnabled(prefs));
}

int main() {
  testSamples();
  testMigration();
}
