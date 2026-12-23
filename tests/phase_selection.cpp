#include <cassert>
#include <cstring>
#include "phase_state.h"

static phases::Selection read(const char* json) {
  JsonDocument doc;
  assert(!deserializeJson(doc, json));
  return phases::parse(doc.as<JsonObjectConst>());
}

int main() {
  auto automatic = read(R"({"chargerPhases1p3p":true,"phasesConfigured":0,"phasesActive":3})");
  auto one = read(R"({"chargerPhases1p3p":true,"chargerSinglePhase":false,"phasesConfigured":1})");
  auto three = read(R"({"chargerPhases1p3p":true,"phasesConfigured":3,"phasesActive":1})");
  assert(phases::matches(automatic, 0));
  assert(phases::matches(one, 1));
  assert(phases::matches(three, 3));
  assert(!phases::matches(automatic, 3));  // Only the configured value confirms a change
  assert(phases::afterPost(102, 101));
  assert(!phases::afterPost(101, 101));  // Same tick is not proof of a later poll
  assert(!phases::afterPost(100, 101));
  assert(phases::afterPost(0, UINT32_MAX));  // millis() wrapped

  const char* rejected[] = {
    R"({"phasesConfigured":0,"phasesActive":3})",
    R"({"chargerPhases1p3p":false,"phasesConfigured":1})",
    R"({"chargerPhases1p3p":1,"phasesConfigured":1})",
    R"({"chargerPhases1p3p":"true","phasesConfigured":0})",
    R"({"chargerPhases1p3p":true,"chargerSinglePhase":true,"phasesConfigured":1})",
    R"({"chargerPhases1p3p":true,"chargerSinglePhase":"false","phasesConfigured":1})",
    R"({"chargerPhases1p3p":true})",
    R"({"chargerPhases1p3p":true,"phasesConfigured":null})",
    R"({"chargerPhases1p3p":true,"phasesConfigured":"0"})",
    R"({"chargerPhases1p3p":true,"phasesConfigured":false})",
    R"({"chargerPhases1p3p":true,"phasesConfigured":1.5})",
    R"({"chargerPhases1p3p":true,"phasesConfigured":2})",
    R"({"chargerPhases1p3p":true,"phasesConfigured":257})",
    R"({"chargerPhases1p3p":true,"phasesConfigured":-1})",
    "null",
  };
  char path[32];
  for (auto json : rejected) {
    auto state = read(json);
    assert(!phases::matches(state, 0));
    assert(!phases::prepareWrite(path, sizeof(path), state, 0, 3));
  }
  assert(phases::prepareWrite(path, sizeof(path), automatic, 0, 1));
  assert(!std::strcmp(path, "/phases/1"));
  assert(phases::prepareWrite(path, sizeof(path), one, 1, 3));
  assert(!std::strcmp(path, "/phases/3"));
  assert(phases::prepareWrite(path, sizeof(path), three, 3, 0));
  assert(!std::strcmp(path, "/phases/0"));
  assert(!phases::prepareWrite(path, sizeof(path), one, 0, 3));  // Changed on evcc since opening
  assert(!phases::prepareWrite(path, sizeof(path), one, 1, 1));
  assert(!phases::prepareWrite(path, sizeof(path), one, 1, 2));
  assert(!phases::prepareWrite(path, 1, one, 1, 0));
}
