#!/usr/bin/env python3
"""Erzeugt die Grafiken der saisonalen Deko: src/deco_assets.h und src/deco_assets.c.

Aufruf aus dem Projektverzeichnis: python3 tools/gen_deco.py  (braucht Pillow und numpy)

Jede Grafik ist eine Maske im LVGL-Format A8 (je Pixel nur die Deckkraft). Das Display färbt sie beim
Zeichnen passend zum Design ein; mehrfarbige Grafiken bestehen aus mehreren Masken, die nacheinander
gezeichnet werden. Gezeichnet wird achtfach vergrößert und dann verkleinert – das ergibt saubere Kanten.
Formen wie im abgestimmten Entwurf: Schneeflocken, Lichterkette, Mütze, Stern und Rentierschlitten.
"""
import math
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SS = 8  # Überabtastung


# ---------- Zeichnen ----------

def mul(m, n):
    """Affine Abbildung m nach n (erst n, dann m). Form (a, b, c, d, e, f): x' = a x + c y + e, y' = b x + d y + f"""
    a, b, c, d, e, f = m
    A, B, C, D, E, F = n
    return (a * A + c * B, b * A + d * B, a * C + c * D, b * C + d * D, a * E + c * F + e, b * E + d * F + f)


def T(x, y):
    return (1, 0, 0, 1, x, y)


def R(angle):
    c, s = math.cos(angle), math.sin(angle)
    return (c, s, -s, c, 0, 0)


def S(k):
    return (k, 0, 0, k, 0, 0)


def cubic(p0, p1, p2, p3, n=28):
    out = []
    for i in range(1, n + 1):
        t = i / n
        u = 1 - t
        out.append((u ** 3 * p0[0] + 3 * u * u * t * p1[0] + 3 * u * t * t * p2[0] + t ** 3 * p3[0],
                    u ** 3 * p0[1] + 3 * u * u * t * p1[1] + 3 * u * t * t * p2[1] + t ** 3 * p3[1]))
    return out


def quad(p0, p1, p2, n=24):
    out = []
    for i in range(1, n + 1):
        t = i / n
        u = 1 - t
        out.append((u * u * p0[0] + 2 * u * t * p1[0] + t * t * p2[0], u * u * p0[1] + 2 * u * t * p1[1] + t * t * p2[1]))
    return out


class Canvas:
    """Zeichenfläche w × h Pixel; der Bezugspunkt der Grafik liegt bei (ox, oy)."""

    def __init__(self, w, h, ox=0, oy=0):
        self.w, self.h, self.ox, self.oy = w, h, ox, oy
        self.img = Image.new("L", (w * SS, h * SS), 0)
        self.draw = ImageDraw.Draw(self.img)
        self.stack = [T(ox, oy)]

    def push(self, *ms):
        m = self.stack[-1]
        for n in ms:
            m = mul(m, n)
        self.stack.append(m)

    def pop(self):
        self.stack.pop()

    def scale(self):
        a, b, c, d, _, _ = self.stack[-1]
        return math.sqrt(abs(a * d - b * c))

    def map(self, pts):
        a, b, c, d, e, f = self.stack[-1]
        return [((a * x + c * y + e) * SS, (b * x + d * y + f) * SS) for x, y in pts]

    def poly(self, pts, v=255):
        self.draw.polygon(self.map(pts), fill=v)

    def ellipse(self, cx, cy, rx, ry, rot=0.0, v=255):
        c, s = math.cos(rot), math.sin(rot)
        pts = []
        for i in range(128):
            t = 2 * math.pi * i / 128
            x, y = rx * math.cos(t), ry * math.sin(t)
            pts.append((cx + x * c - y * s, cy + x * s + y * c))
        self.poly(pts, v)

    def circle(self, cx, cy, r, v=255):
        self.ellipse(cx, cy, r, r, 0, v)

    def rrect_path(self, x, y, w, h, r):
        pts = []
        for cx, cy, a0 in ((x + w - r, y + r, -90), (x + w - r, y + h - r, 0), (x + r, y + h - r, 90), (x + r, y + r, 180)):
            for i in range(17):
                a = math.radians(a0 + 90 * i / 16)
                pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
        return pts

    def stroke(self, pts, width, v=255, closed=False):
        """Linie mit runden Enden und Ecken (wie lineCap/lineJoin = round)"""
        p = self.map(pts)
        if closed:
            p = p + [p[0]]
        r = width * self.scale() * SS / 2
        for (x0, y0), (x1, y1) in zip(p, p[1:]):
            dx, dy = x1 - x0, y1 - y0
            n = math.hypot(dx, dy)
            if n == 0:
                continue
            nx, ny = -dy / n * r, dx / n * r
            self.draw.polygon([(x0 + nx, y0 + ny), (x1 + nx, y1 + ny), (x1 - nx, y1 - ny), (x0 - nx, y0 - ny)], fill=v)
        for x, y in p:
            self.draw.ellipse([x - r, y - r, x + r, y + r], fill=v)

    def mask(self):
        return np.asarray(self.img.reduce(SS), dtype=np.uint8)


