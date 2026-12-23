// Host test: c++ -std=c++11 -Isrc -I/path/to/ArduinoJson/src tests/charge_plan.cpp src/timezones.cpp -o /path/to/charge-plan
#include <cassert>
#include <cstring>
#include <string>
#include "plan_state.h"
#include "timezones.h"

using namespace chargeplan;

static int64_t at(const char* text) {
  const int64_t time = hints::parseTime(text);
  assert(time);
  return time;
}

static const char* VEH = R"([{"n":"db:14","o":false,"c":77,"pt":"2026-12-25T06:00:00Z","ps":80},{"n":"alt","o":true,"c":40},{"n":"mofa","o":false,"c":null}])";

static Plan read(const char* lp, const char* veh = VEH) {
  JsonDocument doc;
  assert(!deserializeJson(doc, std::string(R"({"veh":)") + veh + R"(,"lp":)" + lp + "}"));
  return parse(doc.as<JsonObjectConst>(), doc["lp"].as<JsonObjectConst>());
}

static Plan readNext(const char* lp) {
  JsonDocument doc;
  assert(!deserializeJson(doc, lp));
  return parseNext(doc.as<JsonObjectConst>());
}

static std::string path(const Plan& fresh, const Plan& before, const Plan& target, int64_t now) {
  char out[48];
  return prepareWrite(out, sizeof(out), fresh, before, target, now) ? out : "";
}

