// Host-side touch test: no Wi-Fi, firmware or wallbox needed.
#include <assert.h>
#include <lvgl.h>

#include <algorithm>
#include <string>

#include "icons.h"
#include "lang.h"
#include "timezones.h"
#include "touch_pin.h"
#include "preview.h"
#include "solar_views.h"
#include "ui.h"

static uint32_t ticks = 60000;
static bool pressed;
static lv_point_t point;
static ChargeMode selected = ChargeMode::None;
static int selectionCount;
static int swipeDirection;
static int limitCalls, co2Calls;
static bool limitEnergy;
static float requestedLimit;
static double co2Before;
static int priceCalls, requestedPrice;
static int planCalls;
static chargeplan::Plan planBefore, requestedPlan;
static pricelimit::Limit priceBefore;
static int requestedCo2;
static int boostCalls, vehicleCalls, settingsCalls;
static touchpin::Gate* gate;
static int phaseCalls, phaseBefore, requestedPhases;
static uint8_t phasePage;
static uint16_t framebuffer[480 * 480];

uint32_t millis() { return ticks; }

static void readTouch(lv_indev_t*, lv_indev_data_t* data) {
  static bool wasPressed;
  if (gate && pressed && !wasPressed) gate->notePress(ticks);
  wasPressed = pressed;
  data->point = point;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void touch(bool down, uint32_t duration) {
  pressed = down;
  for (uint32_t i = 0; i < duration; i += 20) {
    ticks += 20;
    if (gate) ui::updateTouchPin();
    lv_timer_handler();
  }
}

static lv_obj_t* findLabel(lv_obj_t* obj, const char* text) {
  if (lv_obj_check_type(obj, &lv_label_class) && !strcmp(lv_label_get_text(obj), text)) return obj;
  for (uint32_t i = 0; i < lv_obj_get_child_count(obj); i++) {
    if (auto* match = findLabel(lv_obj_get_child(obj, i), text)) return match;
  }
  return nullptr;
}

static void aimAt(lv_obj_t* obj) {
  assert(obj);
  lv_obj_update_layout(obj);
  lv_area_t bounds;
  lv_obj_get_coords(obj, &bounds);
  point = {(bounds.x1 + bounds.x2) / 2, (bounds.y1 + bounds.y2) / 2};
}

static void testEnergyFlowOrder() {
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  auto& s = view.state;
  s.valid = s.connected = s.charging = s.hasGrid = true;
  s.chargePower = 7500;
  s.pvPower = 2000;
  s.batterySoc = 50;
  s.batteryPower = 2500;
  s.gridPower = 3000;
  auto segment = [](const char* text, const char* withIcon = nullptr) {
    auto* label = withIcon ? findLabel(lv_screen_active(), withIcon) : nullptr;
    if (!label) label = findLabel(lv_screen_active(), text);
    assert(label);
    auto* part = lv_obj_get_parent(label);
    assert(!lv_obj_has_flag(part, LV_OBJ_FLAG_HIDDEN));
    lv_area_t bounds;
    lv_obj_get_coords(part, &bounds);
    return bounds;
  };
  ui::render(view);
  lv_obj_update_layout(lv_screen_active());
  const auto sun = segment("2,0 kW", ICON_SUN " 2,0 kW");
  const auto battery = segment("2,5 kW", ICON_BATTERY " 2,5 kW");
  const auto grid = segment("3,0 kW");
  assert(sun.x2 + 1 == battery.x1 && battery.x2 + 1 == grid.x1);

  s.gridPower = -1500;
  s.pvPower = 6000;
  s.batteryPower = 0;
  ui::render(view);
  lv_obj_update_layout(lv_screen_active());
  assert(segment("4,5 kW", ICON_SUN " 4,5 kW").x2 + 1 == segment("1,5 kW").x1);

  s.hasGrid = false;
  s.chargePower = 5000;
  s.greenShare = 0.4f;
  ui::render(view);
  lv_obj_update_layout(lv_screen_active());
  assert(segment("2,0 kW", ICON_SUN " 2,0 kW").x2 + 1 == segment("3,0 kW").x1);
}

static lv_area_t boundsOf(lv_obj_t* obj) {
  assert(obj);
  lv_area_t bounds;
  lv_obj_get_coords(obj, &bounds);
  return bounds;
}

static lv_obj_t* visibleLabel(lv_obj_t* obj, const char* text, bool prefix = false) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(obj, &lv_label_class)) {
    const char* shown = lv_label_get_text(obj);
    if (prefix ? !strncmp(shown, text, strlen(text)) : !strcmp(shown, text)) return obj;
  }
  for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
    if (auto* match = visibleLabel(lv_obj_get_child(obj, i), text, prefix)) return match;
  }
  return nullptr;
}

static void testLoadManagementBattery() {
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.boostButton = true;
  view.state.valid = view.state.connected = view.state.hasBoost = true;
  view.state.mode = ChargeMode::Smart;
  view.state.batterySoc = 53;
  strcpy(view.clock, "10:03");

  auto* screen = lv_screen_active();
  ui::render(view);
  assert(visibleLabel(screen, ICON_BATTERY " 53 %"));

  view.loadManagement = true;
  view.wifiConnected = false;
  ui::render(view);
  lv_obj_update_layout(screen);
  assert(!visibleLabel(screen, ICON_BATTERY " 53 %"));
  const auto title = boundsOf(visibleLabel(screen, "Lastmanagement"));
  const auto warning = boundsOf(visibleLabel(screen, ICON_WIFI_OFF));
  const auto clock = boundsOf(visibleLabel(screen, "10:03"));
  assert(title.x2 < warning.x1 && warning.x2 < clock.x1);

  view.loadManagement = false;
  view.solar = true;
  ui::render(view);
  assert(visibleLabel(screen, ICON_BATTERY " 53 %"));
  view.solar = false;
  ui::render(view);
  assert(visibleLabel(screen, ICON_BATTERY " 53 %"));
}

static void testLoadManagementEnglish() {
  lang::set(Lang::En);
  UiView view;
  view.wifiConnected = view.state.valid = view.loadManagement = true;
  view.stale = false;
  strcpy(view.clock, "10:03");
  auto* screen = lv_screen_active();

  ui::render(view);
  assert(visibleLabel(screen, "Load management"));
  assert(visibleLabel(screen, "No circuits configured in evcc"));
  view.circuits.available = true;
  ui::render(view);
  assert(visibleLabel(screen, "No circuits configured in evcc"));

  view.wifiConnected = false;
  ui::render(view);
  lv_obj_update_layout(screen);
  const auto title = boundsOf(visibleLabel(screen, "Load management"));
  const auto warning = boundsOf(visibleLabel(screen, ICON_WIFI_OFF));
  const auto clock = boundsOf(visibleLabel(screen, "10:03"));
  assert(title.x2 < warning.x1 && warning.x2 < clock.x1);

  lang::set(Lang::De);
}

static lv_obj_t* findScrollable(lv_obj_t* obj) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_SCROLLABLE) && lv_obj_get_scroll_dir(obj) == LV_DIR_VER) return obj;
  for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
    if (auto* match = findScrollable(lv_obj_get_child(obj, i))) return match;
  }
  return nullptr;
}

static int greenPixels() {
  lv_obj_invalidate(lv_screen_active());
  lv_refr_now(nullptr);
  const uint16_t green = lv_color_to_u16(lv_color_hex(0x0FDE41));
  int count = 0;
  for (uint16_t pixel : framebuffer)
    if (pixel == green) ++count;
  return count;
}

static void testLoadManagementFreshness() {
  UiView view;
  view.wifiConnected = view.loadManagement = true;
  view.stale = false;
  view.pageCount = 2;
  view.state.missing = true;
  view.circuits.available = true;
  view.circuits.count = view.circuits.total = 1;
  auto& circuit = view.circuits.values[0];
  strcpy(circuit.name, "Garage");
  circuit.hasPower = circuit.hasMaxPower = true;
  circuit.power = 5000;
  circuit.maxPower = 10000;
  ui::render(view);
  touch(false, 300);
  assert(greenPixels() > 100);
  auto* viewport = findScrollable(lv_screen_active());
  assert(viewport);
  assert(!visibleLabel(lv_screen_active(), "Werte veraltet"));

  view.stale = true;
  strcpy(view.lastUpdate, "10:03");
  ui::render(view);
  lv_obj_update_layout(lv_screen_active());
  auto* warning = visibleLabel(lv_screen_active(), "Werte veraltet · Stand 10:03");
  assert(warning && boundsOf(warning).y2 < boundsOf(viewport).y1);
  assert(boundsOf(viewport).y2 < 480 - 24);
  assert(greenPixels() == 0);

  view.stale = false;
  view.wifiConnected = false;
  view.lastUpdate[0] = '\0';
  ui::render(view);
  assert(visibleLabel(lv_screen_active(), "Werte veraltet"));
  assert(greenPixels() == 0);

  view.wifiConnected = true;
  ui::render(view);
  assert(!visibleLabel(lv_screen_active(), "Werte veraltet"));
  assert(greenPixels() > 100);
}

static void testLoadManagementScroll() {
  UiView view;
  view.wifiConnected = view.state.valid = view.loadManagement = true;
  view.stale = false;
  view.pageCount = 2;
  view.circuits.available = true;
  view.circuits.count = view.circuits.total = circuit::MAX_CIRCUITS;
  for (size_t i = 0; i < view.circuits.count; ++i) {
    auto& state = view.circuits.values[i];
    snprintf(state.name, sizeof(state.name), "Circuit %u", (unsigned)i);
    state.hasPower = state.hasCurrent = state.hasMaxPower = state.hasMaxCurrent = true;
    state.power = 1000;
    state.maxPower = 11000;
    state.current = 4;
    state.maxCurrent = 16;
  }
  ui::render(view);
  touch(false, 260);
  auto* viewport = findScrollable(lv_screen_active());
  assert(viewport && !lv_obj_has_flag(viewport, LV_OBJ_FLAG_HIDDEN));
  lv_obj_update_layout(viewport);
  assert(lv_obj_get_scroll_bottom(viewport) > 0);

  point = {240, 370};
  touch(true, 100);
  for (int i = 0; i < 10; ++i) {
    point.y -= 15;
    touch(true, 20);
  }
  touch(false, 500);
  const int scroll = lv_obj_get_scroll_y(viewport);
  assert(scroll > 0);
  ui::render(view);
  lv_obj_update_layout(viewport);
  assert(lv_obj_get_scroll_y(viewport) == scroll);

  swipeDirection = 0;
  point = {300, 240};
  touch(true, 60);
  point.x -= 105;
  touch(true, 60);
  touch(false, 100);
  assert(swipeDirection == 1);

  for (int attempt = 0; attempt < 4 && lv_obj_get_scroll_bottom(viewport) > 0; ++attempt) {
    point = {240, 370};
    touch(true, 100);
    for (int i = 0; i < 10; ++i) {
      point.y -= 15;
      touch(true, 20);
    }
    touch(false, 500);
  }
  assert(lv_obj_get_scroll_bottom(viewport) <= 0);

  view.circuits.count = view.circuits.total = 1;
  ui::render(view);
  lv_obj_update_layout(viewport);
  touch(false, 300);
  assert(lv_obj_get_scroll_y(viewport) == 0);

  view.loadManagement = false;
  ui::render(view);
  assert(lv_obj_has_flag(viewport, LV_OBJ_FLAG_HIDDEN));

  view.circuits.count = view.circuits.total = circuit::MAX_CIRCUITS;
  view.loadManagement = true;
  ui::render(view);
  lv_obj_update_layout(viewport);
  lv_obj_scroll_to_y(viewport, 100, LV_ANIM_OFF);
  assert(lv_obj_get_scroll_y(viewport) > 0);
  view.loadManagement = false;
  ui::render(view);
  view.loadManagement = true;
  ui::render(view);
  lv_obj_update_layout(viewport);
  assert(lv_obj_get_scroll_y(viewport) == 0);
  view.loadManagement = false;
  ui::render(view);
}

