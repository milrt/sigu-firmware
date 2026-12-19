// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/tiles.h"
#include "components/softkeys.h"
#include "core/display_priv.h"
#include <stdbool.h>

#define GRID_X 6
#define TILE_W 112
#define TILE_H 70
#define GAP 4
#define PAD_X 10
#define PAD_Y 8
#define UNIT_GAP 6
#define EDGE_H 4
// How much we show of the row under the visible ones.
#define PEEK 18
#define ROW_STEP (TILE_H + GAP)
#define TRACK_W 2
#define TRACK_X (PANEL_W - 2 * TRACK_W)
#define TRACK_H (TILES_ROWS * ROW_STEP + PEEK)

_Static_assert(TILES_Y + TRACK_H <= PANEL_H - SOFTKEYS_HEIGHT, "the tiles run into the soft keys");

// Text in the fonts `on` and `f` should share a baseline. Returns the y for `f` if `on` is at `y`.
static int same_baseline(int y, const font_t *on, const font_t *f)
{
    return y + (on->line_height - on->base_line) - (f->line_height - f->base_line);
}

static int value_width(const tile_t *t, const font_t *f)
{
    int w = panel_text_width(t->value, f);

    if (t->unit) {
        w += UNIT_GAP + panel_text_width(t->unit, &font_16);
    }
    return w;
}

// If a value is too wide for its tile, we use font_16, so it is never cut.
static void draw_tile(int x, int y, int w, const tile_t *t, bool on)
{
    const font_t *f = t->font ? t->font : &font_20;
    uint16_t label = on ? COL_BG : (t->flags & TILE_ALERT) ? COL_ALERT : COL_MUTE;
    uint16_t ink = on ? COL_BG : COL_INK;
    int vy;

    if (value_width(t, f) > w - 2 * PAD_X) {
        f = &font_16;
    }
    vy = y + TILE_H - PAD_Y - f->line_height;
    panel_fill_rect(x, y, w, TILE_H, on ? COL_INK : COL_SURFACE);
    // Amber means that money leaves the wallet.
    // On the home screen, only a payment that waits is amber.
    if (t->flags & TILE_WAITING) {
        panel_fill_rect(x, y, w, EDGE_H, COL_ACCENT);
    }
    panel_draw_text(x + PAD_X, y + PAD_Y, t->label, &font_16, label);
    panel_draw_text(x + PAD_X, vy, t->value, f, ink);
    if (t->unit) {
        panel_draw_text(x + PAD_X + panel_text_width(t->value, f) + UNIT_GAP,
                        same_baseline(vy, f, &font_16), t->unit, &font_16, on ? COL_BG : COL_MUTE);
    }
}

// Returns the first visible row. It only changes if the focus leaves the visible rows.
static uint8_t first_row(uint8_t row, uint8_t top)
{
    if (row < top) {
        return row;
    }
    if (row >= top + TILES_ROWS) {
        return row - TILES_ROWS + 1;
    }
    return top;
}

// The size of the thumb shows how many of the rows are visible.
static void draw_track(uint8_t top, uint8_t rows)
{
    int thumb = TRACK_H * TILES_ROWS / rows;

    panel_fill_rect(TRACK_X, TILES_Y, TRACK_W, TRACK_H, COL_SURFACE);
    panel_fill_rect(TRACK_X, TILES_Y + (TRACK_H - thumb) * top / (rows - TILES_ROWS), TRACK_W,
                    thumb, COL_MUTE);
}

void tiles_draw(const tile_t *tiles, uint8_t n, uint8_t focus, uint8_t *top)
{
    uint8_t rows = (n + 1) / 2;

    *top = first_row(focus / 2, *top);
    for (uint8_t i = 2 * *top; i < n && i / 2 <= *top + TILES_ROWS; i++) {
        bool wide = i + 1 == n && i % 2 == 0;
        int x = GRID_X + (i % 2) * (TILE_W + GAP);
        int y = TILES_Y + (i / 2 - *top) * ROW_STEP;
        int w = wide ? 2 * TILE_W + GAP : TILE_W;

        if (i / 2 == *top + TILES_ROWS) {
            panel_fill_rect(x, y, w, PEEK, COL_SURFACE);
        } else {
            draw_tile(x, y, w, &tiles[i], i == focus);
        }
    }
    if (rows > TILES_ROWS) {
        draw_track(*top, rows);
    }
}
