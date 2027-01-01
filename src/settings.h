#pragma once

#include <Arduino.h>

#include "config.h"
#include "pv_scaling.h"
#include "screen_schedule.h"
#include "solar_views.h"
#include "timezones.h"

struct Settings {
  String evccHost;
  uint16_t evccPort;
  uint8_t loadpoints[MAX_LOADPOINTS];  // Nummern 1-basiert, wie in der evcc-API
  uint8_t loadpointCount;              // ≥ 1; bei mehreren wird zwischen ihnen gewischt
  float latitude;
  float longitude;
  uint8_t rotation;   // 0–3 (× 90°)
  uint8_t theme;      // 0 = automatisch, 1 = hell, 2 = dunkel
  bool seasonDeco;    // Weihnachtszeit (1. Advent bis 27. Dezember): Schnee, Lichterkette, Rentierschlitten; ab Werk an
  uint16_t decoYear;  // Jahr, in dem die Frage nach der Weihnachtsdeko erledigt ist (beantwortet oder zu oft übergangen)
  uint16_t decoOffYear;  // am Display mit „Ausschalten“ beantwortet: seasonDeco ist nur bis zum Ende dieser Weihnachtszeit aus; 0 = nein
  uint8_t screenTimeoutMin;  // 0 = Bildschirm immer an
  bool keepScreenOnWhileCharging;
  bool firmwareInfo = false;
  screen::Window screenWindow;
  bool autoUpdate;           // neue Firmware selbst installieren
  bool dailyUpdateCheck;     // Firmware alle 24 statt alle 6 Stunden prüfen
  bool boostButton;          // Akku-Anzeige oben schaltet im Modus Smart Battery Boost
  uint8_t brightnessPct;     // Helligkeit 10–100 %
  bool vehicleSwitch;        // Fahrzeugzeile antippen wechselt das Fahrzeug
  bool chargeLimit;          // Ladelimit neben der Fahrzeugzeile anzeigen und per Antippen einstellen
  bool touchPinSetup;        // Touch-PIN am Display einrichten erlauben; eine gesetzte PIN gilt unabhängig davon
  bool phaseSwitch;          // Phasenwahl (Auto/1P/3P) in den Lade-Einstellungen am Display
  bool chargePlan;           // Ladeplan (Abfahrt und Ladeziel) in den Lade-Einstellungen am Display
  uint16_t planMinute;       // zuletzt am Display gespeicherter Plan als Vorschlag: Abfahrt in Minuten seit Mitternacht
  uint8_t planSoc, planEnergy;  // … und Ladeziel in Prozent bzw. kWh
  bool loadManagement;       // Stromkreise aus dem evcc-Lastmanagement als eigene Seite anzeigen
  uint8_t loadpointTile[3];  // Kacheln bei angestecktem Fahrzeug, von links nach rechts
  bool fixedSessionTiles = false;
  SolarSettings solarViews;
  bool loadpointOverview = false;
  pv::Peaks solarPeaks = {}; // optionale Nennleistung je evcc-Zähler, gemeinsam für beide Solarseiten
  uint32_t backlightHz;      // Taktung der Hintergrundbeleuchtung ab dem Start: Schalter „Dimmen mit langsamer Taktung“ oder /backlight?hz=…&save=1 (#21)
  uint8_t language;          // Sprache der Oberfläche, siehe Lang in lang.h; ein Wechsel wirkt nach dem Neustart
  const timezones::Zone* timeZone;  // Zeitzone für die Anzeige lokaler Uhrzeiten
  String hostname;           // Name im Heimnetz: <name>.local, Geräteliste des Routers, OTA (#47)
  String password;           // schützt Weboberfläche und OTA (Benutzer "admin"); leer = offen
};

namespace settings {
void load();
// "1, 3" → {1, 3}; ungültige und doppelte Nummern fallen weg, leer → Ladepunkt 1
void parseLoadpoints(const char* text, Settings& s);
// "Küche 2" → "kueche-2": nur a–z, 0–9 und Bindestrich, höchstens MAX_HOSTNAME_LEN Zeichen; leer → ""
String cleanHostname(const String& text);
// {1, 3} → "1,3"
String loadpointsText(const Settings& s);
void save();
// Nur den zuletzt eingestellten Ladeplan sichern
void savePlan();
Settings& get();
}  // namespace settings
