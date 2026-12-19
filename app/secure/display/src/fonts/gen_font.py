# Copyright (C) 2025 milrt <milrt@proton.me>
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Makes the font_t tables for the panel from the Atkinson Hyperlegible Next and Mono TTFs
# (west projects in external/fonts/).
# LVGL's lv_font_conv renders the glyphs with FreeType and its light autohinter,
# like for the built-in fonts of LVGL, and this script converts its LVGL table.
# We draw the check mark at 0x7F here, because the fonts don't have one.
#
# Run it without arguments, then commit the output. It needs node and lv_font_conv 1.5.3:
# `npm install --prefix /tmp/lvfc lv_font_conv@1.5.3`, then
# `LV_FONT_CONV=/tmp/lvfc/node_modules/.bin/lv_font_conv python3 gen_font.py`.

import math
import os
import re
import subprocess
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FIRMWARE = os.path.normpath(os.path.join(HERE, "..", "..", "..", "..", ".."))
FONTS = os.path.normpath(os.path.join(FIRMWARE, "..", "external", "fonts"))
SANS = "atkinson-hyperlegible-next/fonts/ttf/AtkinsonHyperlegibleNext-%s.ttf"
MONO = "atkinson-hyperlegible-next-mono/fonts/ttf/AtkinsonHyperlegibleMono-%s.ttf"
LV_FONT_CONV = os.environ.get("LV_FONT_CONV", "lv_font_conv")
LV_FONT_CONV_VERSION = "1.5.3"
OUT_DIR = HERE

# (C name, source, weight, size in px, line height in px)
# The line height is the distance between wrapped lines.
# lv_font_conv gives the smallest box that fits every glyph. With that, the lines of a wrapped
# address would touch, so we make the box larger by the same amount above and below.
TABLES = (
    ("font_16", SANS, "SemiBold", 16, 20),
    ("font_20", SANS, "Medium", 20, 24),
    ("font_mono_16", MONO, "Medium", 16, 21),
    ("font_mono_18", MONO, "Medium", 18, 24),
    ("font_mono_28", MONO, "Medium", 28, 34),
)

ASCII_FIRST = 0x20
ASCII_COUNT = 95

# The check mark in em units, y up from the baseline: a short stroke down and a long one up.
CHECK = ((0.10, 0.36), (0.36, 0.10), (0.84, 0.62))
CHECK_STROKE = 0.13
CHECK_ADV = 0.94
# Samples per pixel side, for the coverage of the check mark.
SUPER = 8


def array_body(src, name):
    m = re.search(r"\b" + re.escape(name) + r"\[\]\s*=\s*\{(.*?)\n\};", src, re.S)
    if not m:
        raise SystemExit("no array " + name)
    return re.sub(r"/\*.*?\*/", "", m.group(1), flags=re.S)


def int_array(src, name):
    return [int(t, 0) for t in re.findall(r"-?(?:0x[0-9a-fA-F]+|\d+)", array_body(src, name))]


def field(src, name):
    m = re.search(r"\." + re.escape(name) + r"\s*=\s*(-?\d+)", src)
    if not m:
        raise SystemExit("no field " + name)
    return int(m.group(1))


def glyph_dscs(src):
    pat = (r"\.bitmap_index = (\d+), \.adv_w = (\d+), \.box_w = (\d+), \.box_h = (\d+), "
           r"\.ofs_x = (-?\d+), \.ofs_y = (-?\d+)")
    return [tuple(int(v) for v in g) for g in re.findall(pat, array_body(src, "glyph_dsc"))]


def check_tool():
    out = subprocess.run([LV_FONT_CONV, "--version"], capture_output=True, text=True, check=True)
    if out.stdout.strip() != LV_FONT_CONV_VERSION:
        raise SystemExit("lv_font_conv %s, need %s" % (out.stdout.strip(), LV_FONT_CONV_VERSION))


def render(ttf, size, tmp):
    out = os.path.join(tmp, "font.c")
    subprocess.run([LV_FONT_CONV, "--format", "lvgl", "--bpp", "4", "--no-compress",
                    "--no-prefilter", "--force-fast-kern-format", "--size", str(size),
                    "--font", ttf, "-r", "0x%X-0x%X" % (ASCII_FIRST, ASCII_FIRST + ASCII_COUNT - 1),
                    "-o", out], check=True, capture_output=True)
    with open(out) as fh:
        return fh.read()