# ---------- Ausgabe ----------

class Out:
    def __init__(self):
        self.maps = []   # C-Quelltext der Pixeldaten
        self.decls = []  # Header
        self.defs = []   # Sprite-Tabellen
        self.bytes = 0

    def sprite(self, name, mask, ox, oy):
        """Maske auf den belegten Bereich zuschneiden; liefert den Initialisierer eines deco_sprite_t.
        (ox, oy): Bezugspunkt der Grafik in der Maske (ganze Pixel)"""
        ys, xs = np.nonzero(mask)
        if len(xs) == 0:
            x0 = y0 = 0
            m = np.zeros((1, 1), dtype=np.uint8)
        else:
            x0, x1, y0, y1 = xs.min(), xs.max() + 1, ys.min(), ys.max() + 1
            m = mask[y0:y1, x0:x1]
        h, w = m.shape
        data = m.tobytes()
        self.bytes += len(data)
        rows = [", ".join("0x%02x" % b for b in data[i:i + 24]) for i in range(0, len(data), 24)]
        self.maps.append("static const uint8_t %s_map[%d] = {\n  %s\n};\n" % (name, len(data), ",\n  ".join(rows)))
        return ("{%d, %d, {.header = {.magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .flags = DECO_IMAGE_FLAG, "
                ".w = %d, .h = %d, .stride = %d}, .data_size = %d, .data = %s_map}}"
                % (int(x0) - ox, int(y0) - oy, w, h, w, len(data), name))

    def table(self, ctype, name, dims, items):
        """Tabelle mit beliebig vielen Dimensionen; items als verschachtelte Listen von Initialisierern"""
        def fmt(x, depth):
            if isinstance(x, list):
                inner = (",\n" + "  " * (depth + 1)).join(fmt(i, depth + 1) for i in x)
                return "{\n" + "  " * (depth + 1) + inner + "\n" + "  " * depth + "}"
            return x
        dim = "".join("[%s]" % d for d in dims)
        self.decls.append("extern const %s %s%s;" % (ctype, name, dim))
        self.defs.append("const %s %s%s = %s;\n" % (ctype, name, dim, fmt(items, 0)))


out = Out()
consts = []


def const(name, value, comment=""):
    consts.append("#define %s %s%s" % (name, value, ("  // " + comment) if comment else ""))


