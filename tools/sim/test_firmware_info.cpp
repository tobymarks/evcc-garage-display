// Real LVGL pointer input; no panel or controller access.
#include <cassert>
#include <cstdio>
#include <cstring>
#include <lvgl.h>

#include "fw_version.h"
#include "icons.h"
#include "lang.h"
#include "preview.h"
#include "touch_pin.h"
#include "ui.h"

static uint32_t ticks = 60000;
static bool pressed;
static lv_point_t point;
static int changes, settings, pages, messageTaps;
static touchpin::Gate* gate;
uint32_t millis() { return ticks; }

static void pointer(lv_indev_t* input, lv_indev_data_t* data) {
  // Convert the desired logical test coordinate to a raw panel coordinate.
  lv_area_t raw{point.x, point.y, point.x, point.y};
  lv_display_rotate_area(lv_indev_get_display(input), &raw);
  data->point = {raw.x1, raw.y1};
  if (pressed && lv_indev_get_state(input) == LV_INDEV_STATE_RELEASED) {
    if (gate) gate->notePress(ticks);
    ui::notePointerDown(input, raw.x1, raw.y1);
  }
  data->state = pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

static void touch(bool down, int duration = 40) {
  pressed = down;
  for (int i = 0; i < duration; i += 20) {
    ticks += 20;
    if (gate) ui::updateTouchPin();
    lv_timer_handler();
  }
}

static void move(lv_point_t end) {
  const auto start = point;
  for (int n = 1; n <= 8; ++n) {
    point = {start.x + (end.x - start.x) * n / 8, start.y + (end.y - start.y) * n / 8};
    touch(true, 20);
  }
}

static void drag(lv_point_t start, int dx, int dy, int delay = 40) {
  point = start;
  touch(true, delay);
  move({start.x + dx, start.y + dy});
  touch(false);
}

static void tap(lv_point_t p, int duration = 40) {
  point = p;
  touch(true, duration);
  touch(false);
}

static lv_obj_t* label(lv_obj_t* obj, const char* text) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN)) return nullptr;
  if (lv_obj_check_type(obj, &lv_label_class) && !strcmp(lv_label_get_text(obj), text)) return obj;
  for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
    if (auto* found = label(lv_obj_get_child(obj, i), text)) return found;
  }
  return nullptr;
}

static lv_area_t bounds(lv_obj_t* obj) {
  assert(obj);
  lv_area_t area;
  lv_obj_get_coords(obj, &area);
  return area;
}

static lv_point_t center(lv_obj_t* obj) {
  const auto a = bounds(obj);
  return {(a.x1 + a.x2) / 2, (a.y1 + a.y2) / 2};
}

static lv_obj_t* version() {
  auto* top = label(lv_layer_top(), FW_VERSION);
  return top ? top : label(lv_screen_active(), FW_VERSION);
}

static lv_obj_t* closeButton(bool english) {
  const char* text = english ? "Close" : "Schließen";
  auto* close = label(lv_layer_top(), text);
  if (!close) close = label(lv_screen_active(), text);
  assert(close && "firmware card needs a labeled close button");
  return lv_obj_get_parent(close);
}

static void assertLayout(bool english) {
  auto* build = version();
  assert(build);
  lv_obj_update_layout(build);
  auto* card = lv_obj_get_parent(build);
  auto* title = label(card, english ? "Installed display firmware" : "Installierte Display-Firmware");
  auto* close = closeButton(english);
  const auto frame = bounds(card), caption = bounds(title), text = bounds(build), button = bounds(close);
  for (const auto& a : {caption, text, button}) {
    assert(a.x1 > frame.x1 && a.x2 < frame.x2 && a.y1 > frame.y1 && a.y2 < frame.y2);
  }
  assert(caption.y2 < text.y1 && text.y2 < button.y1);
  const auto closeText = bounds(lv_obj_get_child(close, 0));
  assert(closeText.x1 > button.x1 && closeText.x2 < button.x2 && closeText.y1 > button.y1 && closeText.y2 < button.y2);
}

