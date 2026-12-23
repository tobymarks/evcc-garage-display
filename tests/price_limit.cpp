// Host test: c++ -std=c++11 -Isrc -I/path/to/ArduinoJson/src tests/price_limit.cpp -o /path/to/price-limit
#include <cassert>
#include <cstring>
#include <string>
#include "co2_state.h"
#include "price_state.h"

using namespace pricelimit;

static Limit read(const std::string& json) {
  JsonDocument doc;
  assert(!deserializeJson(doc, json));
  const auto root = doc.as<JsonObjectConst>();
  const auto lp = doc["lp"].as<JsonObjectConst>();
  const Limit limit = parse(root, lp);
  assert(!limit.supported || !co2::parse(root, lp).supported);  // nie beide Grenzen zugleich
  return limit;
}

static std::string state(const char* type, const char* limit, const char* lp = R"("mode":"smart","alwaysCharge":"off","optimizerControlled":false)") {
  return std::string(R"({"smartCostType":)") + type + R"(,"smartCostAvailable":true,"lp":{)" + lp + limit + "}}";
}

static bool writes(const Limit& fresh, const Limit& before, int target, const char* expected) {
  char path[32];
  return prepareWrite(path, sizeof(path), fresh, before, target) && !strcmp(path, expected);
}

int main() {
  for (const char* type : {R"("pricestatic")", R"("pricedynamic")", R"("priceforecast")"}) {
    const Limit limit = read(state(type, R"(,"smartCostLimit":0.19)"));
    assert(limit.supported && limit.set && toMilli(limit) == 190 && confirmed(limit, 190));
  }
  const Limit none = read(state(R"("priceforecast")", R"(,"smartCostLimit":null)"));
  assert(none.supported && !none.set && toMilli(none) == NONE);
  const Limit zero = read(state(R"("priceforecast")", R"(,"smartCostLimit":0)"));
  assert(zero.supported && zero.set && toMilli(zero) == 0);
  const Limit negative = read(state(R"("priceforecast")", R"(,"smartCostLimit":-0.05)"));
  assert(negative.set && toMilli(negative) == -50);
  assert(read(R"({"ver":"0.317.3","smartCostType":"priceforecast","smartCostAvailable":true,"lp":{"mode":"smart","alwaysCharge":"off","smartCostLimit":0.2}})").supported);

  for (const std::string& json : {
         state(R"("co2")", R"(,"smartCostLimit":0.1)"),
         state("null", R"(,"smartCostLimit":0.1)"),
         state(R"("priceforecast")", ""),
         state(R"("priceforecast")", R"(,"smartCostLimit":"0.1")"),
         state(R"("priceforecast")", R"(,"smartCostLimit":true)"),
         state(R"("priceforecast")", R"(,"smartCostLimit":100.5)"),
         state(R"("priceforecast")", R"(,"smartCostLimit":-1.5)"),
         state(R"("priceforecast")", R"(,"smartCostLimit":0.1)", R"("mode":"smart","alwaysCharge":"on","optimizerControlled":false)"),
         state(R"("priceforecast")", R"(,"smartCostLimit":0.1)", R"("mode":"now","alwaysCharge":"off","optimizerControlled":false)"),
         state(R"("priceforecast")", R"(,"smartCostLimit":0.1)", R"("mode":"smart","alwaysCharge":"off","optimizerControlled":true)"),
         state(R"("priceforecast")", R"(,"smartCostLimit":0.1)", R"("mode":"smart","alwaysCharge":"off")"),
         state(R"("priceforecast")", R"(,"smartCostLimit":0.1)", R"("mode":"smart","alwaysCharge":"off","optimizerControlled":false,"chargerFeatureHeating":true)"),
         std::string(R"({"smartCostType":"priceforecast","smartCostAvailable":false,"lp":{"mode":"smart","alwaysCharge":"off","optimizerControlled":false,"smartCostLimit":0.1}})")})
    assert(!read(json).supported);

  // Jeder am Display einstellbare Cent-Wert kommt so zurück, dass er als bestätigt gilt – und nur er
  for (int milli = MIN_MILLI; milli <= 2000; ++milli) {
    char path[32];
    assert(prepareWrite(path, sizeof(path), none, none, milli));
    const Limit back = read(state(R"("priceforecast")", (std::string(R"(,"smartCostLimit":)") + (path + strlen("/smartcostlimit/"))).c_str()));
    assert(confirmed(back, milli) && !confirmed(back, milli + 1) && !confirmed(back, NONE) && toMilli(back) == milli);
  }
  const Limit big = read(state(R"("priceforecast")", R"(,"smartCostLimit":99.999)"));
  assert(confirmed(big, MAX_MILLI));

  const Limit limit = read(state(R"("priceforecast")", R"(,"smartCostLimit":0.19)"));
  assert(writes(limit, limit, 185, "/smartcostlimit/0.185"));
  assert(writes(limit, limit, 0, "/smartcostlimit/0.000"));
  assert(writes(limit, limit, -5, "/smartcostlimit/-0.005"));
  assert(writes(limit, limit, NONE, "/smartcostlimit"));
  assert(writes(none, none, 0, "/smartcostlimit/0.000"));
  char path[32];
  assert(!prepareWrite(path, sizeof(path), limit, limit, 190));   // unverändert
  assert(!prepareWrite(path, sizeof(path), none, none, NONE));
  assert(!prepareWrite(path, sizeof(path), zero, limit, 185));    // inzwischen anders gesetzt
  assert(!prepareWrite(path, sizeof(path), none, limit, 185));    // inzwischen entfernt
  assert(!prepareWrite(path, sizeof(path), none, zero, 185));     // 0 ist nicht "keine"
  assert(!prepareWrite(path, sizeof(path), Limit(), limit, 185)); // Modus oder Tarif gewechselt
  assert(!prepareWrite(path, sizeof(path), limit, limit, MAX_MILLI + 1));
  assert(!prepareWrite(path, sizeof(path), limit, limit, MIN_MILLI - 1));
  assert(!prepareWrite(path, 5, limit, limit, 185));
  assert(!confirmed(Limit(), NONE) && confirmed(none, NONE) && !confirmed(none, 0));

  assert(step(0, true) == -100 && step(2, true) == -1 && step(3, true) == 100 && step(4, true) == 10);
  assert(step(0, false) == -1000 && step(5, false) == 10);
  assert(add(NONE, 100) == 100 && add(NONE, -1) == -1 && add(190, -100) == 90);
  assert(add(MAX_MILLI, 1) == MAX_MILLI && add(-950, -100) == MIN_MILLI);
}
