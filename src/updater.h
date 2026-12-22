#pragma once

#include <Arduino.h>

// Automatische Updates: prüft regelmäßig update.json auf der Projektseite (GitHub Pages)
// und installiert neue Firmware, wenn das Display gerade nicht gebraucht wird.
// Startet die neue Firmware nicht sauber, kehrt der Bootloader zur alten zurück.
namespace updater {
#ifdef GARAGE_WAVESHARE_P4_86
constexpr bool usesProjectFeed = false;
#else
constexpr bool usesProjectFeed = true;
#endif

enum class Event : uint8_t { None, Installing, Done, Failed };

void begin();
// Im loop aufrufen. idle: niemand bedient das Display und es wird nicht geladen.
Event loop(bool idle);
void checkNow();
// Installiert eine bekannte neuere Version sofort, auch ohne Leerlauf und ohne automatische Updates
void installNow();
// Läuft gerade eine Prüfung oder Installation?
bool working();
// Laufende Firmware sofort als gut markieren (sonst nach UPDATE_CONFIRM_MS mit WLAN)
void confirm();
const char* availableVersion();  // "" = aktuell
String status();
// Hinweis für /update und /diag, wenn eine installierte Version danach nicht lief; sonst leer
String failureNote();
}  // namespace updater
