// Host-side redraw test for the seasonal decoration: after every animation step the incrementally redrawn
// frame must equal a full redraw. A difference is a glitch that stays on the display until something larger
// is redrawn – e.g. a snow cap or the hat erased by a snowflake passing just outside the object that draws it
// (LVGL only sends DRAW_POST when the redrawn area touches the object itself, see deco::cover / deco::hat).
// Same setup as the device (src/display.cpp): partial rendering with a 48-line buffer into a framebuffer.
#include <lvgl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lang.h"
#include "preview.h"
#include "ui.h"

static constexpr int W = 480, H = 480, BUF_LINES = 48;
static uint16_t framebuffer[W * H], incremental[W * H];
static uint32_t ticks = 60000;

uint32_t millis() { return ticks; }

static void flush(lv_display_t* display, const lv_area_t* area, uint8_t* px) {
  const uint16_t* src = (const uint16_t*)px;
  for (int y = area->y1; y <= area->y2; y++)
    for (int x = area->x1; x <= area->x2; x++) framebuffer[y * W + x] = *src++;
  lv_display_flush_ready(display);
}

enum Extra { None, Sleigh, Greeting };

// Shows a preview scene and runs the decoration for `steps` ticks; returns the number of glitched steps
static int run(const char* scene, bool solar, Extra extra, bool night, int steps) {
  UiView view;
  bool stale = false;
  const bool known = solar ? preview::solarScene(scene, view.state, view.solarData, view.hour)
                           : preview::scene(scene, view.state, stale);
  if (!known) {
    fprintf(stderr, "Unknown preview scene %s\n", scene);
    exit(1);
  }
  if (solar) {
    view.solar = true;
    view.page = 1;
    view.pageCount = 2;
  }
  view.wifiConnected = true;
  view.stale = stale;
  strcpy(view.clock, "12:19");
  strcpy(view.lastUpdate, "12:19");
  ui::setNight(night);
  ui::showMain();
  ui::render(view);
  if (extra == Sleigh) ui::chargeStarted();
  if (extra == Greeting && !ui::askDeco()) {
    fprintf(stderr, "Greeting did not open on %s\n", scene);
    exit(1);
  }

  int glitched = 0;
  for (int step = 1; step <= steps; step++) {
    ticks += 40;  // one decoration tick
    if (step % 75 == 0) ui::render(view);  // fresh data every few seconds, like on the device
    lv_timer_handler();
    lv_refr_now(nullptr);  // timers that ran after the refresh (animations) may have invalidated more
    memcpy(incremental, framebuffer, sizeof(framebuffer));
    lv_obj_invalidate(lv_screen_active());
    lv_refr_now(nullptr);
    int x1 = W, y1 = H, x2 = -1, y2 = -1;
    for (int y = 0; y < H; y++) {
      for (int x = 0; x < W; x++) {
        if (incremental[y * W + x] == framebuffer[y * W + x]) continue;
        if (x < x1) x1 = x;
        if (x > x2) x2 = x;
        if (y < y1) y1 = y;
        if (y > y2) y2 = y;
      }
    }
    if (x2 < 0) continue;
    if (!glitched)
      printf("%s%s%s: step %d differs from a full redraw in [%d,%d..%d,%d]\n", scene,
             extra == Sleigh ? " with sleigh" : extra == Greeting ? " with greeting" : "", night ? " (dark)" : "", step,
             x1, y1, x2, y2);
    glitched++;
  }
  if (extra == Greeting) ui::closeDecoAsk();
  return glitched;
}

int main() {
  lang::set(Lang::De);
  lv_init();
  lv_tick_set_cb(millis);
  static uint16_t buffer[W * BUF_LINES];
  lv_display_t* display = lv_display_create(W, H);
  lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);
  lv_display_set_buffers(display, buffer, nullptr, sizeof(buffer), LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_display_set_flush_cb(display, flush);

  ui::begin([](ChargeMode) {}, []() {}, [](int) {});
  ui::setDeco(true);
  ui::setAwake(true);
  int glitched = 0;
  for (bool night : {false, true}) {
    glitched += run("charging", false, Sleigh, night, 200);  // sleigh and sparks pass the hat on the bolt
    glitched += run("nocar", false, None, night, 100);       // hat on the sun, caps on tiles and mode pill
    glitched += run("pv", true, None, night, 100);           // solar page: star on the chart, hat, caps
    glitched += run("start", false, Greeting, night, 100);   // greeting card with its snow cap
  }
  if (glitched) {
    printf("Seasonal decoration: %d steps left glitches that a full redraw does not show\n", glitched);
    return 1;
  }
  printf("Seasonal decoration redraw tests passed\n");
  return 0;
}
