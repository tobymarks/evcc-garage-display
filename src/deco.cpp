#include "deco.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "board.h"
#include "deco_assets.h"
#include "icons.h"
// Für den eigenen Bild-Decoder (Aufbau von lv_image_decoder_dsc_t)
#include "src/draw/lv_image_decoder_private.h"

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

namespace {

constexpr int W = LCD_WIDTH, H = LCD_HEIGHT;
constexpr int LIGHTS_X = (W - 480) / 2;  // Die Lichtergrafik ist 480 Pixel breit.
constexpr uint32_t TICK_MS = 40;  // 25 Bilder je Sekunde
constexpr float TAU = 6.2831853f;
// LVGL merkt sich je Bild 32 neu zu zeichnende Bereiche, darüber zeichnet es den ganzen Bildschirm.
// Der Schnee fasst seine Flocken deshalb zu wenigen Bereichen zusammen.
constexpr int FLAKES = 22;
constexpr int MAX_AREAS = 10;
constexpr int AVOID_PAD = 3;  // so weit bleiben Flocken von Text weg
constexpr int MAX_AVOID = 16, MAX_COVER = 8, MAX_CAPS = 5, MAX_EXTEND = 2;
constexpr float SLEIGH_SCALE = 0.72f;  // wie in tools/gen_deco.py
constexpr float FLY_S = 7.5f;          // so lange braucht der Schlitten über den Bildschirm
constexpr int SPARKS = 40;
// Schneehaube: Maske mit so vielen Zeilen über und unter der Oberkante der Fläche
constexpr int CAP_UP = 8, CAP_ROWS = 16, CAP_MAX_W = W;
constexpr int HAT_EXT = 30;  // so weit ragt die Mütze über das Symbol hinaus

bool on = false, night = false, awake = true, covered = false, charging = false;
float chaseSpeed = 1;  // Birnen je Sekunde
lv_obj_t* back;
lv_obj_t* front;
lv_timer_t* timer;
uint32_t lastTick;
float clock;  // Sekunden Animation seit dem Einschalten

uint32_t seed = 0x2512u;
float rnd() {
  seed = seed * 1664525u + 1013904223u;
  return (seed >> 8) * (1.0f / 16777216.0f);
}

lv_color_t rgb(uint8_t r, uint8_t g, uint8_t b) { return lv_color_make(r, g, b); }

bool overlaps(const lv_area_t& a, const lv_area_t& b) {
  return a.x1 <= b.x2 && a.x2 >= b.x1 && a.y1 <= b.y2 && a.y2 >= b.y1;
}
bool inside(const lv_area_t& a, const lv_area_t& b) {
  return a.x1 >= b.x1 && a.y1 >= b.y1 && a.x2 <= b.x2 && a.y2 <= b.y2;
}
lv_area_t join(const lv_area_t& a, const lv_area_t& b) {
  return {LV_MIN(a.x1, b.x1), LV_MIN(a.y1, b.y1), LV_MAX(a.x2, b.x2), LV_MAX(a.y2, b.y2)};
}
int32_t size(const lv_area_t& a) { return (a.x2 - a.x1 + 1) * (a.y2 - a.y1 + 1); }

lv_area_t spriteArea(const deco_sprite_t& s, int x, int y) {
  return {x + s.x, y + s.y, x + s.x + (int32_t)s.img.header.w - 1, y + s.y + (int32_t)s.img.header.h - 1};
}

// Maske in der Farbe color zeichnen (LVGL färbt A8-Bilder mit recolor)
void drawImage(lv_layer_t* layer, const lv_image_dsc_t& img, const lv_area_t& area, lv_color_t color, lv_opa_t opa) {
  if (opa <= LV_OPA_MIN || !overlaps(area, layer->_clip_area)) return;
  lv_draw_image_dsc_t d;
  lv_draw_image_dsc_init(&d);
  d.src = &img;
  d.recolor = color;
  d.opa = opa;
  lv_draw_image(layer, &d, &area);
}

void drawSprite(lv_layer_t* layer, const deco_sprite_t& s, int x, int y, lv_color_t color, lv_opa_t opa) {
  drawImage(layer, s.img, spriteArea(s, x, y), color, opa);
}

lv_opa_t opaOf(float a) { return (lv_opa_t)LV_CLAMP(0, (int)(a * 255 + 0.5f), 255); }

// Zustand der Deko liegt im PSRAM: Der interne RAM ist knapp, und außerhalb der Saison braucht es ihn gar nicht
void* allocPsram(size_t n) {
#ifdef ESP_PLATFORM
  return heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
  return malloc(n);
#endif
}

// Ohne Bild-Cache kopiert der eingebaute Decoder ein A8-Bild bei jedem Zeichnen in einen neuen Puffer –
// bei 25 Bildern je Sekunde viele Anforderungen im knappen internen RAM, für die Kette je 10 KB. Die Masken
// der Deko (DECO_IMAGE_FLAG) liegen schon fertig im Speicher und werden direkt gezeichnet.
lv_result_t decoderInfo(lv_image_decoder_t*, lv_image_decoder_dsc_t* dsc, lv_image_header_t* header) {
  if (dsc->src_type != LV_IMAGE_SRC_VARIABLE) return LV_RESULT_INVALID;
  const lv_image_dsc_t* img = (const lv_image_dsc_t*)dsc->src;
  if (!(img->header.flags & DECO_IMAGE_FLAG) || img->header.cf != LV_COLOR_FORMAT_A8) return LV_RESULT_INVALID;
  *header = img->header;
  return LV_RESULT_OK;
}

lv_result_t decoderOpen(lv_image_decoder_t*, lv_image_decoder_dsc_t* dsc) {
  // lv_image_dsc_t ist genauso aufgebaut wie lv_draw_buf_t (LVGL nutzt das selbst für fertige Puffer)
  dsc->decoded = (const lv_draw_buf_t*)dsc->src;
  return LV_RESULT_OK;
}

void decoderClose(lv_image_decoder_t*, lv_image_decoder_dsc_t*) {}

// ---------- Schnee ----------

struct Flake {
  float x0, y, r, vy, amp, f, ph;
  int x, yi;  // zuletzt gezeichnet: Bezugspunkt in ganzen Pixeln, Maske und Fläche
  const deco_sprite_t* sprite;
  lv_area_t area;
  bool shown;
};
Flake* flakes;  // FLAKES Stück

void spawn(Flake& f, bool anywhere) {
  f.r = 0.9f + powf(rnd(), 1.7f) * 1.9f;
  f.x0 = rnd() * W;
  f.y = anywhere ? rnd() * H : -6 - rnd() * 60;
  f.vy = 11 + f.r * 10 + rnd() * 5;
  f.amp = 4 + rnd() * 10;
  f.f = 0.2f + rnd() * 0.4f;
  f.ph = rnd() * TAU;
  f.shown = false;
}

// Kleine Flocken sind Punkte, größere Kristalle, die sich beim Fallen langsam drehen
const deco_sprite_t* flakeSprite(const Flake& f, float x, float y) {
  const float fx = x - floorf(x), fy = y - floorf(y);
  if (f.r > 2.05f) {
    const float sector = TAU / 6;  // drei Striche: alle 60° dasselbe Bild
    float turn = fmodf(f.ph + y * 0.01f, sector);
    if (turn < 0) turn += sector;
    const int k = LV_MIN((int)(turn / sector * DECO_CRYSTAL_TURNS), DECO_CRYSTAL_TURNS - 1);
    const int q = (int)(fy * DECO_CRYSTAL_SUB) * DECO_CRYSTAL_SUB + (int)(fx * DECO_CRYSTAL_SUB);
    return &deco_crystal[f.r < 2.45f ? 0 : 1][k][q];
  }
  const int q = (int)(fy * DECO_DOT_SUB) * DECO_DOT_SUB + (int)(fx * DECO_DOT_SUB);
  return &deco_dot[f.r < 1.2f ? 0 : f.r < 1.6f ? 1 : 2][q];
}

lv_opa_t flakeOpa(const Flake& f) { return opaOf(night ? 0.5f + f.r / 2.8f * 0.45f : 0.6f + f.r * 0.12f); }

// Texte ohne Hintergrund (Flocken bleiben weg) und Flächen mit Hintergrund (verdecken Flocken)
lv_obj_t* avoidObj[MAX_AVOID];
lv_obj_t* coverObj[MAX_COVER];
int avoidCount, coverCount;
lv_area_t avoidArea[MAX_AVOID], coverArea[MAX_COVER];
int avoidShown, coverShown;

// Fläche, die der Text eines Labels wirklich einnimmt – auch zentrierter Text in einer breiten Zeile
bool textArea(lv_obj_t* o, lv_area_t& a) {
  lv_obj_get_coords(o, &a);
  if (!lv_obj_check_type(o, &lv_label_class)) return true;
  const char* text = lv_label_get_text(o);
  if (!text || !text[0] || lv_obj_get_style_text_opa(o, LV_PART_MAIN) <= LV_OPA_MIN) return false;
  lv_area_t c;
  lv_obj_get_content_coords(o, &c);
  const int32_t cw = lv_area_get_width(&c);
  lv_point_t size;
  lv_text_get_size(&size, text, lv_obj_get_style_text_font(o, LV_PART_MAIN), lv_obj_get_style_text_letter_space(o, LV_PART_MAIN),
                   lv_obj_get_style_text_line_space(o, LV_PART_MAIN), cw, LV_TEXT_FLAG_NONE);
  const int32_t w = LV_MIN(size.x, cw);
  if (w <= 0) return false;
  int32_t x1 = c.x1;
  const lv_text_align_t align = lv_obj_get_style_text_align(o, LV_PART_MAIN);
  if (align == LV_TEXT_ALIGN_CENTER)
    x1 += (cw - w) / 2;
  else if (align == LV_TEXT_ALIGN_RIGHT)
    x1 = c.x2 + 1 - w;
  a = {x1, c.y1, x1 + w - 1, c.y1 + LV_MIN(size.y, lv_area_get_height(&c)) - 1};
  return true;
}

bool shownOnScreen(lv_obj_t* o) { return !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN) && lv_obj_is_visible(o); }

