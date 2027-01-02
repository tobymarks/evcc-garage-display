#include "evcc_client.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#ifdef GARAGE_ETH2RO
#include <NetworkClient.h>
#include "eth2ro.h"
#else
#include <WiFi.h>
#endif

#include "circuit_json.h"
#include "config.h"
#include "charge_hints.h"
#include "co2_state.h"
#include "loadpoint_overview.h"
#include "phase_state.h"
#include "plan_state.h"
#include "price_state.h"
#include "settings.h"
#include "solar_hours.h"
#include "timezones.h"

static SemaphoreHandle_t lock;
#ifdef GARAGE_ETH2RO
static uint32_t dataLink;  // protected by lock
#else
static bool (*allowTouchDispatch)(uint32_t);
#endif
static uint8_t lpCount = 1;
static uint8_t lpNumber[MAX_LOADPOINTS];  // Nummer in evcc, 1-basiert
static EvccState shared[MAX_LOADPOINTS];
static uint32_t sharedVersion = 0;
static EvccDiagnostics diag;  // geschützt durch lock
static uint32_t readVersion = 0;
static EvccVehicles sharedVehicles;
static EvccSolar sharedSolar;
static circuit::List sharedCircuits;
#ifndef GARAGE_ETH2RO
struct Co2Request {
  double before;
  int value;
  uint32_t requestedMs;
};
struct PriceRequest {
  pricelimit::Limit before;
  int milli;
  uint32_t requestedMs;
};
struct PhasesRequest {
  int before;
  int value;
  uint32_t requestedMs;
};
struct PlanRequest {
  chargeplan::Plan before, target;
  char vehicle[VEHICLE_NAME_LEN];
  uint32_t requestedMs;
};
// Je Art und Ladepunkt nur der zuletzt angefragte Befehl
struct Slot {
  uint32_t wantedId = 0;  // 0 = nichts zu tun
  uint32_t session = 0;
  CommandStatus done;
};
struct VehicleRequest {
  char name[VEHICLE_NAME_LEN];
};
struct LimitRequest {
  bool energy;  // Limit in kWh statt in Prozent
  float value;
};
// Je Ladepunkt genau ein Nutzdatenfeld pro Befehlsart.
struct Payloads {
  ChargeMode mode = ChargeMode::None;
  bool boost = false;
  VehicleRequest vehicle{};
  LimitRequest limit{};
  Co2Request co2{};
  PriceRequest price{};
  PhasesRequest phases{};
  PlanRequest plan{};
};
static Slot slots[(int)Command::Count][MAX_LOADPOINTS];
static Payloads payloads[MAX_LOADPOINTS];
static uint32_t nextId = 0;
#endif
static TaskHandle_t taskHandle;

#ifndef GARAGE_ETH2RO
static String baseUrl[MAX_LOADPOINTS];
#endif
static String stateUrl;
static String serverUrl;

