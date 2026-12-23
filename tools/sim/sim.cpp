// Rendert die Oberfläche auf dem Rechner – für Screenshots der Website und zum Prüfen von
// Layoutänderungen ohne Gerät. Aufruf über tools/sim/render.sh
#include <lvgl.h>

#include <string>

#include "icons.h"
#include "lang.h"
#include "preview.h"
#include "ui.h"

static constexpr int W = 480, H = 480;
static uint16_t fb[W * H];
static uint32_t now = 60000;  // nach dem Start, damit "Verbinde …" nicht erscheint

uint32_t millis() { return now; }

static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  const uint16_t* src = (const uint16_t*)px;
  for (int y = a->y1; y <= a->y2; y++)
    for (int x = a->x1; x <= a->x2; x++) fb[y * W + x] = *src++;
  lv_display_flush_ready(d);
}

static void writeBmp(const std::string& path) {
  FILE* f = fopen(path.c_str(), "wb");
  const uint32_t row = W * 3, size = 54 + row * H;
  uint8_t h[54] = {'B', 'M'};
  memcpy(h + 2, &size, 4);
  h[10] = 54;
  h[14] = 40;
  const int32_t w = W, hh = -H;  // von oben nach unten
  memcpy(h + 18, &w, 4);
  memcpy(h + 22, &hh, 4);
  h[26] = 1;
  h[28] = 24;
  fwrite(h, 1, 54, f);
  for (int i = 0; i < W * H; i++) {
    const uint16_t c = fb[i];
    const uint8_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
    const uint8_t px[3] = {(uint8_t)((b << 3) | (b >> 2)), (uint8_t)((g << 2) | (g >> 4)),
                           (uint8_t)((r << 3) | (r >> 2))};
    fwrite(px, 1, 3, f);
  }
  fclose(f);
}

// Sichtbare Beschriftung suchen, die mit text beginnt, und die Taste dazu auslösen
static bool click(lv_obj_t* obj, const char* text) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return false;
  if (lv_obj_check_type(obj, &lv_label_class) && !strncmp(lv_label_get_text(obj), text, strlen(text))) {
    while (obj && !lv_obj_has_flag(obj, LV_OBJ_FLAG_CLICKABLE)) obj = lv_obj_get_parent(obj);
    return obj && lv_obj_send_event(obj, LV_EVENT_CLICKED, nullptr) == LV_RESULT_OK;
  }
  for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++)
    if (click(lv_obj_get_child(obj, i), text)) return true;
  return false;
}