void collect() {
  avoidShown = coverShown = 0;
  for (int i = 0; i < avoidCount; i++) {
    lv_area_t a;
    if (!shownOnScreen(avoidObj[i]) || !textArea(avoidObj[i], a)) continue;
    lv_area_increase(&a, AVOID_PAD, AVOID_PAD);
    avoidArea[avoidShown++] = a;
  }
  for (int i = 0; i < coverCount; i++)
    if (shownOnScreen(coverObj[i])) lv_obj_get_coords(coverObj[i], &coverArea[coverShown++]);
}

bool hiddenBehind(const lv_area_t& a) {
  if (a.y1 >= H || a.y2 < 0 || a.x1 >= W || a.x2 < 0) return true;
  for (int i = 0; i < avoidShown; i++)
    if (overlaps(a, avoidArea[i])) return true;
  for (int i = 0; i < coverShown; i++)
    if (inside(a, coverArea[i])) return true;
  return false;
}

// Bereiche zusammenfassen, bis höchstens limit übrig sind – zuerst die, deren Vereinigung am wenigsten zusätzlich
// neu zeichnet. Überlappende werden immer zusammengefasst.
void invalidate(lv_obj_t* obj, lv_area_t* a, int n, int limit) {
  while (n > 1) {
    int bi = 0, bj = 1;
    int32_t best = INT32_MAX;
    for (int i = 0; i < n; i++)
      for (int j = i + 1; j < n; j++) {
        const int32_t grow = size(join(a[i], a[j])) - size(a[i]) - size(a[j]);
        if (grow < best) {
          best = grow;
          bi = i;
          bj = j;
        }
      }
    if (best > 0 && n <= limit) break;
    a[bi] = join(a[bi], a[bj]);
    a[bj] = a[--n];
  }
  for (int i = 0; i < n; i++) lv_obj_invalidate_area(obj, &a[i]);
}