static String urlEncode(const char* s) {
  static const char* hex = "0123456789ABCDEF";
  String out;
  for (; *s; s++) {
    const char c = *s;
    if (isalnum((unsigned char)c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += c;
    } else {
      out += '%';
      out += hex[(c >> 4) & 0xF];
      out += hex[c & 0xF];
    }
  }
  return out;
}

#ifdef GARAGE_ETH2RO
static int httpGet(const String& url, String* body) {
  NetworkClient client;
#else
static int httpRequest(const String& url, const char* method, String* body) {
  WiFiClient client;
#endif
  HTTPClient http;
  http.setConnectTimeout(2000);
  http.setTimeout(3000);
  if (!http.begin(client, url)) return -1;
#ifndef GARAGE_ETH2RO
  const int code = !strcmp(method, "GET")    ? http.GET()
                   : !strcmp(method, "POST") ? http.POST((uint8_t*)nullptr, 0)
                                             : http.sendRequest(method);
#else
  const int code = http.GET();
#endif
  if (body && code == HTTP_CODE_OK) *body = http.getString();
  http.end();
  return code;
}

#ifndef GARAGE_ETH2RO
static int httpGet(const String& url, String* body) { return httpRequest(url, "GET", body); }
#endif

static ChargeMode deriveMode(const char* mode, const char* alwaysCharge) {
  if (!strcmp(mode, "off")) return ChargeMode::Off;
  if (!strcmp(mode, "now")) return ChargeMode::Fast;
  if (!strcmp(mode, "minpv")) return ChargeMode::Slow;  // evcc vor 0.316
  if (!strcmp(mode, "pv")) return ChargeMode::Smart;    // evcc vor 0.316
  if (!strcmp(mode, "smart")) {
    return (!strcmp(alwaysCharge, "on") || !strcmp(alwaysCharge, "once")) ? ChargeMode::Slow
                                                                           : ChargeMode::Smart;
  }
  return ChargeMode::None;
}

static void parseLoadpoint(JsonObject root, JsonObject lp, EvccState& s) {
  s.valid = true;
  s.updatedMs = millis();
  strlcpy(s.title, lp["title"] | "Ladepunkt", sizeof(s.title));
  s.mode = deriveMode(lp["mode"] | "", lp["alwaysCharge"] | "");
  overview::readReportedState(lp, s);
  s.heating = lp["chargerFeatureHeating"] | false;
  s.chargedEnergy = lp["chargedEnergy"] | 0.0f;
  const double duration = lp["chargeDuration"] | -1.0;
  const bool durationKnown = duration >= 0 && duration <= UINT32_MAX;
  s.chargeDuration = durationKnown ? (uint32_t)duration : 0;
  s.phasesActive = lp["phasesActive"] | 0;
  s.phaseSelection = phases::parse(lp);
  s.sessionSolarPct = lp["sessionSolarPercentage"] | 0.0f;
  const bool energyKnown = lp["chargedEnergy"].is<float>() && isfinite(s.chargedEnergy) && s.chargedEnergy >= 0;
  // evcc meldet 0 % Sonne auch ohne Sitzungsenergie. Ältere evcc-Versionen liefern nur chargedEnergy.
  const float total = lp["sessionEnergy"] | (energyKnown ? s.chargedEnergy : 0.0f);
  const bool solarKnown = lp["sessionSolarPercentage"].is<float>() && s.sessionSolarPct >= 0 && s.sessionSolarPct <= 100 &&
                          isfinite(total) && total > 0;
  s.sessionTileFields = (energyKnown ? EvccState::SessionEnergy : 0) |
                        (durationKnown ? EvccState::SessionDuration : 0) |
                        (solarKnown ? EvccState::SessionSolar : 0);
  s.greenShare = root["green"] | -1.0f;
  s.vehicleSoc = lp["vehicleSoc"] | 0.0f;
  s.limitSoc = lp["limitSoc"] | 0.0f;
  s.explicitLimitSoc100 = (lp["sessionLimitSoc"] | 0.0) == 100.0;
  s.vehicleLimitSoc = lp["vehicleLimitSoc"] | 0.0f;
  s.limitEnergy = lp["limitEnergy"] | 0.0f;
  strlcpy(s.vehicleName, lp["vehicleName"] | "", sizeof(s.vehicleName));
  strlcpy(s.vehicleTitle, lp["vehicleTitle"] | "", sizeof(s.vehicleTitle));
  strlcpy(s.pvAction, lp["pvAction"] | "", sizeof(s.pvAction));
  s.pvRemaining = (uint32_t)(lp["pvRemaining"] | 0.0f);
  s.planActive = lp["planActive"] | false;
  s.plan = chargeplan::parse(root, lp);
  s.nextPlan = chargeplan::parseNext(lp);
  s.planOverrun = (uint32_t)(lp["planOverrun"] | 0.0f);
  s.smartCostActive = lp["smartCostActive"] | false;
  s.smartCostCo2 = !strcmp(root["smartCostType"] | "", "co2");
  if (!s.smartCostActive)
    s.smartCostIn = hints::secondsUntil(hints::parseTime(lp["smartCostNextStart"] | ""), time(nullptr));
  s.co2Limit = co2::parse(root, lp);
  s.priceLimit = pricelimit::parse(root, lp);
  s.hasBoost = lp["batteryBoost"].is<bool>();
  s.batteryBoost = lp["batteryBoost"] | false;
  if (root["pv"].is<float>()) s.pvPower = root["pv"];
  s.homePower = root["home"] | 0.0f;
  if (root["bat"].is<float>()) s.batterySoc = root["bat"];
  s.batteryPower = root["batp"] | 0.0f;
  s.prioritySoc = root["prio"] | 0.0f;
  s.hasGrid = root["grid"].is<float>();
  s.gridPower = root["grid"] | 0.0f;
  s.gridPrice = gridprice::parse(root);
  // Passt evcc die Prognose an die echte Erzeugung an, zeigt es die Werte mit diesem Faktor
  const float scale = root["fc"][2] | 1.0f;
  s.solarScale = scale > 0 ? scale : 1.0f;
  if (root["fc"][0].is<float>()) s.solarToday = root["fc"][0].as<float>() * s.solarScale;
  if (root["fc"][1].is<float>()) s.solarTomorrow = root["fc"][1].as<float>() * s.solarScale;
  // Phasen, mit denen Smart startet: fest eingestellt oder bei Umschaltung (0 = automatisch) einphasig
  const int phases =
      hints::startPhases(lp["phasesConfigured"] | 0, s.phasesActive, lp["chargerPhases1p3p"] | false);
  s.minChargePower = (lp["minCurrent"] | 0.0f) * 230.0f * phases;
}

static void parseVehicles(JsonObject root, EvccVehicles& out) {
  out.count = 0;
  for (JsonObject v : root["veh"].as<JsonArray>()) {
    if (out.count >= MAX_VEHICLES) break;
    const char* name = v["n"] | "";
    // Ein abgeschnittener Name ließe sich nicht setzen – solche Fahrzeuge fehlen in der Auswahl
    if (!name[0] || strlen(name) >= VEHICLE_NAME_LEN) continue;
    strlcpy(out.names[out.count], name, sizeof(out.names[0]));
    strlcpy(out.titles[out.count], v["t"] | name, sizeof(out.titles[0]));
    out.offline[out.count] = v["o"] | false;
    out.count++;
  }
}

// Leistung je PV-Anlage aus dem normalen Zustand. Mehr Anlagen, als Zeilen auf die Seite passen:
// die ersten einzeln, der Rest zusammen als "Weitere".
static void parsePlants(JsonObject root, EvccSolar& out) {
  out.plantCount = 0;
  memset(out.plantId, 0, sizeof(out.plantId));
  JsonArray pvs = root["pvs"];
  const size_t total = pvs.size();
  out.plantTotal = total;
  size_t i = 0;
  for (JsonObject pv : pvs) {
    const float power = pv["p"] | 0.0f;
    if (total > MAX_PV_PLANTS && i >= MAX_PV_PLANTS - 1) {
      if (i == MAX_PV_PLANTS - 1) {
        strlcpy(out.plantTitle[MAX_PV_PLANTS - 1], "Weitere", sizeof(out.plantTitle[0]));
        out.plantPower[MAX_PV_PLANTS - 1] = 0;
        out.plantCount = MAX_PV_PLANTS;
      }
      out.plantPower[MAX_PV_PLANTS - 1] += power;
    } else {
      strlcpy(out.plantTitle[i], pv["t"] | "Anlage", sizeof(out.plantTitle[0]));
      const JsonString id = pv["n"].as<JsonString>();
      pv::copyId(out.plantId[i], id.c_str(), id.size());
      out.plantPower[i] = power;
      out.plantCount = i + 1;
    }
    i++;
  }
}

// "2026-11-13T00:00:00+01:00" in Ortszeit – so erwartet evcc Beginn und Ende
static void isoLocal(time_t t, char* buf, size_t len) {
  struct tm tm;
  timezones::localTime(&t, &tm);
  const int offset = timezones::offsetSeconds(t);
  const int minutes = abs(offset) / 60;
  const size_t n = strftime(buf, len, "%Y-%m-%dT%H:%M:%S", &tm);
  snprintf(buf + n, len - n, "%c%02d:%02d", offset < 0 ? '-' : '+', minutes / 60, minutes % 60);
}

// Stundenwerte von heute für die Solarseite: Erzeugung und Prognose der vergangenen Stunden aus dem
// Verlauf von evcc, die Prognose der kommenden Stunden aus der Solarprognose. false, wenn evcc den
// Verlauf nicht kennt (ältere Version) oder die Uhrzeit noch fehlt.
#ifdef GARAGE_ETH2RO
static bool fetchSolar(uint32_t link) {
  if (!eth2ro::link.accepts(link)) return false;
#else
static bool fetchSolar() {
#endif
  const time_t now = time(nullptr);
  if (now < 1700000000) return false;
  time_t dayStart, dayEnd;
  timezones::localDayBounds(now, dayStart, dayEnd);
  char from[32], to[32];
  isoLocal(dayStart, from, sizeof(from));
  isoLocal(dayEnd, to, sizeof(to));

  static EvccSolar solar;  // static: der Stack des Tasks bleibt für HTTP und JSON frei
  solar = EvccSolar();
  {
#ifndef GARAGE_ETH2RO
    WiFiClient client;
#else
    NetworkClient client;
#endif
    HTTPClient http;
    http.setConnectTimeout(2000);
    http.setTimeout(3000);
    http.useHTTP10(true);  // ohne Chunked-Kodierung, damit sich die Antwort direkt aus dem Stream lesen lässt
    if (!http.begin(client, serverUrl + "/api/history/energy?from=" + urlEncode(from) + "&to=" + urlEncode(to) +
                                "&aggregate=hour"))
      return false;
    if (http.GET() != HTTP_CODE_OK) {
      http.end();
      return false;
    }
    // Die Antwort enthält alle Zähler (rund 20 KB); gebraucht werden nur Art, Beginn und Energie
    JsonDocument filter;
    filter[0]["group"] = true;
    filter[0]["data"][0]["start"] = true;
    filter[0]["data"][0]["energy"] = true;
    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
    http.end();
    if (err) return false;
    for (JsonObject series : doc.as<JsonArray>()) {  // "null", solange es für heute noch keine Werte gibt
      const char* group = series["group"] | "";
      float* target = !strcmp(group, "pv") ? solar.hourEnergy : !strcmp(group, "forecast") ? solar.hourForecast : nullptr;
      if (!target) continue;
      for (JsonObject slot : series["data"].as<JsonArray>()) {
        time_t start;
        if (!solarhours::parseTimestamp(slot["start"] | "", start)) continue;
        const int hour = solarhours::hourOf(start, dayStart, dayEnd);
        if (hour >= 0) target[hour] += slot["energy"] | 0.0f;
      }
    }
  }

  // Kommende Stunden: Viertelstundenwerte der Prognose (W), von evcc je Stunde zu Wh zusammengefasst –
  // wie in evcc mit dem Anpassungsfaktor, wenn die Anpassung an die echte Erzeugung eingeschaltet ist
  char jq[320];
  snprintf(jq, sizeof(jq),
           "try ((if .solarAdjusted then .forecast.solar.scale//1 else 1 end) as $k|"
           "[.forecast.solar.timeseries[]|select(.[0]>=%lld and .[0]<%lld)]|group_by((.[0]-%lld)/3600|floor)|"
           "map([((.[0][0]-%lld)/3600|floor),((map(.[1])|add)/4*$k)])) catch []",
           (long long)dayStart, (long long)dayEnd, (long long)dayStart, (long long)dayStart);
  String body;
#ifdef GARAGE_ETH2RO
  if (!eth2ro::link.accepts(link)) return false;
#endif
  if (httpGet(serverUrl + "/api/state?jq=" + urlEncode(jq), &body) == HTTP_CODE_OK) {
    JsonDocument doc;
    if (!deserializeJson(doc, body)) {
      JsonArray rows = doc["result"].is<JsonArray>() ? doc["result"].as<JsonArray>() : doc.as<JsonArray>();
      for (JsonArray row : rows) {
        const int hour = solarhours::hourOf(dayStart + (row[0] | -1) * 3600, dayStart, dayEnd);
        const float kwh = (row[1] | 0.0f) / 1000.0f;
        // Für die laufende Stunde kennt jede Quelle nur einen Teil: der größere Wert zählt
        if (hour >= 0 && kwh > solar.hourForecast[hour]) solar.hourForecast[hour] = kwh;
      }
    }
  }

  for (int h = 0; h < 24; h++) {
    solar.today += solar.hourEnergy[h];
    solar.forecastToday += solar.hourForecast[h];
  }
  solar.valid = true;

  xSemaphoreTake(lock, portMAX_DELAY);
#ifdef GARAGE_ETH2RO
  if (dataLink != link || !eth2ro::link.accepts(link)) {
    xSemaphoreGive(lock);
    return false;
  }
#endif
  // Die Leistung je Anlage kommt mit jeder normalen Abfrage und bleibt stehen
  solar.plantTotal = sharedSolar.plantTotal;
  solar.plantCount = sharedSolar.plantCount;
  memcpy(solar.plantTitle, sharedSolar.plantTitle, sizeof(solar.plantTitle));
  memcpy(solar.plantId, sharedSolar.plantId, sizeof(solar.plantId));
  memcpy(solar.plantPower, sharedSolar.plantPower, sizeof(solar.plantPower));
  sharedSolar = solar;
  sharedVersion++;
  xSemaphoreGive(lock);
  return true;
}

#ifdef GARAGE_ETH2RO
static bool poll(uint32_t link) {
  if (!eth2ro::link.accepts(link)) return false;
#else
static bool poll() {
#endif
  const uint32_t started = millis();
  String body;
  const int code = httpGet(stateUrl, &body);
  // Für die Diagnose mitzählen: Code, Dauer und ob die Antwort brauchbar war
  const auto record = [&](bool ok, const char* version) {
    const uint32_t duration = millis() - started;
    xSemaphoreTake(lock, portMAX_DELAY);
    diag.polls++;
    if (!ok) diag.failed++;
    diag.lastCode = code;
    diag.lastDurationMs = duration;
    if (duration > diag.maxDurationMs) diag.maxDurationMs = duration;
    if (ok) diag.lastOkMs = millis() | 1;
    if (version) strlcpy(diag.version, version, sizeof(diag.version));
    xSemaphoreGive(lock);
    return ok;
  };
  if (code != HTTP_CODE_OK) return record(false, nullptr);

  JsonDocument doc;
  if (deserializeJson(doc, body)) return record(false, nullptr);
  // Ältere evcc-Versionen verpacken die Antwort in {"result": ...}
  JsonObject root = doc["result"].is<JsonObject>() ? doc["result"].as<JsonObject>()
                                                   : doc.as<JsonObject>();
  JsonArray lps = root["lps"];
  if (lps.isNull()) return record(false, nullptr);
#ifdef GARAGE_ETH2RO
  if (!eth2ro::link.accepts(link)) return record(false, nullptr);
#endif
  record(true, root["ver"] | "");

  // static: nur dieser Task ruft poll() auf, und der Stack bleibt für HTTP und JSON frei
  static EvccState all[MAX_LOADPOINTS];
  static EvccVehicles vehicles;
  static EvccSolar plants;
  static circuit::List circuits;
  parsePlants(root, plants);
  circuit::parseCircuits(root, circuits);
  circuits.updatedMs = started ? started : 1;
  for (uint8_t i = 0; i < lpCount; i++) {
    all[i] = EvccState();
    JsonObject lp = lps[i];
    if (!lp.isNull()) {
      parseLoadpoint(root, lp, all[i]);
    } else {
      all[i].missing = true;  // falsche Nummer in den Einstellungen
      snprintf(all[i].title, sizeof(all[i].title), "Ladepunkt %u", lpNumber[i]);
      all[i].updatedMs = millis();
    }
    all[i].polledMs = started;
  }
  parseVehicles(root, vehicles);
  // Wie in evcc: Prozent-Limit, sobald ein Ladestand da ist oder das Fahrzeug einen liefern kann
  for (uint8_t i = 0; i < lpCount; i++) {
    EvccState& st = all[i];
    st.socBased = st.vehicleSoc > 0;
    for (uint8_t k = 0; k < vehicles.count && !st.socBased && st.vehicleName[0]; k++)
      if (!strcmp(vehicles.names[k], st.vehicleName)) st.socBased = !vehicles.offline[k];
  }

  xSemaphoreTake(lock, portMAX_DELAY);
#ifdef GARAGE_ETH2RO
  if (!eth2ro::link.accepts(link)) {
    xSemaphoreGive(lock);
    return false;
  }
  if (dataLink != link) sharedSolar = EvccSolar();
  dataLink = link;
#endif
  for (uint8_t i = 0; i < lpCount; i++) shared[i] = all[i];
  sharedVehicles = vehicles;
  sharedCircuits = circuits;
  sharedSolar.plantTotal = plants.plantTotal;
  sharedSolar.plantCount = plants.plantCount;
  memcpy(sharedSolar.plantTitle, plants.plantTitle, sizeof(plants.plantTitle));
  memcpy(sharedSolar.plantId, plants.plantId, sizeof(plants.plantId));
  memcpy(sharedSolar.plantPower, plants.plantPower, sizeof(plants.plantPower));
  sharedVersion++;
  xSemaphoreGive(lock);
  return true;
}

#ifndef GARAGE_ETH2RO
// HTTP-Status der Antwort, negativ bei Netzwerkfehlern
static int post(uint8_t index, const char* path) {
  const int code = httpRequest(baseUrl[index] + path, "POST", nullptr);
  log_i("POST %s%s -> %d", baseUrl[index].c_str(), path, code);
  return code;
}

static bool setMode(uint8_t index, ChargeMode mode) {
  switch (mode) {
    case ChargeMode::Off:
      return post(index, "/mode/off") == HTTP_CODE_OK;
    case ChargeMode::Fast:
      return post(index, "/mode/now") == HTTP_CODE_OK;
    case ChargeMode::Smart:
    case ChargeMode::Slow: {
      const bool always = mode == ChargeMode::Slow;
      // evcc ≥ 0.316: "immer laden" + smart
      const int code = post(index, always ? "/alwayscharge/on" : "/alwayscharge/off");
      if (code == HTTP_CODE_OK) return post(index, "/mode/smart") == HTTP_CODE_OK;
      if (code < 0) return false;  // Netzwerkfehler – nicht auf die alten Modi ausweichen
      // Ältere Versionen kennen alwayscharge nicht, dafür pv/minpv
      return post(index, always ? "/mode/minpv" : "/mode/pv") == HTTP_CODE_OK;
    }
    default:
      return false;
  }
}

static bool setBoost(uint8_t index, bool on) {
  return post(index, on ? "/batteryboost/1" : "/batteryboost/0") == HTTP_CODE_OK;
}

static bool setVehicle(uint8_t index, const char* name) {
  if (name[0]) {
    const String path = "/vehicle/" + urlEncode(name);
    return post(index, path.c_str()) == HTTP_CODE_OK;
  }
  const int code = httpRequest(baseUrl[index] + "/vehicle", "DELETE", nullptr);
  log_i("DELETE %s/vehicle -> %d", baseUrl[index].c_str(), code);
  return code == HTTP_CODE_OK;
}

static bool setLimit(uint8_t index, bool energy, float value) {
  char path[32];
  if (energy)
    snprintf(path, sizeof(path), "/limitenergy/%.1f", value);
  else
    snprintf(path, sizeof(path), "/limitsoc/%d", (int)lroundf(value));
  return post(index, path) == HTTP_CODE_OK;
}

static bool setCo2(uint8_t index, Co2Request request, uint32_t session) {
  // Derselbe Endpunkt setzt auch Preisgrenzen. Niemals auf Basis eines alten Zustands schreiben.
  if (millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS || !poll() ||
      millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS)
    return false;
  const EvccState& s = shared[index];  // nur dieser Task schreibt shared
  char path[32];
  return co2::prepareWrite(path, sizeof(path), s.co2Limit, request.before, request.value) &&
         allowTouchDispatch(session) &&  // die Abfrage kann bis nach der Sperre dauern
         post(index, path) == HTTP_CODE_OK;
}

static bool setPrice(uint8_t index, const PriceRequest& request, uint32_t session) {
  // Wie bei der CO2-Grenze: erst neu abfragen, damit nichts überschrieben wird, was jemand anders gesetzt hat
  if (millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS || !poll() ||
      millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS)
    return false;
  const EvccState& s = shared[index];  // nur dieser Task schreibt shared
  char path[32];
  if (!pricelimit::prepareWrite(path, sizeof(path), s.priceLimit, request.before, request.milli) ||
      !allowTouchDispatch(session))  // die Abfrage kann bis nach der Sperre dauern
    return false;
  if (request.milli != pricelimit::NONE) return post(index, path) == HTTP_CODE_OK;
  const int code = httpRequest(baseUrl[index] + path, "DELETE", nullptr);
  log_i("DELETE %s%s -> %d", baseUrl[index].c_str(), path, code);
  return code == HTTP_CODE_OK;
}

static bool setPhases(uint8_t index, PhasesRequest request, uint32_t session) {
  // Für genau diesen Ladepunkt Fähigkeit und unveränderte Einstellung erneut prüfen.
  if (millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS || !poll() ||
      millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS)
    return false;
  const EvccState& s = shared[index];  // nur dieser Task schreibt shared
  char path[16];
  return s.valid && phases::prepareWrite(path, sizeof(path), s.phaseSelection, request.before, request.value) &&
         allowTouchDispatch(session) &&  // die Abfrage kann bis nach der Sperre dauern
         post(index, path) == HTTP_CODE_OK;
}

static bool setPlan(uint8_t index, const PlanRequest& request, uint32_t session) {
  if (millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS || !poll() ||
      millis() - request.requestedMs >= MODE_CONFIRM_TIMEOUT_MS)
    return false;
  const EvccState& s = shared[index];  // nur dieser Task schreibt shared
  char path[48];
  if (strcmp(s.vehicleName, request.vehicle) ||  // inzwischen ein anderes Auto: der Plan galt nicht ihm
      !chargeplan::prepareWrite(path, sizeof(path), s.plan, request.before, request.target, time(nullptr)) ||
      !allowTouchDispatch(session))  // die Abfrage kann bis nach der Sperre dauern
    return false;
  const String url =
      (request.target.soc ? serverUrl + "/api/vehicles/" + urlEncode(request.vehicle) : baseUrl[index]) + path;
  const char* method = request.target.time ? "POST" : "DELETE";
  const int code = httpRequest(url, method, nullptr);
  log_i("%s %s -> %d", method, url.c_str(), code);
  return code == HTTP_CODE_OK;
}

#endif
static void task(void*) {
  uint32_t lastPoll = 0;
  uint32_t nextSolar = 0;  // 0 = beim nächsten Durchlauf
#ifdef GARAGE_ETH2RO
  uint32_t previous = 0;
  bool fresh = false;
#endif
  for (;;) {
#ifndef GARAGE_ETH2RO
    for (int c = 0; c < (int)Command::Count; c++) {
      for (uint8_t i = 0; i < lpCount; i++) {
        const auto dispatch = [&](auto member, auto call) {
          Slot& slot = slots[c][i];
          xSemaphoreTake(lock, portMAX_DELAY);
          const uint32_t id = slot.wantedId;
          if (!id) {
            xSemaphoreGive(lock);
            return;
          }
          const uint32_t session = slot.session;
          const auto value = payloads[i].*member;
          slot.wantedId = 0;
          xSemaphoreGive(lock);

          bool ok = false;
          if (WiFi.status() == WL_CONNECTED && allowTouchDispatch(session)) {
            ok = call(value, session);
            lastPoll = 0;  // sofort neuen Zustand holen
          }
          xSemaphoreTake(lock, portMAX_DELAY);
          slot.done.id = id;
          slot.done.result = ok ? CommandResult::Ok : CommandResult::Failed;
          slot.done.doneMs = millis();
          xSemaphoreGive(lock);
        };
        switch ((Command)c) {
          case Command::Mode:
            dispatch(&Payloads::mode, [&](ChargeMode value, uint32_t) { return setMode(i, value); }); break;
          case Command::Boost:
            dispatch(&Payloads::boost, [&](bool value, uint32_t) { return setBoost(i, value); }); break;
          case Command::Vehicle:
            dispatch(&Payloads::vehicle, [&](const VehicleRequest& value, uint32_t) { return setVehicle(i, value.name); }); break;
          case Command::Limit:
            dispatch(&Payloads::limit, [&](const LimitRequest& value, uint32_t) { return setLimit(i, value.energy, value.value); }); break;
          case Command::Co2:
            dispatch(&Payloads::co2, [&](const Co2Request& value, uint32_t session) { return setCo2(i, value, session); }); break;
          case Command::Price:
            dispatch(&Payloads::price, [&](const PriceRequest& value, uint32_t session) { return setPrice(i, value, session); }); break;
          case Command::Phases:
            dispatch(&Payloads::phases, [&](const PhasesRequest& value, uint32_t session) { return setPhases(i, value, session); }); break;
          case Command::Plan:
            dispatch(&Payloads::plan, [&](const PlanRequest& value, uint32_t session) { return setPlan(i, value, session); }); break;
          default: break;
        }
      }
    }
    if (WiFi.status() == WL_CONNECTED && (lastPoll == 0 || millis() - lastPoll >= POLL_INTERVAL_MS)) {
      lastPoll = millis() | 1;
      poll();
    }
    // Stundenwerte nur, wenn die Solarseite eingeschaltet ist; wird sie es später, sofort
    if (!settings::get().solarViews.enabled) {
      nextSolar = 0;
    } else if (WiFi.status() == WL_CONNECTED && (nextSolar == 0 || (int32_t)(millis() - nextSolar) >= 0)) {
      nextSolar = (millis() + (fetchSolar() ? SOLAR_INTERVAL_MS : SOLAR_RETRY_MS)) | 1;
    }
#else
    const uint32_t link = eth2ro::link.snapshot();
    if (previous != link) {
      previous = link;
      lastPoll = nextSolar = 0;
      fresh = false;
    }
    if (eth2ro::Link::ready(link)) {
      if (!lastPoll || millis() - lastPoll >= POLL_INTERVAL_MS) {
        lastPoll = millis() | 1;
        fresh = poll(link);
      }
      if (!settings::get().solarViews.enabled) nextSolar = 0;
      else if (fresh && (!nextSolar || (int32_t)(millis() - nextSolar) >= 0))
        nextSolar = (millis() + (fetchSolar(link) ? SOLAR_INTERVAL_MS : SOLAR_RETRY_MS)) | 1;
    }
#endif
    vTaskDelay(pdMS_TO_TICKS(100));
  }
}

void evcc::begin(bool (*authorize)(uint32_t)) {
#ifndef GARAGE_ETH2RO
  allowTouchDispatch = authorize;
#else
  (void)authorize;
#endif
  const Settings& s = settings::get();
  const String server = "http://" + s.evccHost + ":" + String(s.evccPort);
  serverUrl = server;
  lpCount = s.loadpointCount;

  // Ein Abruf für alle Ladepunkte; fehlt einer in evcc, steht an seiner Stelle null
  String lps;
  for (uint8_t i = 0; i < lpCount; i++) {
    lpNumber[i] = s.loadpoints[i];
#ifndef GARAGE_ETH2RO
    baseUrl[i] = server + "/api/loadpoints/" + String(s.loadpoints[i]);
#endif
    if (i) lps += ',';
    lps += s.loadpoints[i] - 1;
  }
  // Ältere evcc-Versionen liefern Akku und Netz als batterySoc, batteryPower und gridPower,
  // neuere unter battery.soc, battery.power und grid.power
  char jq[2304];
  const int jqLen = snprintf(jq, sizeof(jq),
           "{lps:[.loadpoints[%s]|if . then {title,mode,alwaysCharge,chargePower,charging,connected,chargedEnergy,"
           "chargeDuration,phasesActive,sessionEnergy,sessionSolarPercentage,vehicleName,vehicleTitle,vehicleSoc,"
           "limitSoc:(.effectiveLimitSoc // .limitSoc),vehicleLimitSoc,limitEnergy,pvAction,pvRemaining,"
           "planActive,planTime,planEnergy,planOverrun,effectivePlanTime,effectivePlanSoc,smartCostActive,smartCostNextStart,batteryBoost,minCurrent:(.effectiveMinCurrent // .minCurrent),phasesConfigured,"
           "chargerPhases1p3p,chargerSinglePhase,chargerFeatureHeating,sessionLimitSoc:.limitSoc} + "
           "with_entries(select(.key==\"smartCostLimit\" or .key==\"optimizerControlled\")) else null end],"
           "smartCostType,smartCostAvailable,green:.greenShareLoadpoints,pv:.pvPower,home:.homePower,"
           "bat:((try (if (.battery.devices|length)>0 then .battery.soc else null end) catch null) // .batterySoc),"
           "batp:((try (if (.battery.devices|length)>0 then .battery.power else null end) catch null) // .batteryPower),"
           "grid:((try .grid.power catch null) // .gridPower),prio:.prioritySoc,"
           "fc:(try [.forecast.solar.today.energy,.forecast.solar.tomorrow.energy,"
           "(if .solarAdjusted then .forecast.solar.scale else null end)] catch null),"
           "pvs:(try [.pv[]|{n:.name,t:.title,p:.power}] catch null),"
           "circuits:(try (if (.circuits|type)==\"object\" then [.circuits|to_entries[]|{n:.key,t:.value.title,pr:.value.parent,"
           "p:.value.power,a:.value.current,ap:(.value|has(\"current\")),"
           "mp:.value.maxPower,ma:.value.maxCurrent}] else null end) catch null),"
           "veh:(try [.vehicles|to_entries[]|{n:.key,t:.value.title,o:any(.value.features[]?;.==\"Offline\"),"
           "c:.value.capacity,pt:.value.plan.time,ps:.value.plan.soc}] catch []),"
           "cur:.currency,gp:%s,ver:.version}",
           lps.c_str(), gridprice::JQ);
  if (jqLen >= (int)sizeof(jq)) log_e("jq-Filter abgeschnitten (%d Zeichen)", jqLen);
  stateUrl = server + "/api/state?jq=" + urlEncode(jq);

  lock = xSemaphoreCreateMutex();
  // Netzwerk auf Kern 0, damit LVGL (loop, Kern 1) flüssig bleibt
  xTaskCreatePinnedToCore(task, "evcc", 8192, nullptr, 1, &taskHandle, 0);
}

uint8_t evcc::count() { return lpCount; }
uint8_t evcc::loadpointNumber(uint8_t index) { return index < lpCount ? lpNumber[index] : 0; }

bool evcc::latest(EvccState* out, EvccVehicles& vehicles, EvccSolar& solar, circuit::List& circuits) {
  xSemaphoreTake(lock, portMAX_DELAY);
#ifdef GARAGE_ETH2RO
  static uint32_t observedLink = 0;
  const uint32_t snapshot = eth2ro::link.snapshot();
  const bool epochChanged = observedLink != snapshot;
  observedLink = snapshot;
  if (!eth2ro::Link::ready(snapshot) || dataLink != snapshot) {
    if (epochChanged) {
      for (uint8_t i = 0; i < lpCount; ++i) out[i] = EvccState();
      vehicles = EvccVehicles();
      solar = EvccSolar();
      circuits = circuit::List();
    }
    xSemaphoreGive(lock);
    return epochChanged;
  }
  const bool changed = epochChanged || sharedVersion != readVersion;
#else
  const bool changed = sharedVersion != readVersion;
#endif
  if (changed) {
    for (uint8_t i = 0; i < lpCount; i++) out[i] = shared[i];
    vehicles = sharedVehicles;
    solar = sharedSolar;
    circuits = sharedCircuits;
    readVersion = sharedVersion;
  }
  xSemaphoreGive(lock);
  return changed;
}

#ifndef GARAGE_ETH2RO
// Veröffentlicht Nutzdaten und Metadaten zusammen unter dem Lock.
template <typename T>
static uint32_t request(Command command, uint8_t index, uint32_t session, T Payloads::*member, const T& value) {
  if (index >= lpCount) return 0;
  xSemaphoreTake(lock, portMAX_DELAY);
  Slot& slot = slots[(int)command][index];
  slot.session = session;
  payloads[index].*member = value;
  if (++nextId == 0) nextId = 1;  // 0 heißt "nichts zu tun"
  const uint32_t id = slot.wantedId = nextId;
  xSemaphoreGive(lock);
  return id;
}

uint32_t evcc::requestMode(uint8_t index, ChargeMode mode, uint32_t session) {
  return request(Command::Mode, index, session, &Payloads::mode, mode);
}

uint32_t evcc::requestBoost(uint8_t index, bool on, uint32_t session) {
  return request(Command::Boost, index, session, &Payloads::boost, on);
}

uint32_t evcc::requestVehicle(uint8_t index, const char* name, uint32_t session) {
  VehicleRequest change{};
  strlcpy(change.name, name ? name : "", sizeof(change.name));
  return request(Command::Vehicle, index, session, &Payloads::vehicle, change);
}

uint32_t evcc::requestLimit(uint8_t index, bool energy, float value, uint32_t session) {
  return request(Command::Limit, index, session, &Payloads::limit, LimitRequest{energy, value});
}

uint32_t evcc::requestCo2(uint8_t index, double before, int value, uint32_t session) {
  const Co2Request change{before, value, millis()};
  return request(Command::Co2, index, session, &Payloads::co2, change);
}

uint32_t evcc::requestPrice(uint8_t index, const pricelimit::Limit& before, int milli, uint32_t session) {
  const PriceRequest change{before, milli, millis()};
  return request(Command::Price, index, session, &Payloads::price, change);
}

uint32_t evcc::requestPhases(uint8_t index, int before, int value, uint32_t session) {
  const PhasesRequest change{before, value, millis()};
  return request(Command::Phases, index, session, &Payloads::phases, change);
}

uint32_t evcc::requestPlan(uint8_t index, const chargeplan::Plan& before, const chargeplan::Plan& target,
                           const char* vehicle, uint32_t session) {
  PlanRequest change{before, target, "", millis()};
  strlcpy(change.vehicle, vehicle, sizeof(change.vehicle));
  return request(Command::Plan, index, session, &Payloads::plan, change);
}

CommandStatus evcc::status(Command command, uint8_t index) {
  if (index >= lpCount) return CommandStatus();
  xSemaphoreTake(lock, portMAX_DELAY);
  const CommandStatus done = slots[(int)command][index].done;
  xSemaphoreGive(lock);
  return done;
}

#endif
uint32_t evcc::stackFree() { return taskHandle ? uxTaskGetStackHighWaterMark(taskHandle) : 0; }

evcc::Diagnostics evcc::diagnostics() {
  if (!lock) return Diagnostics();
  xSemaphoreTake(lock, portMAX_DELAY);
  const Diagnostics d = diag;
  xSemaphoreGive(lock);
  return d;
}