static void tap(lv_obj_t* label) {
  aimAt(label);
  touch(true, 100);
  touch(false, 100);
}

static void tapText(const char* label) { tap(visibleLabel(lv_screen_active(), label)); }

static void typePin(const char* last = "#", const char* submit = "OK") {
  for (int i = 0; i < 6; ++i) tapText(i == 5 ? last : "1");
  tapText(submit);
}

static void testTouchPin() {
  static touchpin::Record record{};
  static touchpin::Gate lock({nullptr,
      [](void*, const touchpin::Record* data) { if (data) record = *data; return true; },
      [](uint8_t* out, size_t size) { memset(out, 42, size); },
      [](const uint8_t*, const char* text, size_t size, uint8_t* out) {
        memset(out, 0, sizeof(touchpin::Record::digest)); memcpy(out, text, size); return true;
      }}, touchpin::Stored::Absent, record);
  gate = &lock;
  ui::setTouchPin(gate);
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.limitButton = view.co2Button = view.hasVehicles = view.boostButton = true;
  view.state.valid = view.state.connected = view.state.charging = true;
  view.state.mode = ChargeMode::Smart;
  view.state.socBased = true;
  view.state.co2Limit.supported = true;
  view.state.batterySoc = 67;
  view.state.hasBoost = true;
  strcpy(view.clock, "10:03");
  strcpy(view.state.title, "Test 107");
  strcpy(view.state.vehicleTitle, "Fahrzeug 107");
  view.pageCount = 2;
  ui::render(view);
  const int initial = selectionCount;
  tapText("Test 107");
  assert(!ui::pinDialogOpen());  // Ab Werk aus: der Titel richtet keine PIN ein
  view.pinSetup = true;
  ui::render(view);
  tapText("Test 107");
  assert(ui::pinDialogOpen());
  // Jeder Bildschirm muss deckend sein, sonst scheinen Reste des vorherigen durch
  assert(lv_obj_get_style_bg_opa(lv_screen_active(), LV_PART_MAIN) == LV_OPA_COVER);
  typePin();
  assert(gate->allowsPortal());
  typePin("*");
  assert(gate->allowsPortal() && visibleLabel(lv_screen_active(), "Die PINs stimmen nicht überein."));
  typePin();
  assert(!ui::pinDialogOpen() && !gate->allows(ticks));

  for (const char* label : {"Langsam", ICON_CAR " Fahrzeug 107", ICON_SETTINGS, ICON_BATTERY " 67 %"}) {
    tapText(label);
    if (!ui::pinDialogOpen()) fprintf(stderr, "Control did not open unlock: %s\n", label);
    assert(ui::pinDialogOpen());
    assert(selectionCount == initial && !vehicleCalls && !boostCalls);
    tapText("Abbrechen");
  }
  aimAt(visibleLabel(lv_screen_active(), "Test 107"));
  touch(true, 3200);
  touch(false, 100);
  assert(ui::pinDialogOpen() && settingsCalls == 0);
  typePin("*");
  assert(!gate->allows(ticks) && visibleLabel(lv_screen_active(), "Falsche PIN. 5 Sekunden warten."));
  typePin();
  assert(!gate->allows(ticks) && visibleLabel(lv_screen_active(), "Bitte 5 Sekunden warten."));
  ticks += touchpin::RetryMs;
  typePin();
  assert(gate->allows(ticks) && selectionCount == initial && !settingsCalls);
  tapText("Langsam");
  assert(selectionCount == initial + 1);

  aimAt(visibleLabel(lv_screen_active(), "Langsam"));
  touch(true, 100);
  ticks += touchpin::IdleMs;
  touch(true, 20);
  touch(false, 100);
  assert(selectionCount == initial + 1 && !gate->allows(ticks));
  if (ui::pinDialogOpen()) tapText("Abbrechen");
  swipeDirection = 0;
  aimAt(visibleLabel(lv_screen_active(), "Langsam"));
  touch(true, 100);
  point.x -= 80;
  touch(true, 100);
  touch(false, 100);
  assert(swipeDirection == 1 && !ui::pinDialogOpen());

  tapText("Test 107");
  typePin();
  tapText(ICON_SETTINGS);
  assert(visibleLabel(lv_screen_active(), "Lade-Einstellungen"));
  ticks += touchpin::IdleMs;
  touch(false, 40);
  assert(!visibleLabel(lv_screen_active(), "Lade-Einstellungen"));
  assert(!gate->allows(ticks));

  tapText("Test 107");
  typePin();
  aimAt(visibleLabel(lv_screen_active(), "Test 107"));
  touch(true, 3200);
  touch(false, 100);
  assert(visibleLabel(lv_screen_active(), "Touch-PIN ausschalten") && !settingsCalls);
  typePin("#", "Ausschalten");
  assert(!ui::pinDialogOpen() && gate->allowsPortal() && !settingsCalls);
  aimAt(visibleLabel(lv_screen_active(), "Test 107"));
  touch(true, 3200);
  touch(false, 100);
  assert(settingsCalls == 1 && !ui::pinDialogOpen());
}

static lv_obj_t* findPageDots(lv_obj_t* screen) {
  for (uint32_t i = 0; i < lv_obj_get_child_count(screen); ++i) {
    auto* obj = lv_obj_get_child(screen, i);
    auto* first = lv_obj_get_child(obj, 0);
    if (first && lv_obj_get_width(first) == 10 && lv_obj_get_height(first) == 10) return obj;
  }
  return nullptr;
}


static lv_area_t checkOverviewCard(const char* name, const char* status, const char* power,
                                   bool truncated = false) {
  auto* statusLabel = visibleLabel(lv_screen_active(), status);
  assert(statusLabel);
  auto* card = lv_obj_get_parent(statusLabel);
  auto* nameLabel = lv_obj_get_child(card, 0);
  assert(lv_obj_check_type(nameLabel, &lv_label_class));
  const char* shown = lv_label_get_text(nameLabel);
  if (truncated) {
    const char* dots = strstr(shown, "...");
    assert(dots && dots > shown && !strcmp(dots, "..."));
    assert(!strncmp(shown, name, dots - shown));
  } else {
    assert(!strcmp(shown, name));
  }
  const auto statusBox = boundsOf(statusLabel);
  const auto nameBox = boundsOf(nameLabel);
  const auto powerBox = boundsOf(visibleLabel(card, power));
  const auto cardBox = boundsOf(card);
  const auto bodyBox = boundsOf(lv_obj_get_parent(card));
  assert(bodyBox.x1 < cardBox.x1 && cardBox.x2 < bodyBox.x2);
  assert(bodyBox.y1 < cardBox.y1 && cardBox.y2 < bodyBox.y2);
  for (const auto& box : {nameBox, statusBox, powerBox}) {
    assert(cardBox.x1 < box.x1 && box.x2 < cardBox.x2);
    assert(cardBox.y1 < box.y1 && box.y2 < cardBox.y2);
  }
  assert(nameBox.y2 < statusBox.y1 && "Wrapped loadpoint name overlaps its status");
  assert(nameBox.x2 < powerBox.x1 && statusBox.x2 < powerBox.x1);
  return cardBox;
}

static void testLoadpointOverviewPreview() {
  auto* screen = lv_screen_active();
  UiView live;
  live.wifiConnected = true;
  live.state.valid = true;
  strcpy(live.state.title, "Echter Ladepunkt");
  ui::render(live);
  assert(visibleLabel(screen, "Echter Ladepunkt"));

  UiView demo;
  assert(preview::renderOverview(preview::overviewScene("overview"), demo));
  ui::render(demo);
  touch(false, 300);
  auto* title = visibleLabel(screen, "Ladepunkte (Vorschau)");
  assert(title && !visibleLabel(screen, "Echter Ladepunkt"));
  const int settings = settingsCalls;
  aimAt(title);
  touch(true, SETTINGS_LONG_PRESS_MS + 200);
  touch(false, 100);
  assert(settingsCalls == settings);
  swipeDirection = 0;
  point = {210, 220};
  touch(true, 100);
  point.x += 120;
  touch(true, 100);
  touch(false, 100);
  assert(swipeDirection == 0);

  for (bool night : {false, true}) {
    ui::setNight(night);
    ui::render(demo);
    lv_obj_update_layout(screen);
    assert(visibleLabel(screen, "Ladepunkte (Vorschau)"));
    const char* longName = "Parkplatz neben der Einfahrt";
    auto* label = visibleLabel(screen, longName);
    assert(label);
    lv_point_t firstLetter, lastLetter;
    lv_label_get_letter_pos(label, 0, &firstLetter);
    lv_label_get_letter_pos(label, strlen(longName) - 1, &lastLetter);
    assert(firstLetter.y < lastLetter.y && "The reported name must still wrap without truncation");
    const auto reported = checkOverviewCard(longName, "Lädt", "7,2 kW");
    assert(reported.y2 < checkOverviewCard("Carport", "Angesteckt", "0 W").y1);
    UiView missing;
    assert(preview::renderOverview(preview::overviewScene("overviewmissing"), missing));
    ui::render(missing);
    lv_obj_update_layout(screen);
    const auto stale = checkOverviewCard(longName, "Daten veraltet", "–");
    assert(stale.y2 < checkOverviewCard("Carport", "Angesteckt", "–").y1);
    assert(!visibleLabel(screen, "7,2 kW") && !visibleLabel(screen, "0 W"));

    char tooWide[sizeof(overview::Row::title)];
    memset(tooWide, 'W', sizeof(tooWide) - 1);
    tooWide[sizeof(tooWide) - 1] = '\0';
    missing.overviewRows[1] = demo.overviewRows[1];  // fresh zero next to a stale row
    strcpy(missing.overviewRows[1].title, tooWide);
    ui::render(missing);
    lv_obj_update_layout(screen);
    checkOverviewCard(longName, "Daten veraltet", "–");
    assert(stale.y2 < checkOverviewCard(tooWide, "Angesteckt", "0 W", true).y1);
  }
  ui::setNight(false);
  ui::render(live);
  touch(false, 300);
  title = visibleLabel(screen, "Echter Ladepunkt");
  assert(title && !visibleLabel(screen, "Ladepunkte (Vorschau)"));
  aimAt(title);
  touch(true, SETTINGS_LONG_PRESS_MS + 200);
  touch(false, 100);
  assert(settingsCalls == settings + 1);
}