void updateSnow(float dt) {
  lv_area_t dirty[FLAKES * 2];
  int n = 0;
  for (int i = 0; i < FLAKES; i++) {
    Flake& f = flakes[i];
    f.y += f.vy * dt;
    if (f.y > H + 8) {
      if (f.shown) dirty[n++] = f.area;
      spawn(f, false);
    }
    const float x = f.x0 + f.amp * sinf(clock * f.f * TAU + f.ph);
    const deco_sprite_t* s = flakeSprite(f, x, f.y);
    const int ix = (int)floorf(x), iy = (int)floorf(f.y);
    const lv_area_t a = spriteArea(*s, ix, iy);
    const bool show = !hiddenBehind(a);
    if (show != f.shown || (show && (s != f.sprite || ix != f.x || iy != f.yi))) {
      if (f.shown && show && overlaps(f.area, a)) {
        dirty[n++] = join(f.area, a);
      } else {
        if (f.shown) dirty[n++] = f.area;
        if (show) dirty[n++] = a;
      }
    }
    f.shown = show;
    f.sprite = s;
    f.x = ix;
    f.yi = iy;
    f.area = a;
  }
  invalidate(back, dirty, n, MAX_AREAS);
}

// ---------- Rentierschlitten ----------

struct Spark {
  float x, y, vx, vy, life, age, r;
};
Spark* sparks;  // höchstens SPARKS Stück
int sparkCount;
struct {
  bool flying, drawn;
  uint32_t start;
  int laneY;  // Bezugspunkt (Kufe) für eine Bahn mit der Mitte laneY
  int x, y, frame;
  lv_area_t area;  // zuletzt gezeichnet: Schlitten und Funken
} sleigh;

