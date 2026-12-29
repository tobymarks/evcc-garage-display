#pragma once

#include "evcc_client.h"
#include "config.h"
#include "loadpoint_overview.h"

namespace touchpin { class Gate; }
struct lv_indev_t;

struct UiView {
  EvccState state;
  bool wifiConnected = false;
  bool stale = true;                    // keine aktuellen Daten von evcc
  bool readOnly = false;                // Vorschau, keine reale Bedienung
  bool overview = false;
  overview::Row overviewRows[overview::ROWS];
  ChargeMode pendingMode = ChargeMode::None;
  const char* flash = nullptr;          // kurzzeitige Fehlermeldung
  char clock[6] = "";
  char lastUpdate[6] = "";              // Uhrzeit der letzten evcc-Daten
  uint8_t page = 0;                     // angezeigter Ladepunkt
  uint8_t loadpoint = 0;                // Index in den Einstellungen, ohne Solarseite
  uint8_t pageCount = 1;                // > 1: Punkte unten, wischen zum Wechseln
  bool boostButton = false;             // Akku-Anzeige schaltet Battery Boost (Einstellung)
  int8_t pendingBoost = -1;             // angefragter Boost (0/1), bis evcc ihn bestätigt
  bool pendingVehicle = false;          // Fahrzeugwechsel angefragt, bis evcc ihn bestätigt
  char pendingVehicleTitle[32] = "";
  bool hasVehicles = false;             // in evcc sind Fahrzeuge angelegt – die Fahrzeugzeile lässt sich antippen
  bool vehicleSwitch = true;            // Fahrzeugwechsel per Antippen erlaubt (Einstellung)
  bool limitButton = false;             // Ladelimit neben dem Fahrzeug zeigen und einstellen (Einstellung)
  uint8_t loadpointTile[3] = {LP_TILE_ENERGY, LP_TILE_DURATION, LP_TILE_SOLAR};
  bool fixedSessionTiles = false;
  float pendingLimit = -1;              // angefragtes Ladelimit (% bzw. kWh), bis evcc es bestätigt; -1 = keins
  bool co2Button = false;
  bool pendingCo2 = false;
  bool priceButton = false;
  bool pendingPrice = false;
  bool phasesButton = false;            // Phasenwahl in den Lade-Einstellungen (Einstellung)
  bool pendingPhases = false;
  bool planButton = false;              // Ladeplan in den Lade-Einstellungen und in der Statuszeile (Einstellung)
  bool pendingPlan = false;
  uint16_t planMinute = chargeplan::DEFAULT_MINUTE;  // Vorschlag für einen neuen Plan
  uint8_t planSoc = chargeplan::DEFAULT_SOC;
  uint8_t planEnergy = chargeplan::DEFAULT_ENERGY;
  int64_t now = 0;                      // Unixzeit, 0 = Uhrzeit unbekannt
  bool pinSetup = false;                // Titel antippen richtet eine Touch-PIN ein (Einstellung)
  bool firmwareInfo = false;
  bool firmwareInfoPreview = false;  // test-only, honored only in a read-only view
  // Auf der Solarseite liefert state nur die Hausdaten
  bool solar = false;
  bool loadManagement = false;
  uint8_t solarBig = 0;                 // Bausteine der Solarseite (Einstellung): SOLAR_BIG_…, SOLAR_MID_…, SOLAR_TILE_…
  uint8_t solarMid = 0;
  uint8_t solarTile[3] = {0, 1, 2};
  EvccSolar solarData;
  circuit::List circuits;
  const pv::Peaks* solarPeaks = nullptr;
  int8_t hour = -1;                     // aktuelle Stunde in Ortszeit, -1 = Uhrzeit unbekannt
};

namespace ui {
using ModeCallback = void (*)(ChargeMode);
using Callback = void (*)();
using SwipeCallback = void (*)(int delta);  // +1 = nächster, -1 = vorheriger Ladepunkt
// Ladelimit gewählt: in Prozent oder (energy) als Energie dieser Ladung in kWh, 0 = kein Limit
using LimitCallback = void (*)(bool energy, float value);
using Co2Callback = void (*)(double before, int value);
// Preisgrenze gespeichert: Tausendstel der Hauptwährung oder pricelimit::NONE
using PriceCallback = void (*)(const pricelimit::Limit& before, int milli);
// Ladeplan gespeichert; target.time = 0 entfernt ihn
using PlanCallback = void (*)(const chargeplan::Plan& before, const chargeplan::Plan& target);
using PhasesCallback = void (*)(uint8_t loadpoint, int before, int value);

void begin(ModeCallback onMode, Callback onSettingsRequested, SwipeCallback onSwipe, Callback onBoost = nullptr,
           Callback onVehicle = nullptr, LimitCallback onLimit = nullptr, Co2Callback onCo2 = nullptr,
           PhasesCallback onPhases = nullptr, PriceCallback onPrice = nullptr,
           PlanCallback onPlan = nullptr);
// Auswahl des Ladelimits öffnen bzw. schließen (öffnet sich sonst per Antippen des Limits)
void showLimitPicker(bool show);
void setNight(bool night);
// Erster von LVGL verarbeiteter Touch-Punkt, noch in Panelkoordinaten.
void notePointerDown(lv_indev_t* input, int x, int y);
// Saisonale Deko (deco.h) zeigen; ob gerade Saison und sie eingeschaltet ist, entscheidet main
void setDeco(bool on);
// Bildschirm an: nur dann laufen die Animationen der Deko
void setAwake(bool awake);
// Am gezeigten Ladepunkt hat das Laden eben begonnen: Mit der Deko fliegt einmal der Rentierschlitten durchs Bild
void chargeStarted();
// Weihnachtsgruß über der Deko: „Frohe Weihnachten!“ mit der Frage, ob sie bis zum Saisonende bleiben soll.
// false, wenn das gerade nicht geht (Deko aus, Hinweisbildschirm, Auswahl offen). Ohne Antwort schließt er sich
// nach einer Minute oder beim Antippen daneben; „Ausschalten“ nimmt die Deko sofort weg, „Behalten“ schickt den Schlitten los.
using DecoCallback = void (*)(bool keep);
bool askDeco();
void closeDecoAsk();
bool decoAskOpen();
// Antwort auf den Weihnachtsgruß (nicht beim Schließen ohne Antwort)
void onDecoAnswer(DecoCallback cb);
void render(const UiView& view);

// Vollbild-Hinweis (WLAN-Einrichtung, Verbindungsaufbau, Update …)
void showMessage(const char* icon, const char* title, const char* text);
void showMain();
void setTouchPin(touchpin::Gate* gate);
void updateTouchPin();
bool pinDialogOpen();
// Antippen des Hinweisbildschirms (z. B. um die Einstellungen abzubrechen)
void onMessageTap(Callback cb);
// Überschuss in W, so gerechnet wie auf Ladepunkt- und Solarseite
float surplusPower(const EvccState& s);
}  // namespace ui
