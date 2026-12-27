#pragma once

#include "evcc_client.h"
#include "config.h"

struct UiView;

namespace preview {
// Liste der Beispielzustände, getrennt durch "|"
extern const char* const NAMES;
// Füllt einen Beispielzustand zum Prüfen der Oberfläche ohne echtes Auto.
// false, wenn es den Namen nicht gibt. stale: Daten als veraltet anzeigen.
// fixedTiles meldet nur die E57-Testzustände.
bool scene(const char* name, EvccState& p, bool& stale, bool* fixedTiles = nullptr);
// Beispielzustände der Solarseite (Namen beginnen mit "pv"): füllt dazu Stundenwerte, Anlagen und
// die Stunde, zu der der Zustand passt. false, wenn es den Namen nicht gibt.
bool solarScene(const char* name, EvccState& p, EvccSolar& solar, int8_t& hour);

enum class OverviewScene { None, Reported, MissingPower };
OverviewScene overviewScene(const char* name);
// Set up an isolated, read-only view; leave ordinary views alone.
bool renderOverview(OverviewScene scene, UiView& view);

class Session {
 public:
  void begin(uint32_t now, OverviewScene scene, bool fixedTiles = false) {
    started_ = now;
    running_ = true;
    overview_ = scene;
    fixedTiles_ = fixedTiles;
  }
  void end() {
    running_ = false;
    overview_ = OverviewScene::None;
    fixedTiles_ = false;
  }
  bool active(uint32_t now) const { return running_ && now - started_ < PREVIEW_DURATION_MS; }
  bool expired(uint32_t now) const { return running_ && !active(now); }
  OverviewScene overview(uint32_t now) const { return active(now) ? overview_ : OverviewScene::None; }
  void applySessionTiles(uint32_t now, UiView& view) const;

 private:
  uint32_t started_ = 0;
  bool running_ = false;
  bool fixedTiles_ = false;
  OverviewScene overview_ = OverviewScene::None;
};
}  // namespace preview