const deco_sprite_t& sparkSprite(const Spark& s, int& ix, int& iy) {
  const float r = s.r * (0.6f + 0.4f * (1 - s.age / s.life));
  ix = (int)floorf(s.x);
  iy = (int)floorf(s.y);
  const int q = (int)((s.y - iy) * DECO_DOT_SUB) * DECO_DOT_SUB + (int)((s.x - ix) * DECO_DOT_SUB);
  return deco_dot[r < 1.2f ? 0 : r < 1.6f ? 1 : 2][q];
}

void updateSleigh(float dt, uint32_t now) {
  if (!sleigh.flying && !sparkCount && !sleigh.drawn) return;
  if (sleigh.flying) {
    const float elapsed = (now - sleigh.start) / 1000.0f;
    const float p = elapsed / FLY_S;
    if (p > 1) {
      sleigh.flying = false;
    } else {
      sleigh.x = (int)lroundf(-110 * SLEIGH_SCALE - 20 + (W + 150 * SLEIGH_SCALE + 40) * p);
      sleigh.y = sleigh.laneY + (int)lroundf(2.2f * sinf(p * TAU * 2.5f));
      sleigh.frame = (int)(elapsed * 9 / TAU * DECO_SLEIGH_FRAMES) % DECO_SLEIGH_FRAMES;
      if (sparkCount < SPARKS) {  // Funken aus den Kufen
        Spark& s = sparks[sparkCount++];
        s.x = sleigh.x - 26 * SLEIGH_SCALE + rnd() * 6;
        s.y = sleigh.y + 3 * SLEIGH_SCALE + rnd() * 5;
        s.vx = -18 - rnd() * 14;
        s.vy = 6 + rnd() * 16;
        s.life = 0.8f + rnd() * 0.8f;
        s.age = 0;
        s.r = 0.6f + rnd() * 1.3f;
      }
    }
  }
  for (int i = 0; i < sparkCount;) {
    Spark& s = sparks[i];
    s.age += dt;
    s.x += s.vx * dt;
    s.y += s.vy * dt;
    if (s.age >= s.life)
      sparks[i] = sparks[--sparkCount];
    else
      i++;
  }
  // Neu zu zeichnen ist, wo Schlitten und Funken eben waren und wo sie jetzt sind: ein Bereich
  bool any = false;
  lv_area_t a{};
  auto add = [&](const lv_area_t& b) {
    a = any ? join(a, b) : b;
    any = true;
  };
  if (sleigh.flying)
    add({sleigh.x + DECO_SLEIGH_X1, sleigh.y + DECO_SLEIGH_Y1, sleigh.x + DECO_SLEIGH_X2, sleigh.y + DECO_SLEIGH_Y2});
  for (int i = 0; i < sparkCount; i++) {
    int ix, iy;
    const deco_sprite_t& s = sparkSprite(sparks[i], ix, iy);
    add(spriteArea(s, ix, iy));
  }
  if (any || sleigh.drawn) {
    lv_area_t dirty = !sleigh.drawn ? a : any ? join(sleigh.area, a) : sleigh.area;
    lv_obj_invalidate_area(back, &dirty);
  }
  sleigh.area = a;
  sleigh.drawn = any;
}

void onBackDraw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  const lv_color_t snow = night ? lv_color_white() : rgb(128, 150, 196);
  for (int i = 0; i < FLAKES; i++) {
    const Flake& f = flakes[i];
    if (f.shown) drawSprite(layer, *f.sprite, f.x, f.yi, snow, flakeOpa(f));
  }
  const lv_color_t spark = night ? rgb(255, 214, 110) : rgb(214, 150, 0);
  for (int i = 0; i < sparkCount; i++) {
    const Spark& s = sparks[i];
    int ix, iy;
    const deco_sprite_t& sprite = sparkSprite(s, ix, iy);
    drawSprite(layer, sprite, ix, iy, spark, opaOf((night ? 0.9f : 0.85f) * (1 - s.age / s.life)));
  }
  if (sleigh.flying) {
    const int f = sleigh.frame;
    drawSprite(layer, deco_sleigh_gold[f], sleigh.x, sleigh.y, night ? rgb(255, 206, 102) : rgb(190, 128, 0),
               night ? opaOf(0.95f) : opaOf(0.9f));
    drawSprite(layer, deco_sleigh_red[f], sleigh.x, sleigh.y, rgb(255, 59, 48), LV_OPA_COVER);
    drawSprite(layer, deco_sleigh_green, sleigh.x, sleigh.y, rgb(15, 222, 65), LV_OPA_COVER);  // E-Schlitten
  }
}

