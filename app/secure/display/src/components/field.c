// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/field.h"
#include "core/display_priv.h"

#define BOX_X 12
#define BOX_W (PANEL_W - 2 * BOX_X)
#define TEXT_Y (FIELD_Y + (FIELD_H - font_mono_28.line_height) / 2)
#define CARET_W 2
#define CARET_Y (FIELD_Y + 8)
#define CARET_H (FIELD_H - 16)
#define MARK_Y (FIELD_Y + (FIELD_H - font_16.line_height) / 2)

void field_draw(const char *text, int caret)
{
    panel_fill_rect(BOX_X, FIELD_Y, BOX_W, FIELD_H, COL_SURFACE);
    if (text[0]) {
        panel_draw_text(FIELD_TEXT_X, TEXT_Y, text, &font_mono_28, COL_INK);
    }
    if (caret >= 0) {
        panel_fill_rect(FIELD_TEXT_X + caret + 1, CARET_Y, CARET_W, CARET_H, COL_INK);
    }
}

void field_draw_marks(bool left, bool right)
{
    int pad = FIELD_TEXT_X - BOX_X;

    if (left) {
        panel_draw_text(BOX_X + (pad - panel_text_width("<", &font_16)) / 2, MARK_Y, "<", &font_16,
                        COL_MUTE);
    }
    if (right) {
        panel_draw_text(PANEL_W - BOX_X - (pad + panel_text_width(">", &font_16)) / 2, MARK_Y, ">",
                        &font_16, COL_MUTE);
    }
}