int main() {
  timezones::use(*timezones::find("Europe/Berlin"));
  const Offset berlin = timezones::offsetSeconds;
  const int64_t seven = at("2026-12-25T07:00:00+01:00"), now = at("2026-12-24T18:00:00+01:00");

  // Plan des Fahrzeugs in Prozent
  const Plan soc = read(R"({"connected":true,"mode":"smart","vehicleName":"db:14","vehicleSoc":40,"planEnergy":0})");
  assert(soc.supported && soc.soc && soc.time == seven && soc.goal == 80);
  // Ohne bekannten Ladestand, ohne Akkugröße oder ohne Fahrzeug: Plan des Ladepunkts in kWh
  for (const char* name : {"alt", "mofa", ""}) {
    const Plan energy = read((std::string(R"({"connected":true,"mode":"now","planEnergy":12.5,"planTime":"2026-12-25T07:00:00+01:00","vehicleName":")") + name + "\"}").c_str());
    assert(energy.supported && !energy.soc && energy.time == seven && energy.goal == 12.5f);
  }
  assert(read(R"({"connected":true,"mode":"smart","vehicleName":"alt","vehicleSoc":40,"planEnergy":0})").soc);
  const Plan none = read(R"({"connected":true,"mode":"smart","vehicleName":"","planEnergy":0,"planTime":null})");
  assert(none.supported && !none.soc && !none.time && !none.goal);
  assert(!read(R"({"connected":true,"mode":"smart","planEnergy":5,"planTime":"0001-01-01T00:00:00Z"})").time);

  for (const char* lp : {
         R"({"connected":false,"mode":"smart","vehicleName":"db:14","planEnergy":0})",
         R"({"connected":true,"mode":"off","vehicleName":"db:14","planEnergy":0})",
         R"({"connected":true,"vehicleName":"db:14","planEnergy":0})",
         R"({"connected":true,"mode":"smart","chargerFeatureHeating":true,"planEnergy":0})",
         R"({"connected":true,"mode":"smart","vehicleName":"unbekannt","planEnergy":0})",
         R"({"connected":true,"mode":"smart","vehicleName":"","planEnergy":null})"})
    assert(!read(lp).supported);

  const Plan repeating = readNext(R"({"effectivePlanTime":"2026-12-25T06:00:00Z","effectivePlanSoc":70,"planEnergy":0})");
  assert(repeating.soc && repeating.time == seven && repeating.goal == 70);
  const Plan energyNext = readNext(R"({"effectivePlanTime":"2026-12-25T06:00:00Z","effectivePlanSoc":0,"planEnergy":20})");
  assert(!energyNext.soc && energyNext.time == seven && energyNext.goal == 20);
  assert(!readNext(R"({"effectivePlanTime":null,"effectivePlanSoc":0,"planEnergy":0})").time);

  // Nächste Abfahrt in Ortszeit, auch an den Tagen der Zeitumstellung
  assert(next(now, 7 * 60, berlin) == seven);
  assert(next(at("2026-12-25T06:58:00+01:00"), 7 * 60, berlin) == seven);
  assert(next(at("2026-12-25T06:59:30+01:00"), 7 * 60, berlin) == at("2026-12-26T07:00:00+01:00"));
  assert(next(at("2026-12-25T00:10:00+01:00"), 7 * 60, berlin) == seven);
  assert(next(at("2027-03-27T20:00:00+01:00"), 7 * 60, berlin) == at("2027-03-28T07:00:00+02:00"));
  assert(next(at("2026-10-24T20:00:00+02:00"), 7 * 60, berlin) == at("2026-10-25T07:00:00+01:00"));
  assert(minuteOfDay(seven, berlin) == 420 && localDay(seven, berlin) - localDay(now, berlin) == 1);
  assert(localDay(at("2026-12-24T23:30:00Z"), berlin) - localDay(now, berlin) == 1);  // schon der 25. in Berlin

  // Schritte bleiben in den nächsten 24 Stunden
  assert(shift(seven, 15, now) == seven + 900 && shift(seven, -60, now) == seven - 3600);
  assert(shift(now + 1800, -60, now) == now + 1800 - 3600 + DAY);
  assert(shift(now + DAY - 600, 15, now) == now + 300);
  for (int step : {-60, -15, 15, 60}) {
    int64_t t = seven;
    for (int i = 0; i < 300; ++i) {
      t = shift(t, step, now);
      assert(t > now + 60 && t <= now + 60 + DAY);
    }
  }
  assert(shift(seven + 3 * DAY, 60, now) == seven + 3 * DAY + 3600);  // in evcc für später geplant
  assert(shift(now - 7200, 15, now) > now);                           // inzwischen abgelaufen
  assert(shift(now - 3 * DAY, 15, now) > now);

  assert(adjust(80, 10, true) == 90 && adjust(95, 10, true) == 100 && adjust(5, -5, true) == MIN_SOC);
  assert(adjust(12.5f, 1, false) == 14 && adjust(1, -10, false) == MIN_ENERGY && adjust(195, 10, false) == MAX_ENERGY);

  // Schreiben
  const Plan target(true, true, seven + 1800, 90), remove(true, true);
  assert(path(soc, soc, target, now) == "/plan/soc/90/2026-12-25T06:30:00Z");
  assert(path(soc, soc, remove, now) == "/plan/soc");
  const Plan energy(true, false, seven, 20);
  assert(path(none, none, energy, now) == "/plan/energy/20/2026-12-25T06:00:00Z");
  assert(path(energy, energy, Plan(true, false), now) == "/plan/energy");
  assert(path(soc, soc, soc, now).empty() && path(none, none, Plan(true, false), now).empty());  // unverändert
  assert(path(remove, soc, target, now).empty());                                                // inzwischen entfernt
  assert(path(Plan(true, true, seven, 85), soc, target, now).empty());                           // inzwischen geändert
  assert(path(none, none, target, now).empty());                                                 // Prozent statt kWh
  assert(path(Plan(), Plan(), target, now).empty());
  assert(path(soc, soc, target, target.time).empty());                                           // Abfahrt vorbei
  assert(path(soc, soc, Plan(true, true, seven, 101), now).empty());
  char small[10];
  assert(!prepareWrite(small, sizeof(small), soc, soc, target, now));

  assert(confirmed(target, target) && !confirmed(soc, target) && confirmed(remove, remove) && !confirmed(Plan(), Plan()));
  assert(!Plan(true, true, seven, 0).time && !Plan(true, true, 0, 80).goal);
}
