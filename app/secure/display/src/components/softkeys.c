// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/softkeys.h"
#include "components/label.h"
#include "core/display_priv.h"
#include <stdint.h>

#define BAR_Y (PANEL_H - SOFTKEYS_HEIGHT)
// Three cells with two gaps fill the width. Each cell is over its key.
#define CELL_GAP 3
#define CELL_W ((PANEL_W - 2 * CELL_GAP) / 3)
#define LABEL_Y (BAR_Y + (SOFTKEYS_HEIGHT - font_20.line_height) / 2)

// A key without a label gets no cell, because it does nothing.
// The label of the next key is muted, because it only moves.
// On the review it holds the page counter.
static void cell(int i, const char *label, uint16_t fill, uint16_t fg)
{
    int x = i * (CELL_W + CELL_GAP);

    if (!label || !label[0]) {
        return;
    }
    panel_fill_rect(x, BAR_Y, CELL_W, SOFTKEYS_HEIGHT, fill);
    label_draw_centered_in(label, &font_20, fg, x, CELL_W, LABEL_Y);
}

static void draw(const char *del, const char *next, const char *ok, uint16_t ok_fill,
                 uint16_t ok_fg)
{
    cell(0, del, COL_SURFACE, COL_INK);
    cell(1, next, COL_SURFACE, COL_MUTE);
    cell(2, ok, ok_fill, ok_fg);
}

void softkeys_set(const char *del, const char *next, const char *ok)
{
    draw(del, next, ok, COL_SURFACE, COL_INK);
}

void softkeys_set_sign(const char *del, const char *next, const char *ok)
{
    draw(del, next, ok, COL_ACCENT, COL_ON_ACCENT);
}

// Amber is only for money that leaves the wallet. Red is for deleting data.
void softkeys_set_danger(const char *del, const char *next, const char *ok)
{
    draw(del, next, ok, COL_ALERT, COL_BG);
}
