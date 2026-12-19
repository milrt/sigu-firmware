// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/list.h"
#include "components/softkeys.h"
#include "core/display_priv.h"
#include <stdbool.h>
#include <stddef.h>

#define TEXT_X 18
// The ink-colored edge on the left of the selected row.
#define EDGE_W 4
#define TRACK_W 2
#define TRACK_X (PANEL_W - 2 * TRACK_W)
// Room for the scroll track to the right of the rows.
#define TRACK_ROOM (2 * TRACK_W + 4)
#define BAR_Y (PANEL_H - SOFTKEYS_HEIGHT)

typedef struct {
    int y;
    int step;
    uint8_t rows;
    int w;
} frame_t;

static void draw_row(const frame_t *f, int r, const char *label, const char *value, bool on)
{
    int y = f->y + r * f->step;
    int dy = (f->step - font_20.line_height) / 2;
    uint16_t fg = on ? COL_INK : COL_MUTE;

    if (on) {
        panel_fill_rect(0, y, f->w, f->step, COL_SELECT);
        panel_fill_rect(0, y, EDGE_W, f->step, COL_INK);
    }
    panel_draw_text(TEXT_X, y + dy, label, &font_20, fg);
    if (value) {
        panel_draw_text(f->w - TEXT_X - panel_text_width(value, &font_20), y + dy, value, &font_20,
                        fg);
    }
}

static void draw_track(const frame_t *f, uint8_t first, uint8_t n)
{
    int h = f->rows * f->step;
    int thumb = h * f->rows / n;

    panel_fill_rect(TRACK_X, f->y, TRACK_W, h, COL_SURFACE);
    panel_fill_rect(TRACK_X, f->y + (h - thumb) * first / (n - f->rows), TRACK_W, thumb, COL_MUTE);
}

static void draw(int y, int step, const char *const *labels, const char *const *values, uint8_t n,
                 uint8_t sel)
{
    frame_t f = {.y = y, .step = step, .rows = (BAR_Y - y) / step, .w = PANEL_W};
    uint8_t first = sel < f.rows ? 0 : sel - f.rows + 1;
    bool scroll = n > f.rows;

    if (scroll) {
        f.w = PANEL_W - TRACK_ROOM;
    }
    for (uint8_t i = first; i < n && i < first + f.rows; i++) {
        draw_row(&f, i - first, labels[i], values ? values[i] : NULL, i == sel);
    }
    if (scroll) {
        draw_track(&f, first, n);
    }
}

void list_draw(const char *const *labels, uint8_t n, uint8_t sel)
{
    draw(LIST_Y, LIST_STEP, labels, NULL, n, sel);
}

void list_draw_values(const char *const *labels, const char *const *values, uint8_t n, uint8_t sel)
{
    draw(LIST_Y, LIST_STEP, labels, values, n, sel);
}

void list_draw_at(int y, int step, const char *const *labels, uint8_t n, uint8_t sel)
{
    draw(y, step, labels, NULL, n, sel);
}
