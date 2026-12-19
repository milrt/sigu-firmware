// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/font.h"
#include <stdint.h>

// The grid starts under the header, two tiles a row, TILES_ROWS rows on screen.
#define TILES_Y 32
#define TILES_ROWS 2
#define TILES_MAX 8

// A payment waits on the card: an amber edge on top of the tile.
#define TILE_WAITING 0x01
// The label in red, for a wipe or a failed install.
#define TILE_ALERT 0x02

// A label at the top, its live value at the bottom, and an optional unit after the value.
// `font` is the face of the value, NULL for font_20.
typedef struct {
    const char *label;
    const char *value;
    const font_t *font;
    const char *unit;
    uint8_t flags;
} tile_t;

// Draws `n` tiles with tile `focus` inverted, two a row.
// A last odd tile takes the full width.
// Past TILES_ROWS rows the grid scrolls a whole row at a time, so no tile is cut.
// `top` is the first row on screen, and moves only when the focus leaves the rows that show.
// The next row then peeks out under them, and a track at the right edge shows where they are.
void tiles_draw(const tile_t *tiles, uint8_t n, uint8_t focus, uint8_t *top);
