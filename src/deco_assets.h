// Erzeugt von tools/gen_deco.py – nicht von Hand ändern.
#pragma once

#include <lvgl.h>

#ifdef __cplusplus
extern "C" {
#endif

// Kennzeichnet die Masken der Deko: deco.cpp zeichnet sie ohne Kopie direkt aus dem Speicher
#define DECO_IMAGE_FLAG LV_IMAGE_FLAGS_USER1

// Maske (A8) mit ihrer Lage: (x, y) ist die linke obere Ecke relativ zum Bezugspunkt der Grafik
typedef struct {
  int16_t x, y;
  lv_image_dsc_t img;
} deco_sprite_t;

enum { DECO_HAT_BOLT, DECO_HAT_SUN };
enum { DECO_HAT_RED, DECO_HAT_WHITE, DECO_HAT_RIM };
enum { DECO_STAR_GLOW, DECO_STAR_FILL, DECO_STAR_RIM };

#define DECO_DOT_SIZES 3
#define DECO_DOT_SUB 4  // Viertelpixel
#define DECO_CRYSTAL_SIZES 2
#define DECO_CRYSTAL_TURNS 6  // Drehung in Schritten zu 10°
#define DECO_CRYSTAL_SUB 2  // halbe Pixel
#define DECO_BULBS 12
#define DECO_LIGHTS_H 32  // Höhe der Lichterkette samt Schein
#define DECO_SLEIGH_FRAMES 8  // ein Schritt der Rentiere
#define DECO_SLEIGH_X1 -21  // Ausdehnung um den Bezugspunkt
#define DECO_SLEIGH_Y1 -25
#define DECO_SLEIGH_X2 77
#define DECO_SLEIGH_Y2 5

extern const float deco_dot_r[DECO_DOT_SIZES];
extern const deco_sprite_t deco_dot[DECO_DOT_SIZES][DECO_DOT_SUB * DECO_DOT_SUB];
extern const float deco_crystal_r[DECO_CRYSTAL_SIZES];
extern const deco_sprite_t deco_crystal[DECO_CRYSTAL_SIZES][DECO_CRYSTAL_TURNS][DECO_CRYSTAL_SUB * DECO_CRYSTAL_SUB];
extern const deco_sprite_t deco_wire;
extern const deco_sprite_t deco_bulb[DECO_BULBS];
extern const deco_sprite_t deco_shine[DECO_BULBS];
extern const lv_point_t deco_bulb_glow[DECO_BULBS];
extern const deco_sprite_t deco_glow;
extern const deco_sprite_t deco_hat[2][3];
extern const deco_sprite_t deco_star[3];
extern const deco_sprite_t deco_sleigh_gold[DECO_SLEIGH_FRAMES];
extern const deco_sprite_t deco_sleigh_red[DECO_SLEIGH_FRAMES];
extern const deco_sprite_t deco_sleigh_green;

#ifdef __cplusplus
}
#endif