// sim <Ausgabeordner> <Zustand>… – je Zustand <Zustand>-light.bmp und <Zustand>-dark.bmp
// Sprache über die Umgebungsvariable SIM_LANG (de oder en)
int main(int argc, char** argv) {
  if (argc < 3) {
    fprintf(stderr, "Aufruf: sim <Ordner> <Zustand>…  (%s, loadmanagement, loadmanagement8, loadmanagement-layout)\n",
            preview::NAMES);
    return 1;
  }
  const char* language = getenv("SIM_LANG");
  lang::set(language && !strcmp(language, "en") ? Lang::En : Lang::De);
  lv_init();
  lv_tick_set_cb(millis);
  static uint16_t buf[W * H];
  lv_display_t* d = lv_display_create(W, H);
  lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(d, buf, nullptr, sizeof(buf), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(d, flush);

  ui::begin([](ChargeMode) {}, []() {}, [](int) {});
  for (int i = 2; i < argc; i++) {
    UiView v;
    bool stale;
    // "charging:2/3" – zweiter von drei Ladepunkten (Punkte unten)
    if (char* sep = strchr(argv[i], ':')) {
      int page = 1, count = 1;
      sscanf(sep + 1, "%d/%d", &page, &count);
      v.page = page - 1;
      v.pageCount = count;
      *sep = 0;
    }
    // "limitsoc+pick" – mit geöffneter Auswahl des Ladelimits; "+deco" mit saisonaler Deko,
    // "+fly" dazu als Ladebeginn (Rentierschlitten mitten im Flug), "+rs" Ladeleistung angetippt,
    // "+ask" mit dem Weihnachtsgruß
    bool pick = false, deco = false, fly = false, rs = false, ask = false;
    if (char* plus = strchr(argv[i], '+')) {
      pick = strstr(plus, "+pick");
      fly = strstr(plus, "+fly");
      rs = strstr(plus, "+rs");
      ask = strstr(plus, "+ask");
      deco = fly || rs || ask || strstr(plus, "+deco");
      *plus = 0;
    }
    ui::setDeco(deco);
    v.limitButton = !strncmp(argv[i], "limit", 5) && strcmp(argv[i], "limit");
    const std::string file = std::string(argv[i]) + (pick ? "-pick" : "") +
                             (fly ? "-fly" : rs ? "-rs" : ask ? "-ask" : deco ? "-deco" : "") +
                             (v.pageCount > 1 ? "-lp" + std::to_string(v.page + 1) : "");
    // "settings": Hinweis beim Öffnen der Einstellungen (Text wie in main.cpp)
    const bool settings = !strcmp(argv[i], "settings");
    const bool price = !strcmp(argv[i], "price");
    if (settings) {
      char text[200];
      snprintf(text, sizeof(text),
               tr("Mit dem WLAN \"%s\" verbinden. Die Seite öffnet sich automatisch, sonst 192.168.4.1 aufrufen. "
                  "Antippen zum Abbrechen."),
               "evcc-Garage");
      ui::showMessage(ICON_SETTINGS, tr("Einstellungen"), text);
    } else if (!strcmp(argv[i], "loadmanagement") || !strcmp(argv[i], "loadmanagement8") ||
               !strcmp(argv[i], "loadmanagement-layout")) {
      preview::scene("charging", v.state, stale);
      v.loadManagement = true;
      v.page = 1;
      v.pageCount = 2;
      v.circuits.available = true;
      v.circuits.count = v.circuits.total = !strcmp(argv[i], "loadmanagement8") ? circuit::MAX_CIRCUITS : 3;
      const char* namesDe[] = {"Haus", "Garage", "Wallbox", "Stromkreis 4", "Stromkreis 5", "Stromkreis 6",
                               "Stromkreis 7", "Stromkreis 8"};
      const char* namesEn[] = {"Home", "Garage", "Wallbox", "Circuit 4", "Circuit 5", "Circuit 6",
                               "Circuit 7", "Circuit 8"};
      const char* const* names = lang::get() == Lang::En ? namesEn : namesDe;
      for (size_t j = 0; j < v.circuits.count; ++j) {
        circuit::State& circuit = v.circuits.values[j];
        strlcpy(circuit.name, names[j], sizeof(circuit.name));
        strlcpy(circuit.title, names[j], sizeof(circuit.title));
        if (j > 0) circuit.parentIndex = j == 2 ? 1 : 0;
        circuit.power = 1000.0f + j * 1200.0f;
        circuit.current = 2.0f + j * 2.0f;
        if (j == 1) circuit.current = 19.0f;
        if (j == 2) circuit.current = 22.0f;
        circuit.maxCurrent = 20.0f;
        circuit.maxPower = 11000.0f;
        circuit.hasPower = circuit.hasCurrent = circuit.hasMaxCurrent = circuit.hasMaxPower = true;
        if (j == 1) circuit.hasMaxPower = false;
      }
      if (!strcmp(argv[i], "loadmanagement-layout")) {
        v.circuits.values[0].current = 1234.5f;
        v.circuits.values[0].maxCurrent = 1000;
        v.circuits.values[0].power = -123456;
        v.circuits.values[0].maxPower = 1234500;
        v.circuits.values[1].hasPower = false;
        v.circuits.values[2].power = 9999999;
        v.circuits.values[2].maxPower = 100000000;
      }
    } else if (price) {
      // Geöffnete Einstellung der Preisgrenze (Zahnrad neben dem Fahrzeug)
      preview::scene("cheap", v.state, stale);
      v.priceButton = true;
      v.state.priceLimit = {true, true, 0.19};
    } else if (!strncmp(argv[i], "pv", 2)) {
      // Solarseite: letzte Seite hinter einem Ladepunkt
      if (!preview::solarScene(argv[i], v.state, v.solarData, v.hour)) {
        fprintf(stderr, "Unbekannter Zustand: %s\n", argv[i]);
        return 1;
      }
      stale = false;
      v.solar = true;
      v.page = 1;
      v.pageCount = 2;
    } else if (!preview::scene(argv[i], v.state, stale)) {
      fprintf(stderr, "Unbekannter Zustand: %s\n", argv[i]);
      return 1;
    }
    v.wifiConnected = true;
    v.stale = stale;
    strcpy(v.clock, "14:32");
    strcpy(v.lastUpdate, "14:29");
    if (v.solar) snprintf(v.clock, sizeof(v.clock), "%02d:24", v.hour);
    for (bool dark : {false, true}) {
      ui::setNight(dark);
      if (!settings) {
        ui::showMain();
        ui::render(v);
        ui::showLimitPicker(pick);
        if (price) {
          click(lv_screen_active(), ICON_SETTINGS);
          click(lv_screen_active(), tr("Preisgrenze"));
        }
        if (fly) ui::chargeStarted();
        if (ask) ui::askDeco();
        if (rs) {  // wie ein Finger auf der großen Zahl
          lv_obj_update_layout(lv_screen_active());
          lv_point_t at = {200, 160};
          if (lv_obj_t* hit = lv_indev_search_obj(lv_screen_active(), &at)) lv_obj_send_event(hit, LV_EVENT_CLICKED, nullptr);
        }
      }
      // Animationen (Wechsel des Ladepunkts) zu Ende laufen lassen; beim Ladebeginn 3,4 s in Schritten der Deko
      for (int step = 0; step < (fly ? 85 : 1); step++) {
        now += fly ? 40 : 1000;
        lv_timer_handler();
      }
      lv_obj_invalidate(lv_screen_active());
      lv_refr_now(nullptr);
      writeBmp(std::string(argv[1]) + "/" + file + (dark ? "-dark" : "-light") + ".bmp");
    }
  }
  return 0;
}