static void testLoadpointOverview() {
  UiView view;
  view.page = 3;
  view.pageCount = 4;
  view.wifiConnected = true;
  view.stale = false;
  view.state.valid = view.state.connected = view.state.charging = true;
  view.state.mode = ChargeMode::Smart;
  view.state.batterySoc = 50;
  view.boostButton = view.limitButton = view.co2Button = view.hasVehicles = true;
  auto* screen = lv_screen_active();
  ui::render(view);
  touch(false, 300);
  aimAt(visibleLabel(screen, "Schnell"));
  touch(true, 100);  // switch pages while a mode press is in progress
  const int selections = selectionCount, boosts = boostCalls, vehicles = vehicleCalls;
  const int limits = limitCalls, co2 = co2Calls;
  view.overview = true;
  view.overviewRows[0] = {"Parkplatz neben der Einfahrt", 4, overview::Status::Charging, true, 7200};
  view.overviewRows[1] = {"Garage", 1, overview::Status::Connected, true, 0};
  ui::render(view);
  touch(true, 3200);
  touch(false, 300);
  assert(visibleLabel(screen, "Ladepunkte"));
  assert(!visibleLabel(screen, "Schnell"));
  for (bool night : {false, true}) {
    ui::setNight(night);
    lv_obj_update_layout(screen);
    auto* firstCard = lv_obj_get_parent(visibleLabel(screen, "Lädt"));
    auto* a = lv_obj_get_child(firstCard, 0);
    assert(!strncmp(lv_label_get_text(a), "Parkplatz", 9));
    auto* b = visibleLabel(screen, "Garage");
    const auto first = boundsOf(lv_obj_get_parent(a));
    const auto second = boundsOf(lv_obj_get_parent(b));
    for (Lang language : {Lang::De, Lang::En}) {
      lang::set(language);
      ui::render(view);
      lv_obj_update_layout(screen);
      const char* text = language == Lang::De ? "Leistung: zuletzt von evcc gemeldet"
                                             : "Power: last reported by evcc";
      auto* caption = visibleLabel(screen, text);
      assert(caption && "The power values need a visible evcc provenance label");
      const auto box = boundsOf(caption);
      const auto body = boundsOf(lv_obj_get_parent(caption));
      assert(box.x1 >= body.x1 && box.x2 <= body.x2 && box.y1 >= body.y1 && box.y2 < first.y1);
      assert(visibleLabel(screen, language == Lang::De ? "7,2 kW" : "7.2 kW"));
    }
    lang::set(Lang::De);
    ui::render(view);
    assert(first.y2 < second.y1 && second.y2 < boundsOf(findPageDots(screen)).y1);
    for (const char* text : {"Lädt", "7,2 kW", "Angesteckt", "0 W"}) {
      auto* label = visibleLabel(screen, text);
      const auto box = boundsOf(label), parent = boundsOf(lv_obj_get_parent(label));
      assert(box.x1 > parent.x1 && box.x2 < parent.x2 && box.y1 >= parent.y1 && box.y2 <= parent.y2);
      tap(label);
    }
    assert(boundsOf(a).x2 < boundsOf(visibleLabel(screen, "7,2 kW")).x1);
    ui::showLimitPicker(true);
    assert(!visibleLabel(screen, "Ladelimit"));
  }
  assert(selectionCount == selections && boostCalls == boosts && vehicleCalls == vehicles &&
         limitCalls == limits && co2Calls == co2);
  swipeDirection = 0;
  point = {220, 220};
  touch(true, 100);
  point.x += 120;
  touch(true, 100);
  touch(false, 100);
  assert(swipeDirection == -1);
  swipeDirection = 0;
  point = {220, 220};
  touch(true, 100);
  point.x -= 120;
  touch(true, 100);
  touch(false, 300);
  assert(swipeDirection == 0);  // the overview is the last page
  view.overviewRows[0].status = overview::Status::Stale;
  view.overviewRows[0].hasPower = false;
  ui::render(view);
  assert(visibleLabel(screen, "Daten veraltet") && !visibleLabel(screen, "7,2 kW"));
  assert(visibleLabel(screen, "Angesteckt") && visibleLabel(screen, "0 W"));
  view.overviewRows[1] = {};
  view.overviewRows[1].number = 1;
  ui::render(view);
  assert(visibleLabel(screen, "Daten veraltet") && visibleLabel(screen, "Keine Daten"));
  assert(visibleLabel(screen, "Ladepunkt 1"));
  assert(!visibleLabel(screen, "7,2 kW") && !visibleLabel(screen, "0 W"));
  view.overview = false;
  --view.page;
  ui::render(view);
  touch(false, 300);
  assert(visibleLabel(screen, "Schnell") && !visibleLabel(screen, "Ladepunkte"));
  ui::setNight(false);
}

static UiView denseLoadpoint() {
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.co2Button = true;
  view.limitButton = true;
  view.pageCount = MAX_LOADPOINTS + 2;
  auto& s = view.state;
  s.valid = s.connected = s.charging = s.hasGrid = true;
  s.mode = ChargeMode::Smart;
  s.vehicleSoc = 46;
  strcpy(s.vehicleTitle, "Opel Grandland");
  s.socBased = true;
  s.limitSoc = 80;
  s.chargePower = 10300;
  s.chargedEnergy = 5200;
  s.chargeDuration = 1860;
  s.phasesActive = 3;
  s.greenShare = 0;
  s.batterySoc = 9;
  strcpy(view.clock, "10:03");
  strcpy(s.title, "Carport eBOX");
  s.pvPower = 500;
  s.gridPower = 10900;
  s.co2Limit.supported = true;
  view.loadpointTile[0] = LP_TILE_SOC;
  view.loadpointTile[1] = LP_TILE_ENERGY;
  view.loadpointTile[2] = LP_TILE_DURATION;
  return view;
}

static void testFixedSessionTiles(bool english) {
  auto v = denseLoadpoint();
  strcpy(v.state.title, "Garage am langen Kastanienweg");
  v.loadpointTile[0] = LP_TILE_ENERGY;
  v.loadpointTile[1] = LP_TILE_SOC;
  v.loadpointTile[2] = LP_TILE_DURATION;
  auto& s = v.state;
  s.vehicleSoc = 79;
  const char* zeroEnergy = english ? "0.0 kWh" : "0,0 kWh";
  const char* zeroSolar = english ? "0%" : "0 %";
  auto* root = lv_screen_active();
  auto energy = [&] { return visibleLabel(root, english ? "CHARGED" : "GELADEN"); };
  auto duration = [&] { return visibleLabel(root, english ? "DURATION" : "DAUER"); };
  auto soc = [&] { return visibleLabel(root, english ? "CAR SOC" : "AUTO-AKKU"); };
  auto solar = [&] { return visibleLabel(root, english ? "Ø SOLAR" : "Ø SONNE"); };
  auto render = [&] {
    ui::render(v);
    lv_obj_update_layout(root);
  };
  auto card = [](lv_obj_t* label) {
    assert(label);
    return lv_obj_get_parent(label);
  };
  auto checkValue = [&](lv_obj_t* caption, const char* text) {
    auto* tile = card(caption);
    auto* value = visibleLabel(tile, text);
    assert(value);
    const auto box = boundsOf(tile), title = boundsOf(caption), number = boundsOf(value);
    assert(box.x1 < title.x1 && title.x2 < box.x2 && box.y1 < title.y1 && title.y2 < number.y1);
    assert(box.x1 < number.x1 && number.x2 < box.x2 && number.y2 < box.y2);
    return box;
  };
  for (bool night : {false, true}) {
    ui::setNight(night);
    s.connected = true;
    s.charging = false;
    s.chargePower = s.chargedEnergy = 0;
    s.chargeDuration = 0;
    s.smartCostIn = 67 * 60;
    v.fixedSessionTiles = false;
    render();
    assert(soc() && !energy() && !duration());
    const auto compact = boundsOf(card(soc()));
    s.charging = true;
    render();
    assert(checkValue(energy(), zeroEnergy).x1 == compact.x1);
    checkValue(duration(), "0:00 h");  // opt-out keeps the legacy behavior
    s.charging = false;

    v.fixedSessionTiles = true;
    render();
    assert(energy() && duration() && "waiting must keep the configured session tiles");
    const auto left = checkValue(energy(), "–"), mid = checkValue(soc(), english ? "79%" : "79 %"),
               right = checkValue(duration(), "–");
    assert(left.x2 < mid.x1 && mid.x2 < right.x1);
    assert(right.y2 < boundsOf(visibleLabel(root, english ? "Fast" : "Schnell")).y1);
    assert(visibleLabel(root, ICON_SETTINGS));  // dense Smart CO₂ combination
    auto checkPositions = [&] {
      assert(boundsOf(card(energy())).x1 == left.x1);
      assert(boundsOf(card(soc())).x1 == mid.x1);
      assert(boundsOf(card(duration())).x1 == right.x1);
    };
    s.charging = true;
    render();
    checkPositions();
    checkValue(energy(), "–");  // charging alone cannot prove a field was supplied
    checkValue(duration(), "–");
    s.sessionTileFields = EvccState::SessionEnergy | EvccState::SessionDuration;
    render();
    checkValue(energy(), zeroEnergy);
    checkValue(duration(), "0:00 h");

    s.charging = false;
    s.chargedEnergy = 1;  // positive raw Wh rounds to zero, but still proves session activity
    render();
    checkPositions();
    checkValue(energy(), zeroEnergy);
    checkValue(duration(), "0:00 h");
    s.sessionTileFields = EvccState::SessionDuration;
    s.chargedEnergy = 0;
    s.chargeDuration = 60;
    v.loadpointTile[1] = LP_TILE_SOLAR;
    render();
    checkValue(energy(), "–");
    checkValue(solar(), "–");
    s.sessionTileFields |= EvccState::SessionSolar;
    render();
    checkValue(solar(), zeroSolar);
    checkValue(duration(), "0:01 h");
    s.chargeDuration = 0;
    s.sessionTileFields &= ~EvccState::SessionSolar;
    render();
    checkValue(solar(), "–");  // an explicit default zero is not proof of a session
    checkValue(duration(), "–");
    s.chargeDuration = 60;
    s.sessionTileFields |= EvccState::SessionSolar;
    v.stale = true;
    render();
    checkValue(duration(), "–");
    checkValue(solar(), "–");
    v.stale = false;
    v.loadpointTile[0] = LP_TILE_NONE;
    render();
    assert(!energy() && checkValue(solar(), zeroSolar).x1 == left.x1);

    s.connected = false;
    render();
    auto home = [&] { return visibleLabel(root, english ? "HOME" : "HAUS"); };
    const auto unplugged = boundsOf(card(home()));
    assert(!energy() && !duration() && !solar() && !soc());
    v.fixedSessionTiles = false;
    render();
    assert(boundsOf(card(home())).x1 == unplugged.x1 && boundsOf(card(home())).x2 == unplugged.x2);
    v.loadpointTile[0] = LP_TILE_ENERGY;
    v.loadpointTile[1] = LP_TILE_SOC;
    s.sessionTileFields = 0;
  }
  ui::setNight(false);
}