def seg_dist(px, py, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = ((px - a[0]) * dx + (py - a[1]) * dy) / (dx * dx + dy * dy)
    t = max(0.0, min(1.0, t))
    return math.hypot(px - a[0] - t * dx, py - a[1] - t * dy)


# The check mark as a glyph: two strokes with round ends, coverage from SUPER x SUPER samples.
# Returns (adv in 1/16 px, w, h, x, y, 4bpp alpha values).
def check_glyph(size):
    pts = [(x * size, y * size) for x, y in CHECK]
    r = CHECK_STROKE * size / 2
    x0 = math.floor(min(p[0] for p in pts) - r)
    x1 = math.ceil(max(p[0] for p in pts) + r)
    y0 = math.floor(min(p[1] for p in pts) - r)
    y1 = math.ceil(max(p[1] for p in pts) + r)
    alphas = []
    for row in range(y1 - y0):
        # Bitmap rows go down, but y in em units goes up.
        top = y1 - row
        for col in range(x1 - x0):
            hit = 0
            for sy in range(SUPER):
                for sx in range(SUPER):
                    px = x0 + col + (sx + 0.5) / SUPER
                    py = top - (sy + 0.5) / SUPER
                    d = min(seg_dist(px, py, pts[0], pts[1]), seg_dist(px, py, pts[1], pts[2]))
                    hit += d <= r
            alphas.append(round(15 * hit / (SUPER * SUPER)))
    return round(CHECK_ADV * size * 16), x1 - x0, y1 - y0, x0, y0, alphas


def pack4(alphas):
    if len(alphas) % 2:
        alphas = alphas + [0]
    return [(alphas[i] << 4) | alphas[i + 1] for i in range(0, len(alphas), 2)]


def convert(name, src, size, line):
    if field(src, "bpp") != 4 or field(src, "bitmap_format") != 0:
        raise SystemExit("expected plain 4bpp")

    bitmap_in = int_array(src, "glyph_bitmap")
    dscs = glyph_dscs(src)
    gids = list(range(1, 1 + ASCII_COUNT))
    line_height = field(src, "line_height")
    base_line = field(src, "base_line")
    if line < line_height:
        raise SystemExit("%s: line %d is below the glyph box %d" % (name, line, line_height))
    base_line += (line - line_height) // 2
    line_height = line

    # A monospace font has no kerning: one class, all zero.
    if re.search(r"\.kern_dsc = NULL", src):
        left = [0] * (ASCII_COUNT + 1)
        right = [0] * (ASCII_COUNT + 1)
        kern = [0]
        right_cnt = 1
    else:
        if field(src, "kern_classes") != 1:
            raise SystemExit("expected kern classes")
        left_map = int_array(src, "kern_left_class_mapping")
        right_map = int_array(src, "kern_right_class_mapping")
        scale = field(src, "kern_scale")
        kern = [(v * scale) >> 4 for v in int_array(src, "kern_class_values")]
        right_cnt = field(src, "right_class_cnt")
        left = [left_map[g] for g in gids] + [0]
        right = [right_map[g] for g in gids] + [0]
    if any(k < -128 or k > 127 for k in kern):
        raise SystemExit("kern does not fit int8_t")

    bitmap = []
    glyphs = []
    for gid in gids:
        idx, adv, w, h, ox, oy = dscs[gid]
        glyphs.append((len(bitmap), adv, w, h, ox, oy))
        bitmap += bitmap_in[idx:idx + math.ceil(w * h / 2)]

    adv, w, h, ox, oy, alphas = check_glyph(size)
    glyphs.append((len(bitmap), adv, w, h, ox, oy))
    bitmap += pack4(alphas)

    # panel.c only uses the line box to decide which bands a text touches.
    for i, (_, _, w, h, _, oy) in enumerate(glyphs):
        top = line_height - base_line - h - oy
        if w and (top < 0 or top + h > line_height):
            raise SystemExit("%s: glyph 0x%02x leaves the line box" % (name, ASCII_FIRST + i))

    return {
        "bitmap": bitmap,
        "glyphs": glyphs,
        "left": left,
        "right": right,
        "kern": kern,
        "right_cnt": right_cnt,
        "line_height": line_height,
        "base_line": base_line,
    }


def rows(values, per_line, fmt):
    out = []
    for i in range(0, len(values), per_line):
        out.append("    " + ", ".join(fmt % v for v in values[i:i + per_line]) + ",")
    return "\n".join(out)


def emit(name, ttf, f):
    lines = [
        "// Generated by gen_font.py from %s with lv_font_conv %s. Do not edit."
        % (os.path.basename(ttf), LV_FONT_CONV_VERSION),
        "// Atkinson Hyperlegible Next and Mono are under the SIL Open Font License 1.1.",
        "// Copyright notices and license text: OFL.txt.",
        "",
        '#include "drivers/font.h"',
        "",
        "static const uint8_t bitmap[] = {",
        rows(f["bitmap"], 16, "0x%02x"),
        "};",
        "",
        "static const font_glyph_t glyph[FONT_GLYPHS] = {",
    ]
    for g in f["glyphs"]:
        lines.append("    {%d, %d, %d, %d, %d, %d}," % g)
    lines += [
        "};",
        "",
        "static const uint8_t kern_left[FONT_GLYPHS] = {",
        rows(f["left"], 16, "%d"),
        "};",
        "",
        "static const uint8_t kern_right[FONT_GLYPHS] = {",
        rows(f["right"], 16, "%d"),
        "};",
        "",
        "static const int8_t kern[] = {",
        rows(f["kern"], 16, "%d"),
        "};",
        "",
        "const font_t %s = {" % name,
        "    .bitmap = bitmap,",
        "    .glyph = glyph,",
        "    .kern_left = kern_left,",
        "    .kern_right = kern_right,",
        "    .kern = kern,",
        "    .kern_right_n = %d," % f["right_cnt"],
        "    .line_height = %d," % f["line_height"],
        "    .base_line = %d," % f["base_line"],
        "};",
        "",
    ]
    return "\n".join(lines)


def main():
    check_tool()
    with tempfile.TemporaryDirectory() as tmp:
        for name, source, weight, size, line in TABLES:
            ttf = os.path.join(FONTS, source % weight)
            f = convert(name, render(ttf, size, tmp), size, line)
            out = os.path.join(OUT_DIR, "%s.c" % name)
            with open(out, "w") as fh:
                fh.write(emit(name, ttf, f))
            print("%s: %d glyphs, %d bitmap bytes, %d kern values, line %d" %
                  (out, len(f["glyphs"]), len(f["bitmap"]), len(f["kern"]), f["line_height"]))


if __name__ == "__main__":
    main()
