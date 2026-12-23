#include <ArduinoJson.h>
#include <cassert>
#include <cstring>
#include "grid_price.h"

static gridprice::Price parse(const char* json) {
  JsonDocument doc;
  assert(!deserializeJson(doc, json));
  return gridprice::parse(doc.as<JsonObject>());
}

static void check(const char* json, gridprice::Detail detail, const char* expected, char decimal = ',') {
  const auto price = parse(json);
  assert(price.known);
  char buf[32];
  gridprice::format(buf, sizeof(buf), price, detail, decimal);
  if (strcmp(buf, expected)) fprintf(stderr, "%s: \"%s\" statt \"%s\"\n", json, buf, expected);
  assert(!strcmp(buf, expected));
}

int main() {
  using gridprice::Detail;
  // Fehlend ist nur, was evcc nicht als Zahl liefert – nicht 0 und nicht negativ
  assert(!parse("{}").known);
  assert(!parse("{\"gp\":null,\"cur\":\"EUR\"}").known);
  assert(!parse("{\"gp\":\"0.26\"}").known);
  assert(parse("{\"gp\":0}").known);
  assert(parse("{\"gp\":-0.02}").known);

  check("{\"gp\":0.2625,\"cur\":\"EUR\"}", Detail::PerKwh, "26,3 ct/kWh");
  check("{\"gp\":0.263,\"cur\":\"EUR\"}", Detail::Unit, "26,3 ct");
  check("{\"gp\":0.263,\"cur\":\"EUR\"}", Detail::Unit, "26.3 ct", '.');
  check("{\"gp\":0.268}", Detail::Rounded, "27 ct");
  check("{\"gp\":0}", Detail::Unit, "0,0 ct");
  check("{\"gp\":-0.0001}", Detail::Unit, "0,0 ct");
  check("{\"gp\":-0.0001}", Detail::Rounded, "0 ct");
  check("{\"gp\":-0.0215}", Detail::Unit, "-2,2 ct");
  check("{\"gp\":-0.1}", Detail::Rounded, "-10 ct");
  check("{\"gp\":0.27,\"cur\":\"CHF\"}", Detail::Unit, "27,0 Rp.");
  check("{\"gp\":1.254,\"cur\":\"NOK\"}", Detail::PerKwh, "1,25 NOK/kWh");
  check("{\"gp\":1.254,\"cur\":\"NOK\"}", Detail::Rounded, "1,3 NOK");
  check("{\"gp\":0.2,\"cur\":\"zu lang\"}", Detail::Unit, "20,0 ct");
}