// Nächstes Zeitfenster in der Statuszeile und Ladeziel neben dem Ladestand
static void testGridPriceTile() {
  lv_obj_t* screen = lv_screen_active();
  const bool en = lang::get() == Lang::En;
  const char* caption = en ? "GRID PRICE" : "NETZPREIS";
  UiView v;
  v.solar = v.wifiConnected = v.state.valid = v.state.hasGrid = v.solarData.valid = true;
  v.stale = false;
  v.state.pvPower = 3200;
  v.state.batterySoc = 60;
  auto show = [&](double price, uint8_t left, uint8_t right, const char* expected) {
    v.state.gridPrice.known = true;
    v.state.gridPrice.value = price;
    v.solarTile[0] = left;
    v.solarTile[1] = SOLAR_TILE_PRICE;
    v.solarTile[2] = right;
    ui::render(v);
    lv_obj_update_layout(screen);
    std::string text = expected;
    if (en) std::replace(text.begin(), text.end(), ',', '.');
    auto* label = visibleLabel(screen, caption);
    auto* value = visibleLabel(screen, text.c_str());
    assert(label && value);
    const auto box = boundsOf(lv_obj_get_parent(value));
    for (auto* part : {label, value}) {
      const auto area = boundsOf(part);
      assert(area.x1 >= box.x1 && area.x2 <= box.x2 - 8);
    }
  };
  constexpr uint8_t none = SOLAR_TILE_NONE;
  show(0.2625, SOLAR_TILE_TODAY, SOLAR_TILE_BATTERY, "26,3 ct");
  show(-0.1234, SOLAR_TILE_TODAY, SOLAR_TILE_BATTERY, "-12,3 ct");
  show(0, SOLAR_TILE_TODAY, SOLAR_TILE_BATTERY, "0,0 ct");
  show(0.2625, SOLAR_TILE_TODAY, none, "26,3 ct/kWh");
  show(0.2625, none, none, "26,3 ct/kWh");
  v.state.gridPrice.known = false;
  v.solarTile[2] = SOLAR_TILE_BATTERY;
  ui::render(v);
  assert(!visibleLabel(screen, caption) && visibleLabel(screen, en ? "BATTERY" : "AKKU"));
}

static void testChargeHints() {
  lv_obj_t* screen = lv_screen_active();
  const bool en = lang::get() == Lang::En;
  auto shows = [&](const char* de, const char* english) { return visibleLabel(screen, en ? english : de, true) != nullptr; };
  UiView v = denseLoadpoint();
  v.co2Button = v.limitButton = false;
  auto& s = v.state;
  s.charging = false;
  s.chargePower = 0;
  s.smartCostIn = 7620;
  ui::render(v);
  assert(shows("Günstiger Strom in 2:07 h", "Cheap power in 2:07 h"));
  assert(shows(ICON_CAR " Opel Grandland · 46 % → 80 %", ICON_CAR " Opel Grandland · 46% → 80%"));
  s.smartCostCo2 = true;
  ui::render(v);
  assert(shows("CO2-armer Strom in 2:07 h", "Low-carbon power in 2:07 h"));
  s.smartCostIn = 0;
  s.smartCostActive = true;
  ui::render(v);
  assert(shows("CO2-armer Strom verfügbar", "Low-carbon power available"));
  s.smartCostActive = false;
  ui::render(v);
  assert(shows("Wartet auf Sonnenüberschuss", "Waiting for solar surplus"));
  // Die Sonne ist früher dran als der Tarif, und nur Smart wartet auf ihn
  s.smartCostIn = 7620;
  strcpy(s.pvAction, "enable");
  s.pvRemaining = 45;
  ui::render(v);
  assert(shows("Genug Sonne", "Enough sun"));
  s.pvAction[0] = 0;
  s.mode = ChargeMode::Fast;
  ui::render(v);
  assert(!shows("CO2-armer Strom", "Low-carbon power"));
  s.mode = ChargeMode::Smart;

  // Auf der Taste steht das Limit schon; ein niedrigeres im Auto gilt und bleibt sichtbar
  v.limitButton = true;
  strcpy(s.vehicleTitle, "e-Up");
  ui::render(v);
  assert(shows("Limit 80", "Limit 80") && !shows(ICON_CAR " e-Up · 46 % →", ICON_CAR " e-Up · 46% →"));
  s.vehicleLimitSoc = 70;
  ui::render(v);
  assert(shows(ICON_CAR " e-Up · 46 % → 70 %", ICON_CAR " e-Up · 46% → 70%"));
  // Zu lang für beides: der Ladestand bleibt, das Ziel fällt weg
  v.limitButton = false;
  strcpy(s.vehicleTitle, "Volkswagen ID. Buzz lang");
  ui::render(v);
  assert(visibleLabel(screen, en ? ICON_CAR " Volkswagen ID. Buzz lang · 46%" : ICON_CAR " Volkswagen ID. Buzz lang · 46 %"));
}

static void testExplicitLimitPicker() {
  auto v = denseLoadpoint();
  auto& s = v.state;
  v.co2Button = false;
  s.limitSoc = 100;
  strcpy(s.vehicleTitle, "Volkswagen ID. Buzz lang");
  auto* screen = lv_screen_active();
  const bool en = lang::get() == Lang::En;
  auto label = [&](const char* de, const char* english) { return visibleLabel(screen, en ? english : de); };
  auto caption = [&] { return label("evcc-Limit: 100 %", "evcc limit: 100%"); };
  auto withCap = [&] { return label("evcc-Limit: 100 % · Auto: 70 %", "evcc limit: 100% · Vehicle: 70%"); };
  const int initialCalls = limitCalls;
  const int initialPlanCalls = planCalls, initialCo2Calls = co2Calls;
  for (bool dark : {false, true}) {
    ui::setNight(dark);
    s.explicitLimitSoc100 = false;
    ui::render(v);
    tap(label("Limit 100 %", "Limit 100%"));
    assert(label("50 %", "50%") && !caption());

    s.explicitLimitSoc100 = true;
    ui::render(v);
    assert(caption() && "only an explicitly reported session limit gets the evcc caption");
    lv_obj_update_layout(screen);
    auto* sub = visibleLabel(screen, "Volkswagen ID. Buzz", true);
    assert(sub);
    const auto text = boundsOf(caption());
    assert(boundsOf(sub).y2 + 4 < text.y1);
    assert(text.y2 + 4 < boundsOf(lv_obj_get_parent(label("50 %", "50%"))).y1);
    assert(boundsOf(lv_obj_get_parent(label("100 %", "100%"))).y2 <
           boundsOf(lv_obj_get_parent(label("Abbrechen", "Cancel"))).y1);

    v.pendingLimit = 80;
    ui::render(v);
    assert(!caption() && "do not label a limit while the write is pending");
    v.pendingLimit = 100;
    s.explicitLimitSoc100 = false;
    ui::render(v);
    assert(!caption());
    v.pendingLimit = -1;
    ui::render(v);
    assert(!caption());  // even without pending, an effective 100 alone is not confirmation
    s.explicitLimitSoc100 = true;
    s.vehicleLimitSoc = 70;
    ui::render(v);
    assert(withCap() && !caption());
    lv_obj_update_layout(screen);
    const auto combined = boundsOf(withCap()), subBox = boundsOf(sub);
    assert(combined.x1 == subBox.x1 && combined.x2 <= subBox.x2 && combined.y2 == text.y2);
    tap(withCap());  // the caption itself is passive
    assert(withCap() && limitCalls == initialCalls);
    tap(label("Abbrechen", "Cancel"));
    assert(!withCap() && !label("50 %", "50%") && limitCalls == initialCalls);

    v.co2Button = v.planButton = s.planActive = true;
    v.now = 1798131600;
    s.plan = s.nextPlan = {true, true, v.now + 13 * 3600, 80};
    strcpy(s.vehicleName, "db:1");
    ui::render(v);
    assert(!withCap());  // the loadpoint page itself is unchanged
    tap(visibleLabel(screen, ICON_SETTINGS));
    auto planRow = [&] { return label("Ladeplan: morgen 07:00, 80 %", "Plan: tomorrow 07:00, 80%"); };
    assert(planRow() && label("CO2-Grenze", "CO2 limit") && !withCap());
    auto openLimit = [&] { tap(label("Ladelimit: 100 %", "Charge limit: 100%")); };
    openLimit();
    assert(withCap() && !planRow());  // setting and plan are separate, not a 100% target
    tap(label("Zurück", "Back"));
    assert(planRow() && !withCap());
    openLimit();
    v.stale = true;
    ui::render(v);
    assert(!withCap() && !label("50 %", "50%"));
    v.stale = v.co2Button = v.planButton = s.planActive = false;
    s.plan = s.nextPlan = {};
    s.vehicleLimitSoc = 0;
    assert(limitCalls == initialCalls && planCalls == initialPlanCalls && co2Calls == initialCo2Calls);
  }
  ui::setNight(false);
}

static void testLimitDialogPreviewFixtures() {
  EvccState s;
  bool stale = true;
  assert(preview::scene("e59explicit", s, stale) && "guarded preview needs an explicit-session fixture");
  assert(s.valid && !stale && s.socBased && s.limitSoc == 100 && s.explicitLimitSoc100 && s.vehicleLimitSoc == 0);
  assert(preview::scene("e59vehicle", s, stale));
  assert(s.valid && !stale && s.limitSoc == 100 && s.explicitLimitSoc100 && s.vehicleLimitSoc == 70);
  assert(preview::scene("e59default", s, stale));
  assert(s.valid && !stale && s.limitSoc == 100 && !s.explicitLimitSoc100 && s.vehicleLimitSoc == 0);
}