# ---------- Schneeflocken ----------
# Runde Flocken in drei Größen, jeweils um Viertelpixel verschoben gezeichnet: So gleiten sie weich,
# obwohl das Display nur ganze Pixel kennt. Größere Flocken sind kleine Kristalle mit drei Strichen.
DOT_R = [1.0, 1.4, 1.8]
DOT_SUB = 4
DOT_N = 6
dots = []
for ri, r in enumerate(DOT_R):
    row = []
    for qy in range(DOT_SUB):
        for qx in range(DOT_SUB):
            c = Canvas(DOT_N, DOT_N)
            c.circle(DOT_N // 2 + qx / DOT_SUB, DOT_N // 2 + qy / DOT_SUB, r)
            row.append(out.sprite("deco_dot_%d_%d" % (ri, qy * DOT_SUB + qx), c.mask(), DOT_N // 2, DOT_N // 2))
    dots.append(row)
const("DECO_DOT_SIZES", len(DOT_R))
const("DECO_DOT_SUB", DOT_SUB, "Viertelpixel")
out.table("float", "deco_dot_r", ["DECO_DOT_SIZES"], ["%.2ff" % r for r in DOT_R])
out.table("deco_sprite_t", "deco_dot", ["DECO_DOT_SIZES", "DECO_DOT_SUB * DECO_DOT_SUB"], dots)

CRYSTAL_R = [2.3, 2.7]
CRYSTAL_TURNS = 6   # 60° wiederholen sich: Schritte zu 10°
CRYSTAL_SUB = 2
CRYSTAL_N = 14
crystals = []
for ri, r in enumerate(CRYSTAL_R):
    turns = []
    for k in range(CRYSTAL_TURNS):
        subs = []
        for qy in range(CRYSTAL_SUB):
            for qx in range(CRYSTAL_SUB):
                c = Canvas(CRYSTAL_N, CRYSTAL_N)
                cx, cy = CRYSTAL_N // 2 + qx / CRYSTAL_SUB, CRYSTAL_N // 2 + qy / CRYSTAL_SUB
                L = r * 1.75
                for j in range(3):
                    a = math.radians(k * 60 / CRYSTAL_TURNS) + j * math.pi / 3
                    c.stroke([(cx - L * math.cos(a), cy - L * math.sin(a)), (cx + L * math.cos(a), cy + L * math.sin(a))], 1.05)
                subs.append(out.sprite("deco_crystal_%d_%d_%d" % (ri, k, qy * CRYSTAL_SUB + qx), c.mask(), CRYSTAL_N // 2, CRYSTAL_N // 2))
        turns.append(subs)
    crystals.append(turns)
const("DECO_CRYSTAL_SIZES", len(CRYSTAL_R))
const("DECO_CRYSTAL_TURNS", CRYSTAL_TURNS, "Drehung in Schritten zu 10°")
const("DECO_CRYSTAL_SUB", CRYSTAL_SUB, "halbe Pixel")
out.table("float", "deco_crystal_r", ["DECO_CRYSTAL_SIZES"], ["%.2ff" % r for r in CRYSTAL_R])
out.table("deco_sprite_t", "deco_crystal",
          ["DECO_CRYSTAL_SIZES", "DECO_CRYSTAL_TURNS", "DECO_CRYSTAL_SUB * DECO_CRYSTAL_SUB"], crystals)

# ---------- Lichterkette ----------
# Hängt in vier Bögen am oberen Rand, je Bogen drei Birnen. Draht und Fassungen sind eine Maske,
# jede Birne hat ihren Glaskörper und ein Glanzlicht; der Schein ist ein weicher Kreis.
ANCHOR = [-12, 110, 240, 370, 492]
SAG = 9
TILTS = [0.12, -0.08, 0.17, -0.15, 0.05, -0.18, 0.1, -0.04, 0.16, -0.12, 0.07, -0.17]
LIGHTS_H = 32
GLOW_R = 12


def wire_point(s, u):
    x0, x1 = ANCHOR[s], ANCHOR[s + 1]
    y0, cy = 1, 1 + 2 * SAG
    return ((1 - u) ** 2 * x0 + 2 * (1 - u) * u * (x0 + x1) / 2 + u * u * x1, (1 - u) ** 2 * y0 + 2 * (1 - u) * u * cy + u * u * y0)


wire = Canvas(480, LIGHTS_H)
for s in range(len(ANCHOR) - 1):
    x0, x1 = ANCHOR[s], ANCHOR[s + 1]
    wire.stroke([(x0, 1)] + quad((x0, 1), ((x0 + x1) / 2, 1 + 2 * SAG), (x1, 1), 40), 1.1)
bulbs, shines, glows = [], [], []
i = 0
for s in range(len(ANCHOR) - 1):
    for u in (0.2, 0.5, 0.8):
        wx, wy = wire_point(s, u)
        tilt = TILTS[i]
        wire.push(T(wx, wy), R(tilt))
        wire.poly([(-1.6, -0.5), (1.6, -0.5), (1.6, 3.1), (-1.6, 3.1)])  # Fassung
        wire.pop()
        body = Canvas(480, LIGHTS_H)
        body.push(T(wx, wy), R(tilt))
        body.ellipse(0, 7.2, 3.3, 4.5)
        bulbs.append(out.sprite("deco_bulb_%d" % i, body.mask(), 0, 0))
        shine = Canvas(480, LIGHTS_H)
        shine.push(T(wx, wy), R(tilt))
        shine.ellipse(-1, 6, 0.9, 1.5)
        shines.append(out.sprite("deco_shine_%d" % i, shine.mask(), 0, 0))
        gx, gy = wx - 7 * math.sin(tilt), wy + 7 * math.cos(tilt)
        glows.append("{%d, %d}" % (round(gx), round(gy)))
        i += 1
const("DECO_BULBS", i)
const("DECO_LIGHTS_H", LIGHTS_H, "Höhe der Lichterkette samt Schein")
out.table("deco_sprite_t", "deco_wire", [], out.sprite("deco_wire", wire.mask(), 0, 0))
out.table("deco_sprite_t", "deco_bulb", ["DECO_BULBS"], bulbs)
out.table("deco_sprite_t", "deco_shine", ["DECO_BULBS"], shines)
out.table("lv_point_t", "deco_bulb_glow", ["DECO_BULBS"], glows)
# Schein: nach außen linear auslaufend wie ein radialer Verlauf
n = 2 * GLOW_R + 1
yy, xx = np.mgrid[0:n, 0:n] + 0.5
glow = np.clip(1 - np.hypot(xx - GLOW_R - 0.5, yy - GLOW_R - 0.5) / GLOW_R, 0, 1)
out.table("deco_sprite_t", "deco_glow", [], out.sprite("deco_glow", (glow * 255 + 0.5).astype(np.uint8), GLOW_R, GLOW_R))

# ---------- Mütze ----------
# Bezugspunkt: Mitte der Krempe. Auf dem Blitz leicht nach rechts geneigt, auf der Sonne nach links.
HAT_ROT = [0.2, -0.18]  # Blitz, Sonne
hats = []
for vi, rot in enumerate(HAT_ROT):
    cone, white, rim = Canvas(48, 40, 22, 30), Canvas(48, 40, 22, 30), Canvas(48, 40, 22, 30)
    for c in (cone, white, rim):
        c.push(R(rot))
    path = [(-11, -2)]
    path += cubic((-11, -2), (-10, -12), (-4, -21), (5, -22))
    path += cubic((5, -22), (12, -23), (17, -18), (19, -11))
    path += [(16, -10)]
    path += cubic((16, -10), (14, -14), (10, -15), (8, -12))
    path += cubic((8, -12), (8, -8), (10, -5), (11, -2))
    cone.poly(path)
    brim = white.rrect_path(-13, -4.5, 26, 8, 4)
    white.poly(brim)
    white.circle(18.6, -10.2, 3.9)
    rim.stroke(brim, 0.9, closed=True)
    rim.stroke([(18.6 + 3.9 * math.cos(t / 48 * 2 * math.pi), -10.2 + 3.9 * math.sin(t / 48 * 2 * math.pi)) for t in range(48)],
               0.9, closed=True)
    hats.append([out.sprite("deco_hat_%d_%s" % (vi, n), c.mask(), 22, 30) for n, c in (("red", cone), ("white", white), ("rim", rim))])
out.table("deco_sprite_t", "deco_hat", ["2", "3"], hats)

# ---------- Stern ----------
star = []
pts = []
for k in range(10):
    a = -math.pi / 2 + k * math.pi / 5
    q = 8 * 0.44 if k % 2 else 8
    pts.append((q * math.cos(a), q * math.sin(a)))
fill = Canvas(40, 40, 20, 20)
fill.poly(pts)
rim = Canvas(40, 40, 20, 20)
rim.stroke(pts, 0.9, closed=True)
shape = Image.fromarray(fill.mask())
glow = np.asarray(shape.filter(ImageFilter.GaussianBlur(4)), dtype=np.float32) * 1.4
star = [out.sprite("deco_star_glow", np.clip(glow, 0, 255).astype(np.uint8), 20, 20),
        out.sprite("deco_star_fill", fill.mask(), 20, 20),
        out.sprite("deco_star_rim", rim.mask(), 20, 20)]
out.table("deco_sprite_t", "deco_star", ["3"], star)

# ---------- Rentierschlitten ----------
# Bezugspunkt: Mitte der Kufe am Schlitten. Acht Bilder für einen Schritt der Rentiere (Beine und Wippen).
SLEIGH_SCALE = 0.72
FRAMES = 8
W_SL, H_SL, OX_SL, OY_SL = 110, 40, 24, 30


def reindeer(c, x, y, t, k, nose):
    c.push(T(x, y + 1.4 * math.sin(t * 9 + k)))
    c.ellipse(0, 0, 10, 4.8, -0.08)
    c.poly([(5, -3), (11.5, -10.5), (15, -9), (9.5, -0.5)])
    c.ellipse(15.2, -11, 4.4, 2.5, 0.28)
    c.poly([(12.6, -12.6), (10.4, -15.2), (13.9, -13.5)])
    for line in ([(13.6, -13), (12.4, -17.5), (10, -20.5)], [(12.9, -15.8), (15.2, -18.6)],
                 [(15.4, -13.3), (16.6, -18), (15.6, -21.2)], [(16.3, -16.4), (18.9, -18.4)]):
        c.stroke(line, 1.3)
    a = 0.32 * math.sin(t * 9 + k)
    c.push(T(5.5, 2.5), R(a), T(-5.5, -2.5))
    c.stroke([(6.5, 2.5), (11.5, 5.5), (15, 4.8)], 2)
    c.stroke([(4.5, 3.5), (8.5, 7.6), (12, 8)], 2)
    c.pop()
    c.push(T(-5.5, 2.5), R(-a), T(5.5, -2.5))
    c.stroke([(-6.5, 2.5), (-11.5, 5.5), (-15.5, 5.6)], 2)
    c.stroke([(-4.5, 3.5), (-8.6, 8), (-12, 9.2)], 2)
    c.pop()
    c.ellipse(-10.4, -2.6, 2.2, 1.3, -0.5)
    c.pop()


def nose(c, x, y, t, k):
    c.push(T(x, y + 1.4 * math.sin(t * 9 + k)))
    c.circle(19.5, -10, 3.4, v=round(255 * 0.35))
    c.circle(19.5, -10, 1.7)
    c.pop()


def sleigh_body(c):
    c.ellipse(-18, -18, 5.6, 6.2, -0.25)       # Sack
    c.ellipse(-8.5, -13.5, 6.4, 7.2)          # Weihnachtsmann
    c.circle(-6.6, -22.6, 3.7)                # Kopf
    c.poly([(-10.2, -24)] + quad((-10.2, -24), (-8, -29.5), (-2.9, -24.6)))
    c.poly([(-9.6, -26.2)] + quad((-9.6, -26.2), (-12.5, -29), (-14, -27.2)) + [(-8.2, -25)])
    c.circle(-14.2, -27, 1.5)                 # Bommel
    body = [(-25.5, -20), (-20.5, -20), (-16.5, -9), (9, -9)]
    body += quad((9, -9), (16, -9), (19, -13.5))
    body += [(23.2, -13)]
    body += quad((23.2, -13), (22, 0), (9, 0))
    body += [(-17, 0)]
    body += quad((-17, 0), (-23.5, 0), (-25, -8))
    c.poly(body)
    runner = [(-27, 6), (14, 6)] + quad((14, 6), (22, 6), (24, 0.5)) + quad((24, 0.5), (25.5, -3.6), (22.4, -4.6))
    c.stroke(runner, 1.8)
    c.stroke([(-13, 0), (-14, 6)], 1.5)
    c.stroke([(5, 0), (4, 6)], 1.5)


gold, red = [], []
bounds = [99, 99, -99, -99]


def grow(sprite_mask):
    ys, xs = np.nonzero(sprite_mask)
    bounds[0] = min(bounds[0], xs.min() - OX_SL)
    bounds[1] = min(bounds[1], ys.min() - OY_SL)
    bounds[2] = max(bounds[2], xs.max() + 1 - OX_SL)
    bounds[3] = max(bounds[3], ys.max() + 1 - OY_SL)


for f in range(FRAMES):
    t = f / FRAMES * 2 * math.pi / 9
    c = Canvas(W_SL, H_SL, OX_SL, OY_SL)
    c.push(S(SLEIGH_SCALE))
    c.stroke([(-3, -15)] + quad((-3, -15), (26, -14), (57, -9)), 0.9)   # Zügel
    c.stroke([(58, -10), (76, -11)], 0.9)
    sleigh_body(c)
    reindeer(c, 50, -9, t, 0, False)
    reindeer(c, 84, -11, t, 1.3, True)
    m = c.mask()
    grow(m)
    gold.append(out.sprite("deco_sleigh_gold_%d" % f, m, OX_SL, OY_SL))
    c = Canvas(W_SL, H_SL, OX_SL, OY_SL)
    c.push(S(SLEIGH_SCALE))
    nose(c, 84, -11, t, 1.3)
    m = c.mask()
    grow(m)
    red.append(out.sprite("deco_sleigh_red_%d" % f, m, OX_SL, OY_SL))
c = Canvas(W_SL, H_SL, OX_SL, OY_SL)
c.push(S(SLEIGH_SCALE))
c.poly([(1.6, -7.6), (-2.6, -3), (0, -3), (-1.8, 1.4), (3.4, -4.2), (0.8, -4.2), (2.9, -7.6)])  # E-Schlitten
green = out.sprite("deco_sleigh_green", c.mask(), OX_SL, OY_SL)
const("DECO_SLEIGH_FRAMES", FRAMES, "ein Schritt der Rentiere")
const("DECO_SLEIGH_X1", int(bounds[0]), "Ausdehnung um den Bezugspunkt")
const("DECO_SLEIGH_Y1", int(bounds[1]))
const("DECO_SLEIGH_X2", int(bounds[2]))
const("DECO_SLEIGH_Y2", int(bounds[3]))
out.table("deco_sprite_t", "deco_sleigh_gold", ["DECO_SLEIGH_FRAMES"], gold)
out.table("deco_sprite_t", "deco_sleigh_red", ["DECO_SLEIGH_FRAMES"], red)
out.table("deco_sprite_t", "deco_sleigh_green", [], green)

# ---------- Dateien schreiben ----------
HEAD = "// Erzeugt von tools/gen_deco.py – nicht von Hand ändern.\n"
header = HEAD + """#pragma once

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

""" + "\n".join(consts) + "\n\n" + "\n".join(out.decls) + """

#ifdef __cplusplus
}
#endif
"""
source = HEAD + '#include "deco_assets.h"\n\n' + "\n".join(out.maps) + "\n" + "\n".join(out.defs)
with open(os.path.join(ROOT, "src", "deco_assets.h"), "w") as f:
    f.write(header)
with open(os.path.join(ROOT, "src", "deco_assets.c"), "w") as f:
    f.write(source)
print("deco_assets: %d Bytes Masken" % out.bytes)