// ---------- Lichterkette ----------

float bulbK[DECO_BULBS];  // Helligkeit je Birne, 0–1
uint8_t lightsWait;

void updateLights() {
  if (!charging && lightsWait++ % 3) return;  // zum Funkeln genügen gut 8 Bilder je Sekunde
  for (int i = 0; i < DECO_BULBS; i++) {
    if (charging) {  // Lauflicht: eine Welle über je vier Birnen
      const float c = (1 + cosf(TAU * (i - clock * chaseSpeed) / 4)) / 2;
      bulbK[i] = 0.25f + 0.75f * c * c * c;
    } else {
      bulbK[i] = 0.82f + 0.18f * sinf(clock * (0.8f + fmodf(i * 0.37f, 0.9f)) + i * 1.7f);
    }
  }
  lv_obj_invalidate(front);
}

void onFrontDraw(lv_event_t* e) {
  lv_layer_t* layer = lv_event_get_layer(e);
  const lv_color_t palette[4] = {rgb(255, 84, 76), rgb(255, 197, 49), rgb(62, 219, 122), rgb(92, 170, 255)};
  const lv_color_t dim = night ? rgb(20, 22, 50) : rgb(120, 120, 130);
  const float glow = night ? 0.55f : 0.3f;
  for (int i = 0; i < DECO_BULBS; i++)
    drawSprite(layer, deco_glow, LIGHTS_X + deco_bulb_glow[i].x, deco_bulb_glow[i].y, palette[i % 4],
               opaOf(glow * bulbK[i]));
  drawSprite(layer, deco_wire, LIGHTS_X, 0, night ? rgb(99, 102, 138) : rgb(110, 111, 124), opaOf(0.9f));
  for (int i = 0; i < DECO_BULBS; i++) {
    const float k = bulbK[i];
    drawSprite(layer, deco_bulb[i], LIGHTS_X, 0, lv_color_mix(palette[i % 4], dim, opaOf(0.35f + 0.65f * k)),
               LV_OPA_COVER);
    drawSprite(layer, deco_shine[i], LIGHTS_X, 0, lv_color_white(), opaOf(0.55f * k));
  }
}

// ---------- Schneehauben ----------

struct CapShape {
  float inset, base, drip, fade, ds;
};
constexpr CapShape TILE_SHAPE = {0.3f, 2.2f, 4.6f, 16, 3.2f};
constexpr CapShape PILL_SHAPE = {0.62f, 2.6f, 3.2f, 26, 4.2f};

struct CapSlot {
  lv_obj_t* obj;
  deco::Cap kind;
  int w, r;  // erzeugt für diese Breite und diesen Eckenradius
  uint8_t* fill;
  uint8_t* rim;
  lv_image_dsc_t fillImg, rimImg;
};
CapSlot caps[MAX_CAPS];
int capCount;

void setImage(lv_image_dsc_t& img, const uint8_t* data, int w) {
  memset(&img, 0, sizeof(img));
  img.header.magic = LV_IMAGE_HEADER_MAGIC;
  img.header.cf = LV_COLOR_FORMAT_A8;
  img.header.flags = DECO_IMAGE_FLAG;
  img.header.w = w;
  img.header.h = CAP_ROWS;
  img.header.stride = w;
  img.data_size = w * CAP_ROWS;
  img.data = data;
}

