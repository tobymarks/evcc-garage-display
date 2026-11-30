// Host-side touch test: no Wi-Fi, firmware or wallbox needed.
#include <assert.h>
#include <lvgl.h>

#include "icons.h"
#include "lang.h"
#include "ui.h"

static uint32_t ticks = 60000;
static bool pressed;
static lv_point_t point;
static ChargeMode selected = ChargeMode::None;
static int selectionCount;
static int swipeDirection;

uint32_t millis() { return ticks; }

static void readTouch(lv_indev_t*, lv_indev_data_t* data) {
  data->point = point;
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void touch(bool down, uint32_t duration) {
  pressed = down;
  for (uint32_t i = 0; i < duration; i += 20) {
    ticks += 20;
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

static lv_obj_t* findPageDots(lv_obj_t* screen) {
  for (uint32_t i = 0; i < lv_obj_get_child_count(screen); ++i) {
    auto* obj = lv_obj_get_child(screen, i);
    auto* first = lv_obj_get_child(obj, 0);
    if (first && lv_obj_get_width(first) == 10 && lv_obj_get_height(first) == 10) return obj;
  }
  return nullptr;
}

static void testLoadpointLayout() {
  UiView view;
  view.wifiConnected = true;
  view.stale = false;
  view.co2Button = true;
  view.limitButton = true;
  view.pageCount = 3;
  auto& s = view.state;
  s.valid = s.connected = s.charging = s.hasGrid = true;
  s.mode = ChargeMode::Smart;
  s.vehicleSoc = 50;
  s.socBased = true;
  s.limitSoc = 80;
  s.chargePower = 7500;
  s.chargedEnergy = 3710;
  s.chargeDuration = 1120;
  s.sessionSolarPct = 30;
  s.pvPower = 2000;
  s.gridPower = 5500;
  s.co2Limit.supported = true;
  ui::render(view);
  auto* screen = lv_screen_active();
  lv_obj_update_layout(screen);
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
  for (uint32_t i = 0; i < lv_obj_get_child_count(dots); ++i)
    assert(lv_obj_has_flag(lv_obj_get_child(dots, i), LV_OBJ_FLAG_HIDDEN) == (i >= view.pageCount));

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

int main() {
  lang::set(Lang::De);
  lv_init();
  lv_tick_set_cb(millis);
  static uint16_t buffer[480 * 24];
  lv_display_t* display = lv_display_create(480, 480);
  lv_display_set_buffers(display, buffer, nullptr, sizeof(buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
  lv_indev_t* input = lv_indev_create();
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_read_cb(input, readTouch);
  lv_indev_set_long_press_time(input, SETTINGS_LONG_PRESS_MS);
  ui::begin([](ChargeMode mode) { selected = mode; ++selectionCount; }, [] {},
            [](int direction) { swipeDirection = direction; });
  testEnergyFlowOrder();
  testLoadpointLayout();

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
  assert(!findLabel(lv_screen_active(), "Ladepunkt ist aus – Modus wählen"));
  assert(findLabel(lv_screen_active(), "Modus wird gesetzt …"));

  view.pendingMode = ChargeMode::None;
  view.state.mode = selected;  // exactly what the state poll has to return
  ui::render(view);
  assert(findLabel(lv_screen_active(), "Ladepunkt ist aus – Modus wählen"));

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
  aimAt(findLabel(lv_screen_active(), "Smart"));
  touch(true, 3200);
  touch(false, 100);
  assert(selectionCount == 3 && selected == ChargeMode::Off);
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

  for (int i = 0; i < 6; i++) {
    view.solar = i == 0;
    view.stale = i == 1;
    view.wifiConnected = i != 2;
    view.readOnly = i == 3;
    view.state.valid = i != 4;
    view.pendingMode = i == 5 ? ChargeMode::Fast : ChargeMode::None;
    ui::render(view);
    touch(true, 3200);
    touch(false, 100);
    assert(selectionCount == 3);
  }

  view.pendingMode = ChargeMode::None;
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

  puts("Energy-flow layout, loadpoint layout and stop-charging touch tests passed");
}