static void testLimitDialogPreview() {
  auto* screen = lv_screen_active();
  const bool en = lang::get() == Lang::En;
  auto label = [&](const char* de, const char* english) { return visibleLabel(screen, en ? english : de); };
  auto option = [&] { return label("50 %", "50%"); };
  auto cancel = [&] { return label("Abbrechen", "Cancel"); };
  auto caption = [&] { return label("evcc-Limit: 100 %", "evcc limit: 100%"); };
  auto capped = [&] { return label("evcc-Limit: 100 % · Auto: 70 %", "evcc limit: 100% · Vehicle: 70%"); };
  auto live = denseLoadpoint();
  live.co2Button = false;
  strcpy(live.clock, "13:27");
  ui::render(live);
  assert(visibleLabel(screen, "13:27") && !option());

  preview::Session session;
  EvccState sample;
  constexpr uint32_t started = 100;
  auto renderScene = [&](const char* name) {
    bool stale = true, dialog = false;
    assert(preview::scene(name, sample, stale, &dialog));
    session.begin(started, preview::OverviewScene::None, dialog);
    UiView v;
    assert(!stale && session.renderLimitDialog(started, sample, v));
    ui::render(v);
  };
  const int initialLimitCalls = limitCalls;
  for (bool dark : {false, true}) {
    ui::setNight(dark);
    renderScene("e59explicit");
    assert(option() && caption() && !capped() && "preview renders the actual modal without touch");
    auto* modal = lv_obj_get_parent(lv_obj_get_parent(option()));
    for (int soc : {50, 60, 70, 80, 90, 100}) {
      char text[8];
      snprintf(text, sizeof(text), en ? "%d%%" : "%d %%", soc);
      auto* choice = visibleLabel(modal, text);
      assert(choice && !lv_obj_has_flag(lv_obj_get_parent(choice), LV_OBJ_FLAG_CLICKABLE));
    }
    assert(!lv_obj_has_flag(lv_obj_get_parent(cancel()), LV_OBJ_FLAG_CLICKABLE));
    tap(option());  // Host LVGL pointer only, never on a test or live device.
    tap(cancel());
    assert(caption() && limitCalls == initialLimitCalls);
    renderScene("e59vehicle");
    assert(option() && !caption() && capped());
    lv_obj_update_layout(screen);
    auto* sub = visibleLabel(screen, "Volkswagen ID. Buzz", true);
    assert(sub && boundsOf(sub).y2 + 4 < boundsOf(capped()).y1);
    assert(boundsOf(capped()).y2 + 4 < boundsOf(lv_obj_get_parent(option())).y1);
    assert(boundsOf(capped()).x2 <= boundsOf(sub).x2);
    renderScene("e59default");
    assert(option() && !caption() && !capped());
    session.end();  // /preview with no scene.
    UiView after = live;
    assert(!session.renderLimitDialog(started + 1, sample, after));
    ui::render(after);
    assert(visibleLabel(screen, "13:27") && !option());

    renderScene("e59vehicle");
    UiView beforeExpiry;
    const uint32_t expires = started + PREVIEW_DURATION_MS;
    assert(session.renderLimitDialog(expires - 1, sample, beforeExpiry));
    ui::render(beforeExpiry);
    assert(capped());
    assert(session.expired(expires));
    after = live;
    assert(!session.renderLimitDialog(expires, sample, after));
    ui::render(after);
    assert(visibleLabel(screen, "13:27") && !option() && !capped());

    renderScene("e59explicit");
    UiView ordinary;
    bool dialog = true;
    assert(preview::scene("waiting", ordinary.state, ordinary.stale, &dialog));
    session.begin(started + 10, preview::OverviewScene::None, dialog);
    assert(!session.renderLimitDialog(started + 10, sample, ordinary));
    ordinary.readOnly = ordinary.wifiConnected = true;
    ui::render(ordinary);
    assert(!option() && !caption());
    ui::render(live);
    tap(label("Limit 80 %", "Limit 80%"));
    assert(option() && lv_obj_has_flag(lv_obj_get_parent(option()), LV_OBJ_FLAG_CLICKABLE));
    tap(cancel());
    assert(visibleLabel(screen, "13:27") && !option());
  }
  assert(limitCalls == initialLimitCalls);
  ui::setNight(false);
}

static void testLoadpointLayout() {
  auto view = denseLoadpoint();
  auto& s = view.state;
  ui::render(view);
  auto* screen = lv_screen_active();
  lv_obj_update_layout(screen);
  auto* vehicle = visibleLabel(screen, ICON_CAR " Opel Grandland · 46 %");
  assert(vehicle && "reported vehicle name and SOC must fit without ellipsis");
  auto* settings = visibleLabel(screen, ICON_SETTINGS);
  assert(settings && !visibleLabel(screen, "CO2-Grenze") && !visibleLabel(screen, "Limit 80 %"));
  const auto vehicleBox = boundsOf(vehicle);
  const auto settingsBox = boundsOf(settings);
  const auto powerBox = boundsOf(visibleLabel(screen, "10,3"));
  assert(vehicleBox.x2 < settingsBox.x1 && settingsBox.x2 < 480);
  assert(vehicleBox.y2 < powerBox.y1 && settingsBox.y2 < powerBox.y1);
  const auto statusBox = boundsOf(visibleLabel(screen, "Lädt · 3-phasig · 0 % Sonne"));
  const auto flowBox = boundsOf(visibleLabel(screen, "10,9 kW"));
  assert(powerBox.y2 < statusBox.y1 && statusBox.y2 < flowBox.y1);
  auto* modes = findLabel(screen, "Schnell");
  assert(modes);
  for (int i = 0; i < 3; ++i) modes = lv_obj_get_parent(modes);
  auto* energy = findLabel(screen, "GELADEN");
  assert(energy);
  auto* tile = lv_obj_get_parent(energy);
  auto* tiles = lv_obj_get_parent(tile);
  auto* mid = lv_obj_get_parent(tiles);
  assert(!lv_obj_has_flag(tiles, LV_OBJ_FLAG_HIDDEN));
  const auto content = boundsOf(mid);
  const auto multiModes = boundsOf(modes);
  assert(content.y2 < multiModes.y1);
  for (const char* text : {"46 %", "5,2 kWh", "0:31 h"}) {
    auto* value = visibleLabel(screen, text);
    const auto valueBox = boundsOf(value);
    const auto tileBox = boundsOf(lv_obj_get_parent(value));
    assert(valueBox.y1 >= tileBox.y1 && valueBox.y2 <= tileBox.y2);
    assert(flowBox.y2 < valueBox.y1 && tileBox.y2 < multiModes.y1);
  }
  int bottom = content.y1 - 1;
  for (uint32_t i = 0; i < lv_obj_get_child_count(mid); ++i) {
    auto* child = lv_obj_get_child(mid, i);
    if (lv_obj_has_flag(child, LV_OBJ_FLAG_HIDDEN)) continue;
    const auto box = boundsOf(child);
    assert(box.y1 > bottom && box.y2 <= content.y2);
    bottom = box.y2;
  }
  auto* dots = findPageDots(screen);
  const auto dotRow = boundsOf(dots);
  assert(!lv_obj_has_flag(dots, LV_OBJ_FLAG_HIDDEN));
  assert(multiModes.y2 < dotRow.y1 && dotRow.y2 < 480);
  assert(abs(dotRow.x1 + dotRow.x2 - 479) <= 1);
  unsigned visibleDots = 0;
  for (uint32_t i = 0; i < lv_obj_get_child_count(dots); ++i)
    visibleDots += !lv_obj_has_flag(lv_obj_get_child(dots, i), LV_OBJ_FLAG_HIDDEN);
  assert(visibleDots == view.pageCount);

  tap(settings);
  assert(visibleLabel(screen, "Lade-Einstellungen"));
  assert(visibleLabel(screen, "Ladelimit: 80 %"));
  assert(visibleLabel(screen, "CO2-Grenze"));
  tap(visibleLabel(screen, "Abbrechen"));
  assert(!visibleLabel(screen, "Lade-Einstellungen"));

  view.solar = true;
  ui::render(view);
  lv_obj_update_layout(screen);
  assert(lv_obj_has_flag(modes, LV_OBJ_FLAG_HIDDEN));
  assert(boundsOf(dots).y1 == dotRow.y1);

  view.solar = false;
  view.pageCount = 1;
  s.connected = s.charging = s.hasGrid = false;
  s.pvPower = -1;
  ui::render(view);
  lv_obj_update_layout(screen);
  assert(lv_obj_has_flag(tiles, LV_OBJ_FLAG_HIDDEN));
  assert(lv_obj_has_flag(dots, LV_OBJ_FLAG_HIDDEN));
  assert(boundsOf(modes).y1 > multiModes.y1 && boundsOf(modes).y2 < 480);
}