// Haube auf der Oberkante: liegt mit kleinen Hügeln oben auf und hängt mit ein paar Tropfen über die Kante,
// an den Enden läuft sie in der Rundung der Ecken aus. Gerechnet je Spalte mit vier Teilspalten.
void buildCap(CapSlot& c, int w, int r) {
  const CapShape& o = c.kind == deco::Cap::Pill ? PILL_SHAPE : TILE_SHAPE;
  uint32_t s = c.kind == deco::Cap::Pill ? 5 : 11 + (&c - caps) * 7 + w;
  auto R = [&s]() {
    s = s * 1664525u + 1013904223u;
    return s / 4294967296.0f;
  };
  const float x0 = r * o.inset, x1 = w - r * o.inset;
  struct Bump {
    float c, a, s;
  };
  Bump bumps[24], drips[16];
  const int nB = LV_CLAMP(3, (int)lroundf((x1 - x0) / 30), 24);
  for (int i = 0; i < nB; i++) bumps[i] = {x0 + (i + 0.5f) * (x1 - x0) / nB + (R() - 0.5f) * 12, 0.8f + R() * 1.8f, 8 + R() * 9};
  const int nD = LV_CLAMP(2, (int)lroundf((x1 - x0) / 46), 16);
  for (int i = 0; i < nD; i++) drips[i] = {x0 + 14 + R() * (x1 - x0 - 28), 1.5f + R() * (o.drip - 1.5f), o.ds + R() * 2.2f};

  constexpr int SUB = 4;
  constexpr float RIM = 0.8f;  // Kontur im hellen Design
  memset(c.fill, 0, w * CAP_ROWS);
  memset(c.rim, 0, w * CAP_ROWS);
  for (int x = 0; x < w; x++) {
    float fill[CAP_ROWS] = {}, rim[CAP_ROWS] = {};
    for (int k = 0; k < SUB; k++) {
      const float px = x + (k + 0.5f) / SUB;
      const float a = LV_MIN(1.0f, LV_MIN((px - x0) / o.fade, (x1 - px) / o.fade));
      if (a <= 0) continue;
      const float taper = a < 1 ? (1 - cosf(TAU / 2 * a)) / 2 : 1.0f;
      const float dx = px < r ? r - px : px > w - r ? px - (w - r) : 0;
      const float edge = dx > 0 ? r - sqrtf(LV_MAX(0.0f, (float)r * r - dx * dx)) : 0;
      float up = o.base, down = 1.4f;
      for (int i = 0; i < nB; i++) up += bumps[i].a * expf(-powf((px - bumps[i].c) / bumps[i].s, 2));
      for (int i = 0; i < nD; i++) down += drips[i].a * expf(-powf((px - drips[i].c) / drips[i].s, 2));
      const float top = edge - up * taper + CAP_UP, bottom = edge + down * LV_MIN(1.0f, taper * 1.6f) + CAP_UP;
      for (int j = 0; j < CAP_ROWS; j++) {
        fill[j] += LV_CLAMP(0.0f, LV_MIN(j + 1.0f, bottom) - LV_MAX((float)j, top), 1.0f);
        rim[j] += LV_CLAMP(0.0f, LV_MIN(j + 1.0f, bottom + RIM) - LV_MAX((float)j, top - RIM), 1.0f);
      }
    }
    for (int j = 0; j < CAP_ROWS; j++) {
      c.fill[j * w + x] = opaOf(fill[j] / SUB);
      c.rim[j * w + x] = opaOf(rim[j] / SUB);
    }
  }
  setImage(c.fillImg, c.fill, w);
  setImage(c.rimImg, c.rim, w);
  c.w = w;
  c.r = r;
}

void onCapExtent(lv_event_t* e) {
  if (on) lv_event_set_ext_draw_size(e, CAP_UP + 1);
}

void onCapDraw(lv_event_t* e) {
  CapSlot& c = caps[(intptr_t)lv_event_get_user_data(e)];
  if (!on || !c.fill) return;
  lv_area_t a;
  lv_obj_get_coords(c.obj, &a);
  const int w = lv_area_get_width(&a), h = lv_area_get_height(&a);
  if (w < 48 || w > CAP_MAX_W) return;
  const int r = LV_MIN((int)lv_obj_get_style_radius(c.obj, LV_PART_MAIN), LV_MIN(w, h) / 2);
  if (w != c.w || r != c.r) buildCap(c, w, r);
  lv_layer_t* layer = lv_event_get_layer(e);
  const lv_area_t area = {a.x1, a.y1 - CAP_UP, a.x1 + w - 1, a.y1 - CAP_UP + CAP_ROWS - 1};
  if (!night) drawImage(layer, c.rimImg, area, rgb(112, 130, 172), opaOf(0.6f));
  drawImage(layer, c.fillImg, area, night ? rgb(238, 242, 251) : rgb(228, 236, 248), LV_OPA_COVER);
}

// ---------- Mütze, Stern, Ränder ----------

lv_obj_t* hatIcon;
lv_obj_t* extendObj[MAX_EXTEND];
int extendPx[MAX_EXTEND], extendCount;

void onHatExtent(lv_event_t* e) {
  if (on) lv_event_set_ext_draw_size(e, HAT_EXT);
}

