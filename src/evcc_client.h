#pragma once

#include <Arduino.h>
#include "circuit_capacity.h"
#include "pv_scaling.h"

#include "charge_plan.h"
#include "co2_limit.h"
#include "price_limit.h"
#include "grid_price.h"
#include "phase_selection.h"

// Die drei regulären Modustasten. evcc ab 0.316 kennt intern nur off/smart/now:
//   Smart  = smart + "immer laden" aus  → nur Sonnenüberschuss (heißt in evcc genauso)
//   Slow   = smart + "immer laden" an   → mindestens Mindestleistung, mehr bei Sonne
//   Fast   = now                        → volle Leistung
// Off steht für den separaten Stopp, None für einen unbekannten Modus.
enum class ChargeMode : uint8_t { None, Smart, Slow, Fast, Off };

#define VEHICLE_NAME_LEN 48  // interner Name eines Fahrzeugs in evcc, mit Abschluss
#define MAX_VEHICLES 16      // mehr Fahrzeuge lassen sich nicht durchtippen

struct EvccState {
  bool valid = false;
  bool missing = false;     // evcc kennt die eingestellte Ladepunkt-Nummer nicht
  uint32_t updatedMs = 0;
  uint32_t polledMs = 0;    // Start der Abfrage, aus der dieser Zustand stammt

  char title[32] = "";
  ChargeMode mode = ChargeMode::None;

  float chargePower = 0;    // W
  bool charging = false;
  bool connected = false;
  bool hasChargePower = false;
  bool hasCharging = false;
  bool hasConnected = false;
  bool heating = false;     // Heizgerät (z. B. Wärmepumpe): "Ladestand" ist eine Temperatur
  enum : uint8_t { SessionEnergy = 1, SessionDuration = 2, SessionSolar = 4 };
  uint8_t sessionTileFields = 0;  // gemeldete, gültige Werte für die festen Kacheln
  float chargedEnergy = 0;  // Wh (aktuelle Sitzung)
  uint32_t chargeDuration = 0;  // s
  int phasesActive = 0;
  phases::Selection phaseSelection;
  float sessionSolarPct = 0;  // 0..100
  float greenShare = -1;      // 0..1, aktueller Sonnenanteil der Ladeleistung
  float vehicleSoc = 0;       // %, bei Heizgeräten die Temperatur in °C
  float limitSoc = 0;         // %, Ladelimit des Ladepunkts (0 = keins), bei Heizgeräten die Zieltemperatur
  float vehicleLimitSoc = 0;  // %, im Fahrzeug eingestelltes Limit (0 = unbekannt)
  float limitEnergy = 0;      // kWh, Energielimit dieser Ladung (0 = keins)
  // evcc kennt den Ladestand des Fahrzeugs: das Ladelimit gilt in Prozent. Sonst (Fahrzeug ohne
  // Schnittstelle, Gastfahrzeug) lässt sich die Ladung nur über die Energie in kWh begrenzen.
  bool socBased = false;
  bool explicitLimitSoc100 = false;  // Rohes Sitzungslimit aus evcc, nicht das berechnete Limit
  char vehicleName[VEHICLE_NAME_LEN] = "";  // interner Name in evcc (leer = Gastfahrzeug)
  char vehicleTitle[32] = "";
  char pvAction[12] = "";
  uint32_t pvRemaining = 0;   // s
  bool planActive = false;
  chargeplan::Plan plan;      // einmaliger Plan, am Display einstellbar
  chargeplan::Plan nextPlan;  // danach lädt evcc als Nächstes, auch ein wiederkehrender
  uint32_t planOverrun = 0;   // s, um die das Ziel nach evccs Rechnung zu spät erreicht wird
  bool smartCostActive = false;
  bool smartCostCo2 = false;  // die Grenze gilt für CO2 statt für den Preis
  uint32_t smartCostIn = 0;   // s bis zum nächsten Zeitfenster unter der Grenze laut evcc (0 = keins bekannt)
  pricelimit::Limit priceLimit;  // Preisgrenze, nur bei einem Preistarif
  co2::Limit co2Limit;       // g/kWh, -1 = nicht gesetzt; 0 ist ein gültiger Wert
  bool hasBoost = false;      // evcc kennt Battery Boost
  bool batteryBoost = false;  // Hausakku hilft im Modus Smart beim Laden

  // Hausdaten – damit man ohne Fahrzeug sieht, ob sich Anstecken gerade lohnt
  float pvPower = -1;         // W, -1 = keine PV-Anlage bekannt
  float homePower = 0;        // W, Verbrauch im Haus ohne Ladepunkte
  float batterySoc = -1;      // %, -1 = kein Hausakku
  float batteryPower = 0;     // W wie in evcc: + = Akku entlädt, − = Akku lädt
  float prioritySoc = 0;      // %, bis hierhin geht die Sonne zuerst in den Hausakku (0 = Fahrzeug zuerst)
  float gridPower = 0;        // W wie in evcc: + = Netzbezug, − = Einspeisung
  bool hasGrid = false;       // evcc kennt die Netzleistung
  gridprice::Price gridPrice; // aktueller Netzstrompreis
  float minChargePower = 0;   // W, ab diesem Überschuss startet Smart (Mindeststrom × Phasen × 230 V)
  float solarToday = -1;      // Wh, Solarprognose für den Rest des Tages (-1 = keine Prognose)
  float solarTomorrow = -1;   // Wh, Solarprognose für morgen
  float solarScale = 1;       // Faktor, mit dem evcc die Prognose an die echte Erzeugung anpasst; schon eingerechnet

