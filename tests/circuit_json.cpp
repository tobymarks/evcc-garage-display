#include "circuit_json.h"

#include <cassert>
#include <cstring>

int main() {
  JsonDocument doc;
  const auto error = deserializeJson(doc, R"({
    "circuits": [
      {"n":"garage","t":"Garage","pr":"house","p":1500,"a":4,"ap":true,"mp":11000,"ma":16},
      {"n":"idle","p":0,"a":null,"ap":false,"ma":16},
      {"n":"unknown","p":0,"a":null,"ap":true,"ma":16},
      {"n":"unlimited","p":0,"a":null,"ap":false}
    ]
  })");
  assert(!error);
  circuit::List circuits;
  circuit::parseCircuits(doc.as<JsonObjectConst>(), circuits);
  assert(circuits.available && circuits.count == 4 && circuits.total == 4);
  assert(!std::strcmp(circuits.values[0].parent, "house"));
  assert(circuits.values[0].hasPower && circuits.values[0].power == 1500);
  assert(circuits.values[0].hasCurrent && circuits.values[0].current == 4);
  assert(circuits.values[0].hasMaxPower && circuits.values[0].maxPower == 11000);
  assert(circuits.values[0].hasMaxCurrent && circuits.values[0].maxCurrent == 16);
  assert(circuits.values[1].hasCurrent && circuits.values[1].current == 0);
  assert(!circuits.values[2].hasCurrent);
  assert(!circuits.values[3].hasCurrent);

  doc.clear();
  JsonArray more = doc["circuits"].to<JsonArray>();
  for (size_t i = 0; i < circuit::MAX_CIRCUITS + 1; ++i) more.add<JsonObject>();
  circuit::parseCircuits(doc.as<JsonObjectConst>(), circuits);
  assert(circuits.count == circuit::MAX_CIRCUITS && circuits.total == circuit::MAX_CIRCUITS + 1);

  doc.clear();
  circuit::parseCircuits(doc.as<JsonObjectConst>(), circuits);
  assert(!circuits.available && circuits.count == 0);
}