static void testStopHint(bool english) {
  const char* text = english ? "Hold for 3 seconds to stop" : "Zum Stoppen 3 s halten";
  auto* screen = lv_screen_active();
  auto label = [=](const char* value) { return visibleLabel(screen, value); };
  auto view = denseLoadpoint();
  strcpy(view.state.title, "Wallbox am Carport Stellplatz 2");
  const auto selections = selectionCount;
  lv_color_t lightHint{};
  for (bool night : {false, true}) {
    ui::setNight(night);
    for (uint8_t pages : {1, MAX_LOADPOINTS + 2}) {
      view.pageCount = pages;
      view.page = pages - 1;
      ui::render(view);
      touch(false, 260);
      lv_obj_update_layout(screen);
      auto* slow = label(english ? "Slow" : "Langsam");
      assert(label("Smart") && slow && label(english ? "Fast" : "Schnell"));
      auto* modes = lv_obj_get_parent(lv_obj_get_parent(lv_obj_get_parent(slow)));
      const auto modeBox = boundsOf(modes);
      assert(modeBox.y1 == (pages == 1 ? 392 : 388) && lv_area_get_height(&modeBox) == 72);
      const auto settings = boundsOf(label(ICON_SETTINGS));
      const auto power = boundsOf(label(english ? "10.3" : "10,3"));
      const auto flow = boundsOf(label(english ? "10.9 kW" : "10,9 kW"));
      auto* title = visibleLabel(screen, "Wallbox", true);
      assert(title && strstr(lv_label_get_text(title), "…"));
      assert(boundsOf(title).x2 < boundsOf(label("10:03")).x1 && boundsOf(title).y2 < settings.y1);
      assert(settings.y2 < power.y1 && power.y2 < flow.y1);

      int tilesBottom = 0;
      for (const char* value : {english ? "46%" : "46 %", english ? "5.2 kWh" : "5,2 kWh", "0:31 h"}) {
        auto* tileValue = label(value);
        const auto box = boundsOf(tileValue);
        auto* tileObject = lv_obj_get_parent(tileValue);
        const auto tile = boundsOf(tileObject);
        const auto middle = boundsOf(lv_obj_get_parent(lv_obj_get_parent(tileObject)));
        assert(flow.y2 < tile.y1 && tile.y2 <= middle.y2 && box.y1 >= tile.y1 && box.y2 <= tile.y2);
        tilesBottom = LV_MAX(tilesBottom, tile.y2);
      }
      auto* hint = label(text);
      assert(hint && "stop hint must be visible beside the three mode buttons");
      const auto box = boundsOf(hint);
      const auto* font = lv_obj_get_style_text_font(hint, 0);
      lv_point_t textSize;
      lv_text_get_size(&textSize, text, font, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
      assert(box.x1 >= modeBox.x1 && box.x2 <= modeBox.x2 && box.y1 >= 0 && box.y2 < 480);
      assert(lv_area_get_width(&box) == textSize.x && lv_area_get_height(&box) == textSize.y);
      assert(abs(box.x1 + box.x2 - 479) <= 1);
      assert(tilesBottom + 3 < box.y1 && box.y2 + 3 < modeBox.y1);
      assert(!lv_obj_has_flag(hint, LV_OBJ_FLAG_CLICKABLE));
      assert(lv_obj_get_style_text_opa(hint, 0) == LV_OPA_COVER);
      const auto color = lv_obj_get_style_text_color(hint, 0);
      if (!night) lightHint = color;
      else assert(!lv_color_eq(color, lightHint));
      auto* dots = findPageDots(screen);
      assert(lv_obj_has_flag(dots, LV_OBJ_FLAG_HIDDEN) == (pages == 1));
      if (pages > 1) {
        const auto row = boundsOf(dots);
        assert(modeBox.y2 < row.y1 && row.y2 < 480 && abs(row.x1 + row.x2 - 479) <= 1);
        assert(lv_obj_get_style_bg_opa(lv_obj_get_child(dots, pages - 1), 0) == LV_OPA_COVER);
      }
      tap(hint);
      touch(true, 3200);
      touch(false, 100);
      assert(selectionCount == selections);
      if (pages > 1) {
        swipeDirection = 0;
        touch(true, 60);
        point.x += 105;
        touch(true, 60);
        touch(false, 100);
        assert(swipeDirection == -1 && selectionCount == selections);
      }
    }
  }
  ui::setNight(false);
}

static void testSolarSwipeLayout() {
  SolarSettings settings;
  settings.primary = {SOLAR_BIG_PV, SOLAR_MID_CHART, {SOLAR_TILE_PV, SOLAR_TILE_GRID, SOLAR_TILE_HOME}};
  const PageOrder order(MAX_LOADPOINTS, SOLAR_LAST, true, true);
  UiView view;
  view.pageCount = order.count();
  view.wifiConnected = view.state.valid = view.state.connected = view.state.hasGrid = view.solarData.valid = true;
  view.stale = false;
  view.state.pvPower = 3200;
  view.state.homePower = 2500;
  view.state.gridPower = 500;
  view.state.batterySoc = 60;
  view.solarData.hourEnergy[12] = 2;
  view.hour = 12;
  auto* screen = lv_screen_active();
  auto render = [&](int expected) {
    auto page = order.at(view.page);
    view.solar = page.solar != SolarView::None;
    const auto& layout = settings.layout(page.solar);
    view.solarBig = layout.big;
    view.solarMid = layout.mid;
    memcpy(view.solarTile, layout.tile, sizeof(layout.tile));
    ui::render(view);
    touch(false, 260);  // finish page animation before measuring
    lv_obj_update_layout(screen);
    auto* dots = findPageDots(screen);
    const auto row = boundsOf(dots);
    assert(abs(row.x1 + row.x2 - 479) <= 1);
    assert(lv_obj_get_child_count(dots) == MAX_DISPLAY_PAGES);
    for (int i = 0; i < order.count(); ++i) {
      auto* dot = lv_obj_get_child(dots, i);
      assert(!lv_obj_has_flag(dot, LV_OBJ_FLAG_HIDDEN));
      assert(lv_obj_get_style_bg_opa(dot, 0) == (i == expected ? LV_OPA_COVER : LV_OPA_50));
    }
    if (expected >= MAX_LOADPOINTS) {
      const bool second = expected == MAX_LOADPOINTS + 1;
      assert(visibleLabel(screen, second ? "Verbrauch jetzt" : "Erzeugung jetzt"));
      const auto* label = visibleLabel(screen, second ? "AKKU" : "VERBRAUCH");
      assert(label);
      const auto tile = boundsOf(lv_obj_get_parent(label));
      assert(tile.y2 < row.y1 && tile.x1 >= 0 && tile.x2 < 480);
    }
  };
  auto swipe = [&](int direction, int expected) {
    swipeDirection = 0;
    point = {240, 150};
    touch(true, 60);
    point.x -= direction * 105;
    touch(true, 60);
    touch(false, 100);
    // The UI bounces at the ends instead of calling the page-change callback.
    assert(swipeDirection == (expected == view.page ? 0 : direction));
    DisplayPage page;
    const auto before = order.at(view.page);
    if (swipeDirection && order.swipe(before.loadpoint, before.solar, swipeDirection, page, before.overview, before.loadManagement))
      view.page = order.index(page.loadpoint, page.solar, page.overview, page.loadManagement);
    assert(view.page == expected);
    render(expected);
  };
  render(0);
  swipe(-1, 0);
  for (int i = 1; i < order.count(); ++i) swipe(1, i);
  swipe(1, order.count() - 1);
  for (int i = order.count() - 2; i >= 0; --i) swipe(-1, i);
}

static void testChargingSettings() {
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.co2Button = view.limitButton = true;
  auto& s = view.state;
  s.valid = s.connected = s.socBased = true;
  s.mode = ChargeMode::Smart;
  s.limitSoc = 80;
  s.co2Limit = {true, 159.5};
  auto label = [](const char* text) { return visibleLabel(lv_screen_active(), text); };
  auto click = [&](const char* text) { tap(label(text)); };
  auto open = [&] { click(ICON_SETTINGS); assert(label("Lade-Einstellungen")); };
  ui::render(view);
  open();
  click("Ladelimit: 80 %");
  assert(label("Ladelimit") && label("90 %"));
  click("Zurück");
  assert(label("Lade-Einstellungen") && limitCalls == 0);
  click("CO2-Grenze: 159,5 g/kWh");
  assert(label("159,5 g/kWh"));
  click("Speichern");
  assert(co2Calls == 0);
  click("+10");
  click("Zurück");
  assert(label("CO2-Grenze: 159,5 g/kWh") && co2Calls == 0);

  click("Ladelimit: 80 %");
  click("90 %");
  assert(limitCalls == 1 && !limitEnergy && requestedLimit == 90 && !label("Zurück"));
  view.pendingLimit = 90;
  view.pendingCo2 = true;
  ui::render(view);
  open();
  assert(label("Ladelimit: 90 %"));
  click("CO2-Grenze: 159,5 g/kWh");
  assert(label("Lade-Einstellungen") && co2Calls == 0);
  view.pendingLimit = -1;
  s.limitSoc = 90;
  view.pendingCo2 = false;
  view.pendingMode = ChargeMode::Fast;
  ui::render(view);
  click("CO2-Grenze: 159,5 g/kWh");
  assert(label("Lade-Einstellungen") && co2Calls == 0);
  view.pendingMode = ChargeMode::None;
  ui::render(view);
  click("CO2-Grenze: 159,5 g/kWh");
  click("+10");
  click("Speichern");
  assert(co2Calls == 1 && co2Before == 159.5 && requestedCo2 == 170 && !label("Zurück"));
  view.pendingCo2 = true;
  ui::render(view);
  open();
  assert(label("CO2-Grenze: 159,5 g/kWh") && !label("CO2-Grenze: 170 g/kWh"));
  s.co2Limit.value = 170;
  view.pendingCo2 = false;
  ui::render(view);
  click("CO2-Grenze: 170 g/kWh");
  assert(label("170 g/kWh"));
  click("+100");
  s.co2Limit.value = 200;
  ui::render(view);
  assert(!label("Speichern") && co2Calls == 1);

  for (int i = 0; i < 2; ++i) {
    view.limitButton = i != 0;
    s.connected = i == 0;
    ui::render(view);
    open();
    assert(!label("Ladelimit: 90 %"));
    click("CO2-Grenze: 200 g/kWh");
    click("Zurück");
    click("Abbrechen");
  }
  s.co2Limit.supported = false;
  s.connected = true;
  s.socBased = false;
  s.chargedEnergy = 7000;
  ui::render(view);
  assert(!label(ICON_SETTINGS));
  click("Kein Limit");
  assert(label("Ladelimit") && !label("Lade-Einstellungen"));
  click("5 kWh");
  assert(limitCalls == 1 && label("Ladelimit"));
  click("10 kWh");
  assert(limitCalls == 2 && limitEnergy && requestedLimit == 10);

  s.co2Limit.supported = true;
  ui::render(view);
  open();
  click("CO2-Grenze: 200 g/kWh");
  view.stale = true;
  ui::render(view);
  assert(!label(ICON_SETTINGS) && !label("Speichern"));
  click("Kein Limit");
  assert(!label("Ladelimit") && limitCalls == 2);
  view.stale = false;
  ui::render(view);
  open();
  click("Ladelimit: Kein Limit");
  view.readOnly = true;
  ui::render(view);
  assert(!label(ICON_SETTINGS) && !label("Ladelimit"));
  click("Kein Limit");
  click("10 kWh");
  assert(limitCalls == 2 && co2Calls == 1);

  view.readOnly = view.limitButton = false;
  s.co2Limit.supported = false;
  ui::render(view);
  assert(!label(ICON_SETTINGS) && !label("Kein Limit"));
  s.co2Limit.supported = true;
  ui::render(view);
  open();
  ++view.page;
  ui::render(view);
  assert(!label("Lade-Einstellungen"));
  touch(false, 300);  // let the page slide finish before the next test
}

static void testPriceLimit(bool english) {
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.priceButton = view.co2Button = view.limitButton = true;
  auto& s = view.state;
  s.valid = s.connected = s.socBased = true;
  s.mode = ChargeMode::Smart;
  s.limitSoc = 80;
  s.priceLimit = {true, true, 0.19};
  const std::string dot = english ? "." : ",", name = english ? "Price limit" : "Preisgrenze";
  const char* none = english ? "No limit" : "Keine Grenze";
  const char* save = english ? "Save" : "Speichern";
  const char* back = english ? "Back" : "Zurück";
  auto label = [](const std::string& text) { return visibleLabel(lv_screen_active(), text.c_str()); };
  auto click = [&](const std::string& text) { assert(label(text)); tap(label(text)); };
  const std::string row = name + ": 19" + dot + "0 ct/kWh";
  auto open = [&](const std::string& entry) { click(ICON_SETTINGS); click(entry); };
  ui::render(view);

  open(row);
  assert(label("19" + dot + "0 ct/kWh") && priceCalls == 0);
  click(save);  // unverändert: nichts zu speichern
  assert(priceCalls == 0 && label(save));
  // Alle Tasten liegen ohne Überschneidung im Bild
  const auto noneBox = boundsOf(lv_obj_get_parent(label(none))), saveBox = boundsOf(lv_obj_get_parent(label(save)));
  const auto stepBox = boundsOf(lv_obj_get_parent(label("-10"))), backBox = boundsOf(lv_obj_get_parent(label(back)));
  assert(noneBox.x1 >= 0 && noneBox.x2 < saveBox.x1 && saveBox.x2 < 480 && stepBox.y2 < noneBox.y1 && noneBox.y2 < backBox.y1);
  const auto noneText = boundsOf(label(none));
  assert(noneText.x1 > noneBox.x1 && noneText.x2 < noneBox.x2);
  click("+10");
  click("-1");
  click("-0" + dot + "1");
  assert(label("27" + dot + "9 ct/kWh"));
  click(back);
  assert(label(row) && priceCalls == 0);  // "Zurück" verwirft
  click(row);
  click("-1");
  click("+0" + dot + "1");
  click(save);
  assert(priceCalls == 1 && priceBefore.set && priceBefore.value == 0.19 && requestedPrice == 181 && !label(back));

  view.pendingPrice = true;
  ui::render(view);
  assert(label(english ? "Setting price limit …" : "Preisgrenze wird gesetzt …"));
  open(row);  // bis zur Bestätigung gesperrt
  assert(!label(save));
  view.pendingPrice = false;
  s.priceLimit.value = 0.181f;  // so legt ArduinoJson den Wert ab
  ui::render(view);
  click(name + ": 18" + dot + "1 ct/kWh");

  click(none);
  assert(label(none) && priceCalls == 1);
  click(none);  // schon entfernt: gesperrt
  click(save);
  assert(priceCalls == 2 && requestedPrice == pricelimit::NONE);
  s.priceLimit = {true};
  ui::render(view);
  open(name);
  click(save);
  assert(priceCalls == 2);
  click("-1");
  assert(label("-1" + dot + "0 ct/kWh"));  // negative Preise gibt es
  click("+1");
  click(save);
  assert(priceCalls == 3 && !priceBefore.set && requestedPrice == 0);

  // Ändert jemand die Grenze in evcc, schließt sich die Auswahl
  open(name);
  click("+10");
  s.priceLimit = {true, true, 0.25};
  ui::render(view);
  assert(!label(save) && priceCalls == 3);

  // Währung ohne Untereinheit
  strcpy(s.gridPrice.currency, "CZK");
  s.priceLimit.value = 2.5;
  ui::render(view);
  open(name + ": 2" + dot + "50 CZK/kWh");
  click("+1");
  click("-0" + dot + "1");
  click("+0" + dot + "01");
  assert(label("3" + dot + "41 CZK/kWh"));
  click(save);
  assert(priceCalls == 4 && requestedPrice == 3410);

  s.priceLimit.supported = false;  // anderer Modus oder kein Tarif
  ui::render(view);
  assert(!label(ICON_SETTINGS));
  s.priceLimit.supported = true;
  view.readOnly = true;
  ui::render(view);
  assert(!label(ICON_SETTINGS));
  touch(false, 300);
}

static void testChargePlan(bool english) {
  const auto tr2 = [&](const char* de, const char* en) { return std::string(english ? en : de); };
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.planButton = true;
  timezones::use(*timezones::find("Europe/Berlin"));
  view.now = 1798131600;  // 24.12.2026, 18:00 Uhr in Berlin
  const int64_t seven = view.now + 13 * 3600;
  auto& s = view.state;
  s.valid = s.connected = s.socBased = true;
  s.mode = ChargeMode::Smart;
  s.vehicleSoc = 40;
  strcpy(s.vehicleName, "db:1");
  s.plan = {true, true};
  const std::string row = tr2("Ladeplan", "Charging plan"), save = tr2("Speichern", "Save"), none = tr2("Kein Plan", "No plan");
  auto label = [](const std::string& text) { return visibleLabel(lv_screen_active(), text.c_str()); };
  auto click = [&](const std::string& text) { assert(label(text)); tap(label(text)); };
  auto open = [&](const std::string& entry) { click(ICON_SETTINGS); click(entry); };
  ui::render(view);

  open(row);
  assert(label(tr2("Abfahrt morgen 07:00 · Ziel 80 %", "By tomorrow 07:00 · target 80%")));
  click(none);  // es gibt noch keinen Plan: gesperrt
  assert(label(tr2("Abfahrt morgen 07:00 · Ziel 80 %", "By tomorrow 07:00 · target 80%")));
  // Jede Beschriftung passt in ihre Taste
  for (const std::string& text : {std::string("-1 h"), std::string("-15 min"), std::string("+15 min"), std::string("+1 h"), none, save}) {
    const auto box = boundsOf(lv_obj_get_parent(label(text))), inner = boundsOf(label(text));
    assert(box.x1 >= 0 && box.x2 < 480 && inner.x1 > box.x1 && inner.x2 < box.x2);
  }
  click("-1 h");
  click("+15 min");
  click(tr2("+10 %", "+10%"));
  click(tr2("Zurück", "Back"));
  assert(planCalls == 0 && label(row));
  click(row);
  click(save);  // der Vorschlag lässt sich direkt übernehmen
  assert(planCalls == 1 && !planBefore.time && requestedPlan.soc && requestedPlan.time == seven && requestedPlan.goal == 80);

  view.pendingPlan = true;
  ui::render(view);
  assert(label(tr2("Ladeplan wird gesetzt …", "Setting charging plan …")));
  open(row);
  assert(!label(save));
  view.pendingPlan = false;
  s.plan = s.nextPlan = {true, true, seven, 80};
  ui::render(view);
  click(tr2("Ladeplan: morgen 07:00, 80 %", "Plan: tomorrow 07:00, 80%"));
  click(save);  // unverändert: gesperrt
  assert(planCalls == 1 && label(save));
  click(none);
  click(tr2("-5 %", "-5%"));  // ein Schritt nimmt „Kein Plan“ zurück
  assert(label(tr2("Abfahrt morgen 07:00 · Ziel 75 %", "By tomorrow 07:00 · target 75%")));
  click(none);
  click(save);
  assert(planCalls == 2 && requestedPlan.supported && !requestedPlan.time && planBefore.time == seven);

  // Statuszeile
  assert(label(tr2("Ladeplan: 80 % bis morgen 07:00", "Plan: 80% by tomorrow 07:00")));
  s.nextPlan.time = view.now + 1800;
  ui::render(view);
  assert(label(tr2("Ladeplan: 80 % bis heute 18:30", "Plan: 80% by today 18:30")));
  s.nextPlan.time = view.now + 3 * 86400;
  ui::render(view);
  assert(label(tr2("Ladeplan: 80 % bis So 18:00", "Plan: 80% by Sun 18:00")));
  s.nextPlan.time = view.now + 9 * 86400;
  ui::render(view);
  assert(label(tr2("Ladeplan: 80 % bis 02.01. 18:00", "Plan: 80% by 02.01. 18:00")));
  s.nextPlan = {true, true, seven, 80};
  s.charging = true;
  s.planOverrun = 4800;
  ui::render(view);
  assert(label(tr2("Lädt · Ziel erst morgen 08:20", "Charging · late, done tomorrow 08:20")));
  s.charging = false;
  ui::render(view);
  assert(label(tr2("Ladeplan: Ziel erst morgen 08:20", "Plan: late, done tomorrow 08:20")));
  s.planOverrun = 200;  // Rechenungenauigkeit
  ui::render(view);
  assert(label(tr2("Ladeplan: 80 % bis morgen 07:00", "Plan: 80% by tomorrow 07:00")));
  view.planButton = false;  // Einstellung aus: alles wie bisher
  ui::render(view);
  assert(!label(ICON_SETTINGS) && !label(tr2("Ladeplan: 80 % bis morgen 07:00", "Plan: 80% by tomorrow 07:00")));
  view.planButton = true;

  // Fremde Änderung, anderes Auto und anderer Ladepunkt schließen die Auswahl
  const std::string set = tr2("Ladeplan: morgen 07:00, 80 %", "Plan: tomorrow 07:00, 80%");
  for (int i = 0; i < 3; ++i) {
    ui::render(view);
    open(set);
    click("+1 h");
    if (i == 0) s.plan.goal = 90;
    if (i == 1) strcpy(s.vehicleName, "db:2");
    if (i == 2) view.loadpoint = 1;
    ui::render(view);
    assert(!label(save));
    s.plan.goal = 80;
  }

  // Alle vier Zeilen passen über „Abbrechen“, der Ladeplan steht oben
  view.priceButton = view.phasesButton = view.limitButton = true;
  s.limitSoc = 90;
  s.priceLimit = {true};
  s.phaseSelection = phases::Selection{0};
  ui::render(view);
  click(ICON_SETTINGS);
  const auto box = [&](const std::string& text) { assert(label(text)); return boundsOf(lv_obj_get_parent(label(text))); };
  const auto a = box(set), b = box(tr2("Ladelimit: 90 %", "Charge limit: 90%")), c = box(tr2("Preisgrenze", "Price limit")),
             d = box(tr2("Phasenwahl: Auto", "Phase selection: Auto")), e = box(tr2("Abbrechen", "Cancel"));
  assert(a.y2 < b.y1 && b.y2 < c.y1 && c.y2 < d.y1 && d.y2 < e.y1);
  const auto text = boundsOf(label(set));
  assert(text.x1 > a.x1 && text.x2 < a.x2);
  click(set);

  // Ohne Ladestand in kWh
  view.priceButton = view.phasesButton = view.limitButton = false;
  s.socBased = false;
  s.plan = s.nextPlan = {true, false, seven, 12.5f};
  ui::render(view);
  open(tr2("Ladeplan: morgen 07:00, 12,5 kWh", "Plan: tomorrow 07:00, 12.5 kWh"));
  // Auch der längste Text bleibt in seiner Zeile
  click(tr2("Zurück", "Back"));
  const auto longText = boundsOf(label(tr2("Ladeplan: morgen 07:00, 12,5 kWh", "Plan: tomorrow 07:00, 12.5 kWh")));
  assert(longText.x1 > 24 && longText.x2 < 455);
  click(tr2("Ladeplan: morgen 07:00, 12,5 kWh", "Plan: tomorrow 07:00, 12.5 kWh"));
  click("+10");
  click("-1");
  assert(label(tr2("Abfahrt morgen 07:00 · Ziel 22 kWh", "By tomorrow 07:00 · target 22 kWh")));
  click(save);
  assert(planCalls == 3 && !requestedPlan.soc && requestedPlan.goal == 22 && planBefore.goal == 12.5f);

  s.plan.goal = 200;  // längster Text der Auswahl wird nicht abgeschnitten
  ui::render(view);
  open(tr2("Ladeplan: morgen 07:00, 200 kWh", "Plan: tomorrow 07:00, 200 kWh"));
  assert(label(tr2("Abfahrt morgen 07:00 · Ziel 200 kWh", "By tomorrow 07:00 · target 200 kWh")));
  click(tr2("Zurück", "Back"));

  view.now = 0;  // ohne Uhrzeit kein Plan
  ui::render(view);
  assert(!label(ICON_SETTINGS));
  touch(false, 300);
}

static void testPhaseSelection() {
  UiView view;
  view.page = 2;
  view.loadpoint = 1;  // A solar page comes before this loadpoint
  view.pageCount = 4;
  view.wifiConnected = true;
  view.stale = false;
  auto& s = view.state;
  s.valid = true;
  s.mode = ChargeMode::Off;
  s.phasesActive = 3;
  auto label = [](const char* text) { return visibleLabel(lv_screen_active(), text); };
  auto click = [&](const char* text) { tap(label(text)); };
  auto open = [&](const char* configured) { click(ICON_SETTINGS); click(configured); };

  ui::render(view);
  assert(!label(ICON_SETTINGS));
  s.phaseSelection.configured = 0;
  ui::render(view);
  assert(!label(ICON_SETTINGS));  // Ab Werk aus: auch bei umschaltbarer Wallbox kein Zahnrad
  view.limitButton = s.connected = s.socBased = true;
  s.limitSoc = 80;
  ui::render(view);
  assert(label("Limit 80 %") && !label(ICON_SETTINGS));  // das Limit bleibt direkt antippbar
  view.limitButton = s.connected = s.socBased = false;
  view.phasesButton = true;
  ui::render(view);
  touch(false, 300);
  open("Phasenwahl: Auto");  // Phase settings also work when unplugged and the mode is off
  assert(label("Aktive Phasen: 3") && label("Auto") && label("1P") && label("3P"));
  click("Auto");
  assert(phaseCalls == 0 && label("Phasenwahl"));
  click("Zurück");
  click("Abbrechen");
  assert(phaseCalls == 0);

  open("Phasenwahl: Auto");
  click("3P");
  assert(phaseCalls == 1 && phasePage == 1 && phaseBefore == 0 && requestedPhases == 3);
  view.pendingPhases = true;
  ui::render(view);
  click(ICON_SETTINGS);
  assert(label("Phasenwahl: Auto") && !label("Phasenwahl: 3P"));
  click("Phasenwahl: Auto");
  assert(!label("3P") && phaseCalls == 1);  // An active 3P is not a configured 3P
  s.phaseSelection.configured = 3;
  s.phasesActive = 1;
  view.pendingPhases = false;
  ui::render(view);
  click("Phasenwahl: 3P");
  assert(label("Aktive Phasen: 1"));

  view.stale = true;
  ui::render(view);
  assert(!label(ICON_SETTINGS) && !label("Phasenwahl"));
  view.stale = false;
  ui::render(view);
  open("Phasenwahl: 3P");
  s.phaseSelection.configured = 1;
  ui::render(view);
  assert(!label("Phasenwahl"));
  open("Phasenwahl: 1P");
  view.readOnly = true;
  ui::render(view);
  assert(!label(ICON_SETTINGS) && !label("Phasenwahl"));
  view.readOnly = false;
  ui::render(view);
  open("Phasenwahl: 1P");
  ++view.page;
  ui::render(view);
  assert(!label("Phasenwahl") && phaseCalls == 1);
  touch(false, 300);

  view.co2Button = s.co2Limit.supported = view.limitButton = s.connected = s.socBased = true;
  s.limitSoc = 80;
  ui::render(view);
  click(ICON_SETTINGS);
  const auto limit = boundsOf(lv_obj_get_parent(label("Ladelimit: 80 %")));
  const auto co2 = boundsOf(lv_obj_get_parent(label("CO2-Grenze")));
  const auto phase = boundsOf(lv_obj_get_parent(label("Phasenwahl: 1P")));
  const auto cancel = boundsOf(lv_obj_get_parent(label("Abbrechen")));
  assert(limit.y2 < co2.y1 && co2.y2 < phase.y1 && phase.y2 < cancel.y1);
  click("Abbrechen");
  assert(phaseCalls == 1);
}

// Weihnachtsgruß: Antworten, Antippen daneben und auf die Karte, Zeitablauf
static int decoAnswers;
static bool decoKept;

static void testDecoAsk() {
  ui::onDecoAnswer([](bool keep) { ++decoAnswers; decoKept = keep; });
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.state.valid = view.state.connected = view.state.charging = true;
  view.state.mode = ChargeMode::Smart;
  view.state.chargePower = 7400;
  ui::setDeco(false);
  ui::render(view);
  assert(!ui::askDeco());  // ohne Deko keine Frage

  ui::setDeco(true);
  const int selections = selectionCount;
  assert(ui::askDeco() && ui::decoAskOpen());
  // Statuszeile unter der großen Zahl: unsichtbar, solange die Karte offen ist (stünde sonst angeschnitten darüber)
  lv_obj_t* power = findLabel(lv_screen_active(), "7,4");
  assert(power);
  lv_obj_t* mid = lv_obj_get_parent(lv_obj_get_parent(power));
  lv_obj_t* status = nullptr;
  for (uint32_t i = 0; i < lv_obj_get_child_count(mid); i++) {
    lv_obj_t* o = lv_obj_get_child(mid, i);
    if (lv_obj_check_type(o, &lv_label_class) && !strncmp(lv_label_get_text(o), "Lädt", 5)) status = o;
  }
  assert(status && lv_obj_get_style_opa(status, 0) == LV_OPA_TRANSP);
  aimAt(findLabel(lv_screen_active(), "Frohe Weihnachten!"));
  touch(true, 100);
  touch(false, 100);
  assert(ui::decoAskOpen() && decoAnswers == 0);  // Antippen der Karte schließt nicht
  point = {240, 380};  // Modusleiste unter der Karte
  touch(true, 100);
  touch(false, 100);
  assert(ui::decoAskOpen() && selectionCount == selections);
  point = {240, 30};  // Kopfzeile: daneben
  touch(true, 100);
  touch(false, 100);
  assert(!ui::decoAskOpen() && decoAnswers == 0);
  assert(lv_obj_get_style_opa(status, 0) == LV_OPA_COVER);

  assert(ui::askDeco());
  aimAt(findLabel(lv_screen_active(), "Behalten"));
  touch(true, 100);
  touch(false, 100);
  assert(!ui::decoAskOpen() && decoAnswers == 1 && decoKept);
  assert(ui::askDeco());  // Deko bleibt an, eine weitere Frage ginge
  aimAt(findLabel(lv_screen_active(), "Ausschalten"));
  touch(true, 100);
  touch(false, 100);
  assert(!ui::decoAskOpen() && decoAnswers == 2 && !decoKept);
  assert(!ui::askDeco());  // sofort zurück zur gewohnten Anzeige

  ui::setDeco(true);
  assert(ui::askDeco());
  touch(false, 61000);  // ohne Antwort schließt sie sich nach einer Minute
  assert(!ui::decoAskOpen() && decoAnswers == 2);
  assert(ui::askDeco());
  ui::setDeco(false);  // Saisonende oder Schalter in den Einstellungen
  assert(!ui::decoAskOpen());
  ui::onDecoAnswer(nullptr);
  assert(selectionCount == selections);
  puts("Christmas greeting touch tests passed");
}

int main(int argc, char**) {
  const bool english = argc > 1;
  lang::set(english ? Lang::En : Lang::De);
  lv_init();
  lv_tick_set_cb(millis);
  static uint16_t buffer[480 * 24];
  lv_display_t* display = lv_display_create(480, 480);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(display, buffer, nullptr, sizeof(buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t* area, uint8_t* pixels) {
    const int width = lv_area_get_width(area);
    for (int y = area->y1; y <= area->y2; ++y)
      memcpy(framebuffer + y * 480 + area->x1, pixels + (y - area->y1) * width * 2, width * 2);
    lv_display_flush_ready(d);
  });
  lv_indev_t* input = lv_indev_create();
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, readTouch);
  lv_indev_set_long_press_time(input, SETTINGS_LONG_PRESS_MS);
  ui::begin([](ChargeMode mode) { selected = mode; ++selectionCount; }, [] { ++settingsCalls; },
            [](int direction) { swipeDirection = direction; }, [] { ++boostCalls; }, [] { ++vehicleCalls; },
            [](bool energy, float value) { ++limitCalls; limitEnergy = energy; requestedLimit = value; },
            [](double before, int value) { ++co2Calls; co2Before = before; requestedCo2 = value; },
            [](uint8_t page, int before, int value) {
              ++phaseCalls; phasePage = page; phaseBefore = before; requestedPhases = value;
            },
            [](const pricelimit::Limit& before, int milli) { ++priceCalls; priceBefore = before; requestedPrice = milli; },
            [](const chargeplan::Plan& before, const chargeplan::Plan& target) { ++planCalls; planBefore = before; requestedPlan = target; });
  testStopHint(english);
  testPriceLimit(english);
  testChargePlan(english);
  testChargeHints();
  testExplicitLimitPicker();
  testLimitDialogPreviewFixtures();
  testLimitDialogPreview();
  testGridPriceTile();
  testFixedSessionTiles(english);
  puts("Dense stop hint layout and passive touch tests passed");
  if (english) return 0;
  testEnergyFlowOrder();
  testLoadpointOverview();
  testLoadpointOverviewPreview();
  testLoadpointLayout();
  testLoadManagementBattery();
  testLoadManagementEnglish();
  testLoadManagementFreshness();
  testLoadManagementScroll();
  testSolarSwipeLayout();
  testChargingSettings();
  testPhaseSelection();
  testDecoAsk();

  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.state.valid = true;
  view.state.mode = ChargeMode::Smart;
  view.pageCount = 3;
  view.state.connected = view.state.charging = true;
  ui::render(view);
  auto* mode = findLabel(lv_screen_active(), "Langsam");
  aimAt(mode);
  touch(true, 3000);
  assert(selectionCount == 0);  // only 2980 ms since the initial press sample
  touch(true, 20);
  assert(selectionCount == 1 && selected == ChargeMode::Off);
  touch(true, 1200);
  touch(false, 100);
  assert(selectionCount == 1 && selected == ChargeMode::Off);
  assert(!findLabel(lv_screen_active(), "Laden stoppen · 3 s halten"));
  view.pendingMode = selected;
  ui::render(view);
  assert(!visibleLabel(lv_screen_active(), "Zum Stoppen 3 s halten"));
  assert(!findLabel(lv_screen_active(), "Ladepunkt ist aus – Modus wählen"));
  assert(findLabel(lv_screen_active(), "Modus wird gesetzt …"));

  view.pendingMode = ChargeMode::None;
  view.state.mode = selected;  // exactly what the state poll has to return
  ui::render(view);
  assert(findLabel(lv_screen_active(), "Ladepunkt ist aus – Modus wählen"));
  assert(!visibleLabel(lv_screen_active(), "Zum Stoppen 3 s halten"));

  aimAt(findLabel(lv_screen_active(), "Schnell"));
  touch(true, 3200);
  touch(false, 100);
  assert(selectionCount == 1);  // holding while already Off must not resume charging

  aimAt(findLabel(lv_screen_active(), "Langsam"));
  touch(true, 100);
  touch(false, 100);
  assert(selectionCount == 2 && selected == ChargeMode::Slow);

  view.state.mode = ChargeMode::Smart;
  view.state.charging = false;  // A paused loadpoint can also be set to Off.
  ui::render(view);
  assert(visibleLabel(lv_screen_active(), "Zum Stoppen 3 s halten"));
  aimAt(findLabel(lv_screen_active(), "Smart"));
  touch(true, 3200);
  touch(false, 100);
  assert(selectionCount == 3 && selected == ChargeMode::Off);
  view.state.connected = false;  // No vehicle does not make the configured mode ineligible.
  ui::render(view);
  assert(visibleLabel(lv_screen_active(), "Zum Stoppen 3 s halten"));
  view.state.connected = true;
  view.state.charging = true;
  ui::render(view);
  aimAt(mode);
  touch(true, 300);
  ++view.page;
  ui::render(view);
  touch(true, 3200);
  touch(false, 100);
  assert(selectionCount == 3);

  aimAt(mode);
  touch(true, 200);
  point.x -= 80;  // drag into the adjacent mode, do not rearm the hold
  touch(true, 3200);
  touch(false, 100);
  assert(selectionCount == 3 && swipeDirection == 1);
  aimAt(mode);

  for (int i = 0; i < 7; i++) {
    view.solar = i == 0;
    view.stale = i == 1;
    view.wifiConnected = i != 2;
    view.readOnly = i == 3;
    view.state.valid = i != 4;
    view.pendingMode = i == 5 ? ChargeMode::Fast : ChargeMode::None;
    view.state.mode = i == 6 ? ChargeMode::None : ChargeMode::Smart;
    ui::render(view);
    assert(!visibleLabel(lv_screen_active(), "Zum Stoppen 3 s halten"));
    touch(true, 3200);
    touch(false, 100);
    assert(selectionCount == 3);
  }

  view.pendingMode = ChargeMode::None;
  view.state.mode = ChargeMode::Smart;
  ui::render(view);
  aimAt(findLabel(lv_screen_active(), "Schnell"));
  touch(true, 1000);
  view.stale = true;
  ui::render(view);
  view.stale = false;
  ui::render(view);
  touch(true, 2200);
  touch(false, 100);
  assert(selectionCount == 3);  // recovering during a hold must not rearm Off

  touch(true, 2900);
  touch(false, 100);
  assert(selectionCount == 4 && selected == ChargeMode::Fast);
  touch(true, 3200);
  touch(false, 100);
  assert(selectionCount == 5 && selected == ChargeMode::Off);

  settingsCalls = vehicleCalls = boostCalls = 0;
  testTouchPin();

  puts("Energy-flow layout, loadpoint layout, charging settings and stop-charging touch tests passed");
}