int main(int argc, char**) {
  const bool english = argc > 1;
  lang::set(english ? Lang::En : Lang::De);
  lv_init();
  lv_tick_set_cb(millis);
  static uint16_t pixels[480 * 48];
  auto* disp = lv_display_create(480, 480);
  lv_display_set_color_format(disp, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(disp, pixels, nullptr, sizeof pixels, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(disp, [](lv_display_t* d, const lv_area_t*, uint8_t*) { lv_display_flush_ready(d); });
  auto* input = lv_indev_create();
  lv_indev_set_type(input, LV_INDEV_TYPE_POINTER);
  lv_indev_set_long_press_time(input, SETTINGS_LONG_PRESS_MS);
  lv_indev_set_read_cb(input, pointer);
  ui::begin([](ChargeMode) { ++changes; }, [] { ++settings; }, [](int d) { pages += d; }, [] { ++changes; },
            [] { ++changes; }, [](bool, float) { ++changes; }, [](double, int) { ++changes; },
            [](uint8_t, int, int) { ++changes; }, [](const pricelimit::Limit&, int) { ++changes; },
            [](const chargeplan::Plan&, const chargeplan::Plan&) { ++changes; });
  ui::onMessageTap([] { ++messageTaps; });
  ui::showMain();
  auto* main = lv_screen_active();
  UiView view;
  view.state.valid = view.state.connected = view.state.hasBoost = true;
  view.state.mode = ChargeMode::Smart;
  view.state.batterySoc = 53;
  view.boostButton = true;
  strcpy(view.state.title, "Garage");
  const lv_point_t title{145, 30};

  ui::render(view);
  drag(title, 0, 130);
  assert(!version() && changes == 0 && settings == 0 && pages == 0);
  view.firmwareInfo = true;
  for (bool night : {false, true}) for (bool connected : {true, false}) for (int count : {1, 2}) {
    view.wifiConnected = connected;
    view.stale = !connected;
    view.pageCount = count;
    strcpy(view.clock, connected ? "10:03" : "");
    ui::setNight(night);
    ui::render(view);
    lv_obj_update_layout(main);
    changes = settings = pages = 0;
    auto* batteryLabel = label(main, english ? ICON_BATTERY " 53%" : ICON_BATTERY " 53 %");
    const auto boost = connected ? center(batteryLabel) : lv_point_t{385, 35};
    assert(!version());
    drag(title, 0, 130);
    assert(version() && "enabled downward header swipe must show the installed build");
    assertLayout(english);
    assert(changes == 0 && settings == 0 && pages == 0);
    tap(title, SETTINGS_LONG_PRESS_MS + 200);
    tap(boost);
    tap({160, 410});
    drag(title, -130, 0);
    assert(version() && changes == 0 && settings == 0 && pages == 0);
    tap(center(closeButton(english)));
    assert(!version() && changes == 0 && settings == 0 && pages == 0);

    drag({title.x, 70}, 0, 130);
    drag({title.x, 58}, 0, -55);
    tap(title);
    assert(!version() && changes == 0 && settings == 0 && pages == 0);
    drag(title, 0, 130, 700);
    assert(!version() && settings == 0);
    drag(title, 0, 130, SETTINGS_LONG_PRESS_MS + 200);
    assert(!version() && settings == 1);
    drag(title, -130, 0);
    assert(!version() && pages == count - 1);
    if (connected) {
      auto* battery = lv_obj_get_parent(batteryLabel);
      const lv_point_t padded{bounds(battery).x1 - 4, boost.y};
      assert(lv_obj_hit_test(battery, &padded) && lv_obj_has_flag(battery, LV_OBJ_FLAG_CLICKABLE));
      tap(padded);
      assert(changes == 1);
      drag(padded, 0, 130);
      assert(version() && changes == 1 && settings == 1);
      tap(center(closeButton(english)));
    }
  }
  for (auto rotation : {LV_DISPLAY_ROTATION_90, LV_DISPLAY_ROTATION_180, LV_DISPLAY_ROTATION_270}) {
    lv_display_set_rotation(disp, rotation);
    drag(title, 0, 130);
    assert(version());
    tap(center(closeButton(english)));
    assert(!version());
  }
  lv_display_set_rotation(disp, LV_DISPLAY_ROTATION_0);
  // Starting in the rightmost header space works even without a clock.
  drag({455, 30}, 0, 130);
  assert(version());
  tap(center(closeButton(english)));
  // End the opening gesture on Close: only a fresh press may dismiss the card.
  drag(title, 0, 275);
  assert(version());
  tap(center(closeButton(english)));
  // An old title press must not arm a new finger that starts outside the header.
  tap(title);
  drag({title.x, 80}, 0, 130);
  drag(title, 65, 75);
  assert(!version());

  const touchpin::Record record{};
  touchpin::Gate locked({}, touchpin::Stored::Present, record);
  gate = &locked;
  ui::setTouchPin(gate);
  const auto generation = locked.generation();
  drag(title, 0, 130);
  assert(version() && !ui::pinDialogOpen() && !locked.allows(ticks));
  tap(title, SETTINGS_LONG_PRESS_MS + 200);
  tap(center(closeButton(english)));
  assert(!version() && !ui::pinDialogOpen() && locked.generation() == generation);
  tap(title);
  assert(ui::pinDialogOpen());
  ui::showMain();

  drag(title, 0, 130);
  assert(version());
  ui::showMessage(ICON_WIFI_OFF, "WLAN einrichten", "Setup");
  assert(!version() && label(lv_screen_active(), "WLAN einrichten"));
  drag(title, 0, 130);
  assert(!version() && messageTaps == 0);
  ui::showMain();
  drag(title, 0, 130);
  assert(version());
  // A setting change during a press must not pass that press through to the locked title.
  point = title;
  touch(true);
  view.firmwareInfo = false;
  ui::render(view);
  touch(true);
  touch(false);
  assert(!version() && !ui::pinDialogOpen() && locked.generation() == generation);
  // Repeat open/close; no overlay remains allocated in the object tree.
  const auto ordinaryChildren = lv_obj_get_child_count(main);
  view.firmwareInfo = true;
  ui::render(view);
  for (int i = 0; i < 10; ++i) {
    drag(title, 0, 130);
    tap(center(closeButton(english)));
    assert(!version() && lv_obj_get_child_count(main) == ordinaryChildren);
  }
  view.firmwareInfo = false;
  ui::render(view);
  assert(!version());
  drag(title, 0, 130);
  assert(!version());
  EvccState fixture;
  bool stale = true;
  assert(preview::scene("e61firmware", fixture, stale) && "E61 fixture must be recognized");
  assert(fixture.valid && !stale && fixture.smartCostCo2);
  assert(preview::firmwareInfoScene("e61firmware") && !preview::firmwareInfoScene("lowco2"));
  static constexpr char longTitle[] = "E61 Garage mit langem Namen X";
  static_assert(sizeof longTitle <= sizeof fixture.title);
  memcpy(fixture.title, longTitle, sizeof longTitle);
  preview::Session session;
  auto renderPreview = [&] {
    auto sample = view;
    sample.readOnly = session.active(ticks);
    sample.firmwareInfoPreview = session.firmwareInfo(ticks);
    if (sample.readOnly) {
      sample.state = fixture;
      sample.stale = stale;
      sample.wifiConnected = true;
    }
    ui::render(sample);
  };
  auto invalid = view;
  invalid.firmwareInfoPreview = true;
  ui::render(invalid);
  assert(!version());

  ui::showMain();
  touch(false);
  auto* previewScreen = lv_screen_active();
  const auto baselineChildren = lv_obj_get_child_count(previewScreen);
  changes = settings = pages = 0;
  session.begin(ticks, preview::OverviewScene::None, true);
  ui::setNight(false);
  renderPreview();
  assert(lv_screen_active() == previewScreen);
  assert(session.firmwareInfo(ticks));
  assert(version() && "preview initially shows the card");
  assertLayout(english);
  const auto light = lv_obj_get_style_bg_color(lv_obj_get_parent(version()), LV_PART_MAIN);
  ui::setNight(true);
  assert(version() && "preview remains visible after a theme switch");
  assertLayout(english);
  assert(!lv_color_eq(light, lv_obj_get_style_bg_color(lv_obj_get_parent(version()), LV_PART_MAIN)));
  assert(!lv_obj_has_flag(closeButton(english), LV_OBJ_FLAG_CLICKABLE));
  tap(center(closeButton(english)));
  tap(title, SETTINGS_LONG_PRESS_MS + 200);
  tap({160, 410});
  drag(title, -130, 0);
  assert(version() && changes == 0 && settings == 0 && pages == 0 && !ui::pinDialogOpen());

  // Reset during a press, then switch to an ordinary preview and finally expire.
  point = title;
  touch(true);
  session.end();
  renderPreview();
  touch(false);
  assert(!version() && !ui::pinDialogOpen());
  session.begin(ticks, preview::OverviewScene::None, true);
  renderPreview();
  assert(version());
  session.begin(ticks, preview::OverviewScene::None);
  renderPreview();
  assert(session.active(ticks) && !version());
  const auto started = ticks;
  session.begin(started, preview::OverviewScene::None, true);
  ticks = started + PREVIEW_DURATION_MS - 1;
  renderPreview();
  assert(version());
  ++ticks;
  assert(session.expired(ticks));
  renderPreview();
  assert(!version() && lv_obj_get_child_count(previewScreen) == baselineChildren);
  assert(!ui::pinDialogOpen() && locked.generation() == generation && !locked.allows(ticks));
  assert(changes == 0 && settings == 0 && pages == 0);
  std::printf("Firmware info pointer/layout checks passed (%s)\n", english ? "EN" : "DE");
}