  bool showSolarRest(bool hasHistory) const {
    return solarToday >= 0 && (solarToday >= 100 || !hasHistory);
  }
};

// Solarseite: Erzeugung je Stunde und je Anlage. Die Stundenwerte liefert evcc unter
// /api/history/energy (neuere Versionen); ohne sie bleibt valid false und die Seite zeigt nur,
// was der normale Zustand hergibt.
constexpr size_t MAX_PV_PLANTS = pv::MAX_PLANTS;
struct EvccSolar {
  bool valid = false;             // Stundenwerte von heute liegen vor
  float hourEnergy[24] = {};      // kWh, je Stunde heute erzeugt (alle Anlagen)
  float hourForecast[24] = {};    // kWh, Prognose je Stunde heute
  float today = 0;                // kWh, heute bisher erzeugt
  float forecastToday = 0;        // kWh, Prognose für den ganzen Tag
  unsigned plantTotal = 0;        // PV-Anlagen in evcc
  uint8_t plantCount = 0;         // Zeilen in plantTitle/plantPower; bei mehr Anlagen fasst die letzte den Rest zusammen
  char plantTitle[MAX_PV_PLANTS][24] = {};
  pv::MeterId plantId[MAX_PV_PLANTS] = {};  // evcc-Zählername; leer bei fehlender ID bzw. Sammelzeile
  float plantPower[MAX_PV_PLANTS] = {};  // W
};

// In evcc angelegte Fahrzeuge (für den Wechsel per Antippen) – gelten für alle Ladepunkte
struct EvccVehicles {
  uint8_t count = 0;
  char names[MAX_VEHICLES][VEHICLE_NAME_LEN] = {};
  char titles[MAX_VEHICLES][32] = {};
  bool offline[MAX_VEHICLES] = {};  // evcc bekommt von diesem Fahrzeug keinen Ladestand
};

enum class CommandResult : uint8_t { None, Ok, Failed };
enum class Command : uint8_t { Mode, Boost, Vehicle, Limit, Co2, Price, Phases, Plan, Count };

// Zuletzt ausgeführter Befehl einer Art an einem Ladepunkt
struct CommandStatus {
  uint32_t id = 0;  // Nummer aus request…(), 0 = noch keiner
  CommandResult result = CommandResult::None;
  uint32_t doneMs = 0;  // Zeitpunkt, zu dem evcc geantwortet hat
};

// Verlauf der Abfragen seit dem Start (für die Diagnose)
struct EvccDiagnostics {
  char version[24] = "";    // evcc-Version, leer = unbekannt
  uint32_t polls = 0;       // Abfragen des Zustands
  uint32_t failed = 0;      // davon ohne brauchbare Antwort
  int lastCode = 0;         // HTTP-Code der letzten Abfrage, negativ = Netzwerkfehler, 0 = noch keine
  uint32_t lastDurationMs = 0;
  uint32_t maxDurationMs = 0;
  uint32_t lastOkMs = 0;    // millis() der letzten brauchbaren Antwort, 0 = noch keine
};

// Ladepunkte werden über ihre Position in den Einstellungen angesprochen (0 … count()-1)
namespace evcc {
using Diagnostics = EvccDiagnostics;
void begin(bool (*allowTouchDispatch)(uint32_t session));
uint8_t count();
uint8_t loadpointNumber(uint8_t index);
// Kopiert den neuesten Zustand aller Ladepunkte, die Fahrzeugliste, Solar- und Stromkreisdaten,
// sofern sich seit dem letzten Aufruf etwas geändert hat; dann true.
bool latest(EvccState* out, EvccVehicles& vehicles, EvccSolar& solar, circuit::List& circuits);
// Befehle laufen im Netzwerk-Task; je Art und Ladepunkt zählt nur der zuletzt angefragte.
// Rückgabe: Nummer der Anfrage, zum Abgleich mit status().
uint32_t requestMode(uint8_t index, ChargeMode mode, uint32_t session);
uint32_t requestBoost(uint8_t index, bool on, uint32_t session);
// Fahrzeug am Ladepunkt setzen (leerer Name = Gastfahrzeug / Zuordnung lösen)
uint32_t requestVehicle(uint8_t index, const char* name, uint32_t session);
// Ladelimit setzen: in Prozent (limitsoc) oder als Energie dieser Ladung in kWh (limitenergy, 0 = keins)
uint32_t requestLimit(uint8_t index, bool energy, float value, uint32_t session);
uint32_t requestCo2(uint8_t index, double before, int value, uint32_t session);
// Preisgrenze in Tausendsteln der Hauptwährung, pricelimit::NONE = entfernen
uint32_t requestPrice(uint8_t index, const pricelimit::Limit& before, int milli, uint32_t session);
uint32_t requestPhases(uint8_t index, int before, int value, uint32_t session);
// Ladeplan setzen (target.time = 0 entfernt ihn); vehicle = Fahrzeug, für das er am Display eingestellt wurde
uint32_t requestPlan(uint8_t index, const chargeplan::Plan& before, const chargeplan::Plan& target, const char* vehicle,
                     uint32_t session);
CommandStatus status(Command command, uint8_t index);
// Kleinster bisher freier Stack des Netzwerk-Tasks in Byte (für /diag)
uint32_t stackFree();
// Für die Diagnose: evcc-Version und wie die Abfragen laufen
Diagnostics diagnostics();
}  // namespace evcc