// Die Mütze sitzt auf dem Blitz oben rechts bzw. mitten auf der Sonne – so deckend wie das Symbol selbst
void onHatDraw(lv_event_t* e) {
  if (!on) return;
  lv_obj_t* o = hatIcon;
  const char* text = lv_label_get_text(o);
  const bool sun = !strcmp(text, ICON_SUN);
  if (!sun && strcmp(text, ICON_BOLT)) return;
  // wie das Label: eigene Deckkraft mal der der Eltern (Einblenden beim Wechsel des Ladepunkts)
  const lv_opa_t opa = (lv_opa_t)(lv_obj_get_style_text_opa(o, LV_PART_MAIN) *
                                  lv_obj_get_style_opa_recursive(o, LV_PART_MAIN) / 255);
  if (opa <= LV_OPA_MIN) return;
  const lv_font_t* font = lv_obj_get_style_text_font(o, LV_PART_MAIN);
  lv_font_glyph_dsc_t g;
  if (!lv_font_get_glyph_dsc(font, &g, sun ? 0xE000 : 0xE001, 0)) return;
  // Lage der Glyphe wie beim Zeichnen des Labels
  lv_area_t c;
  lv_obj_get_content_coords(o, &c);
  const int gx = c.x1 + g.ofs_x, gy = c.y1 + (font->line_height - font->base_line) - g.box_h - g.ofs_y;
  const int x = sun ? gx + g.box_w / 2 : gx + 20, y = sun ? gy + g.box_h / 2 - 12 : gy + 4;
  const deco_sprite_t* hat = deco_hat[sun ? DECO_HAT_SUN : DECO_HAT_BOLT];
  lv_layer_t* layer = lv_event_get_layer(e);
  drawSprite(layer, hat[DECO_HAT_RED], x, y, night ? rgb(240, 68, 58) : rgb(224, 51, 43), opa);
  drawSprite(layer, hat[DECO_HAT_WHITE], x, y, lv_color_white(), opa);
  if (!night) drawSprite(layer, hat[DECO_HAT_RIM], x, y, rgb(40, 41, 62), (lv_opa_t)(opa * 28 / 100));
}

void onExtent(lv_event_t* e) {
  if (on) lv_event_set_ext_draw_size(e, (int32_t)(intptr_t)lv_event_get_user_data(e));
}

void refreshExtents() {
  for (int i = 0; i < capCount; i++) lv_obj_refresh_ext_draw_size(caps[i].obj);
  if (hatIcon) lv_obj_refresh_ext_draw_size(hatIcon);
  for (int i = 0; i < extendCount; i++) lv_obj_refresh_ext_draw_size(extendObj[i]);
}

// ---------- Ablauf ----------

void updateTimer() {
  if (!timer) return;
  if (on && awake) {
    lastTick = lv_tick_get();
    lv_timer_resume(timer);
  } else {
    lv_timer_pause(timer);
  }
}

void tick(lv_timer_t*) {
  const uint32_t now = lv_tick_get();
  const float dt = LV_MIN((now - lastTick) / 1000.0f, 0.1f);
  lastTick = now;
  // Unter einem Auswahlfenster oder auf dem Hinweisbildschirm sieht man nichts davon
  if (covered || lv_screen_active() != lv_obj_get_screen(back)) return;
  clock += dt;
  lv_obj_update_layout(back);  // nach einer neuen Anzeige stehen die Texte sonst noch an der alten Stelle
  collect();
  updateSnow(dt);
  updateSleigh(dt, now);
  updateLights();
}

lv_obj_t* makeLayer(lv_obj_t* screen, int h, lv_event_cb_t draw) {
  lv_obj_t* o = lv_obj_create(screen);
  lv_obj_remove_style_all(o);
  lv_obj_set_size(o, W, h);
  // Berührungen gehen durch die Deko hindurch an die Tasten darunter
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(o, draw, LV_EVENT_DRAW_MAIN, nullptr);
  return o;
}

// LVGL 9.2 schickt DRAW_POST nur, wenn der neu zu zeichnende Bereich das Objekt selbst berührt; den Zusatzrand
// (ext_draw_size) zählt es dabei nur mit OVERFLOW_VISIBLE mit. Ohne das radierte jede Flocke, jeder Funke knapp
// über der Kante Kappe bzw. Mütze dort weg, bis ein größerer Bereich sie wieder ganz zeichnete
// (tools/sim/test_deco.cpp). Die Kinder dieser Objekte liegen innen, ihnen ändert das Flag nichts.
void drawsOutside(lv_obj_t* obj) { lv_obj_add_flag(obj, LV_OBJ_FLAG_OVERFLOW_VISIBLE); }

}  // namespace

void deco::createBack(lv_obj_t* screen) {
  lv_image_decoder_t* decoder = lv_image_decoder_create();
  lv_image_decoder_set_info_cb(decoder, decoderInfo);
  lv_image_decoder_set_open_cb(decoder, decoderOpen);
  lv_image_decoder_set_close_cb(decoder, decoderClose);
  back = makeLayer(screen, H, onBackDraw);
  timer = lv_timer_create(tick, TICK_MS, nullptr);
  lv_timer_pause(timer);
}

