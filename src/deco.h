#pragma once

#include <lvgl.h>

// Saisonale Deko: zur Weihnachtszeit (1. Advent bis 27. Dezember, Einstellung „Saisonale Deko“, ab Werk an)
// fällt Schnee hinter den Inhalten, auf Kacheln und Modusleiste liegt Schnee, oben hängt eine bunte
// Lichterkette, Blitz und Sonne tragen eine Mütze, der höchste Solarbalken einen Stern, und beim Ladestart
// fliegt ein Rentierschlitten durchs Bild. Farben mit Bedeutung und die Bedienung bleiben unverändert.
// Die Grafiken stehen als Masken in deco_assets.c (tools/gen_deco.py), die Schneehauben entstehen zur Laufzeit.
namespace deco {
enum class Cap { None, Tile, Pill };

// Ebene für Schnee und Schlitten: als erstes Kind des Bildschirms anlegen, damit sie hinter allem liegt
void createBack(lv_obj_t* screen);
// Lichterkette: nach den Inhalten anlegen, damit sie darüber hängt (Auswahlfenster kommen danach)
void createFront(lv_obj_t* screen);
// Text ohne eigenen Hintergrund: Flocken ziehen dahinter vorbei, statt ihn zu berühren
void avoid(lv_obj_t* obj);
// Fläche mit eigenem Hintergrund, verdeckt Flocken; auf Kacheln und Modusleiste liegt eine Schneehaube
void cover(lv_obj_t* obj, Cap cap = Cap::None);
// Symbol neben der großen Zahl: Blitz und Sonne bekommen eine Mütze (so deckend wie das Symbol)
void hat(lv_obj_t* icon);
// Objekt, das mit der Deko über seinen Rand hinaus zeichnet (Stern über dem Tagesverlauf)
void extend(lv_obj_t* obj, int px);

void setEnabled(bool on);
bool enabled();
void setNight(bool night);
// Animiert wird nur bei eingeschaltetem Bildschirm, sichtbarer Hauptseite und ohne Auswahlfenster
void setAwake(bool awake);
void setCovered(bool covered);
// Lichterkette: Lauflicht beim Laden, umso schneller, je mehr Leistung; sonst sanftes Funkeln
void setCharging(bool charging, float kw);
// Rentierschlitten fliegt einmal quer über den Bildschirm, mittig auf Höhe laneY
void fly(int laneY);
// Schlitten samt Funken verschwindet (andere Seite)
void land();
// Stern über einem Balken; (x, y) ist seine Mitte
void drawStar(lv_layer_t* layer, int x, int y);
}  // namespace deco
