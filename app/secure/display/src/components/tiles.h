// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/font.h"
#include <stdint.h>

// The grid starts under the header. It has two tiles per row and TILES_ROWS visible rows.
#define TILES_Y 32
#define TILES_ROWS 2
#define TILES_MAX 8

// A payment waits on the card. The tile gets an amber edge on top.
#define TILE_WAITING 0x01
// Shows the label in red, for a wipe or a failed install.
#define TILE_ALERT 0x02

// A label at the top, its current value at the bottom, and an optional unit after the value.
// `font` is the font of the value, NULL for font_20.
typedef struct {
    const char *label;
    const char *value;
    const font_t *font;
    const char *unit;
    uint8_t flags;
} tile_t;

// Draws `n` tiles, two per row, with tile `focus` inverted.
// If the last tile is alone in its row, it takes the full width.
// With more than TILES_ROWS rows the grid scrolls by whole rows, so no tile is cut.
// `top` is the first visible row. It only changes if the focus leaves the visible rows.
// The top of the next row then shows under them, and a track at the right edge shows the position.
void tiles_draw(const tile_t *tiles, uint8_t n, uint8_t focus, uint8_t *top);