void deco::createFront(lv_obj_t* screen) { front = makeLayer(screen, DECO_LIGHTS_H, onFrontDraw); }

void deco::avoid(lv_obj_t* obj) {
  if (avoidCount < MAX_AVOID) avoidObj[avoidCount++] = obj;
}

void deco::cover(lv_obj_t* obj, Cap cap) {
  if (coverCount < MAX_COVER) coverObj[coverCount++] = obj;
  if (cap == Cap::None || capCount >= MAX_CAPS) return;
  CapSlot& c = caps[capCount];
  c.obj = obj;
  c.kind = cap;
  drawsOutside(obj);
  lv_obj_add_event_cb(obj, onCapExtent, LV_EVENT_REFR_EXT_DRAW_SIZE, nullptr);
  lv_obj_add_event_cb(obj, onCapDraw, LV_EVENT_DRAW_POST, (void*)(intptr_t)capCount);
  capCount++;
}

void deco::hat(lv_obj_t* icon) {
  hatIcon = icon;
  drawsOutside(icon);
  lv_obj_add_event_cb(icon, onHatExtent, LV_EVENT_REFR_EXT_DRAW_SIZE, nullptr);
  lv_obj_add_event_cb(icon, onHatDraw, LV_EVENT_DRAW_POST, nullptr);
}

void deco::extend(lv_obj_t* obj, int px) {
  if (extendCount >= MAX_EXTEND) return;
  extendObj[extendCount] = obj;
  extendPx[extendCount++] = px;
  lv_obj_add_event_cb(obj, onExtent, LV_EVENT_REFR_EXT_DRAW_SIZE, (void*)(intptr_t)px);
}

void deco::setEnabled(bool value) {
  if (value == on || !back || !front) return;
  if (value && !flakes) flakes = (Flake*)allocPsram(sizeof(Flake) * FLAKES);
  if (value && !sparks) sparks = (Spark*)allocPsram(sizeof(Spark) * SPARKS);
  if (value && (!flakes || !sparks)) return;  // ohne Speicher keine Deko
  on = value;
  if (on) {
    for (int i = 0; i < capCount; i++) {
      CapSlot& c = caps[i];
      if (!c.fill) c.fill = (uint8_t*)allocPsram(CAP_MAX_W * CAP_ROWS);
      if (!c.rim) c.rim = (uint8_t*)allocPsram(CAP_MAX_W * CAP_ROWS);
      if (!c.fill || !c.rim) {  // ohne Speicher eben ohne Schneehaube
        free(c.fill);
        free(c.rim);
        c.fill = c.rim = nullptr;
      }
      c.w = 0;
    }
    for (int i = 0; i < FLAKES; i++) spawn(flakes[i], true);
    sparkCount = 0;
    sleigh.flying = sleigh.drawn = false;
    clock = 0;
    lightsWait = 0;
    for (float& k : bulbK) k = 0.9f;
    lv_obj_remove_flag(back, LV_OBJ_FLAG_HIDDEN);
    lv_obj_remove_flag(front, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(back, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(front, LV_OBJ_FLAG_HIDDEN);
  }
  refreshExtents();
  updateTimer();
}

bool deco::enabled() { return on; }

void deco::setNight(bool value) { night = value; }

void deco::setAwake(bool value) {
  if (value == awake) return;
  awake = value;
  updateTimer();
}

void deco::setCovered(bool value) { covered = value; }

void deco::setCharging(bool value, float kw) {
  charging = value;
  chaseSpeed = LV_CLAMP(0.8f, kw * 0.62f, 8.0f);
}

void deco::fly(int laneY) {
  if (!on) return;
  sleigh.flying = true;
  sleigh.start = lv_tick_get();
  sleigh.laneY = laneY - (DECO_SLEIGH_Y1 + DECO_SLEIGH_Y2) / 2;
}

void deco::land() {
  sleigh.flying = false;
  sparkCount = 0;
}

void deco::drawStar(lv_layer_t* layer, int x, int y) {
  if (!on) return;
  if (night) {
    drawSprite(layer, deco_star[DECO_STAR_GLOW], x, y, rgb(255, 205, 80), opaOf(0.75f));
    drawSprite(layer, deco_star[DECO_STAR_FILL], x, y, rgb(255, 203, 69), LV_OPA_COVER);
  } else {
    drawSprite(layer, deco_star[DECO_STAR_FILL], x, y, rgb(242, 178, 0), LV_OPA_COVER);
    drawSprite(layer, deco_star[DECO_STAR_RIM], x, y, rgb(176, 122, 0), LV_OPA_COVER);
  }
}
