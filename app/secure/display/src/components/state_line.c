// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/state_line.h"
#include "core/display_priv.h"

#define TEXT_X 12
#define MARK 10
#define WORD_X (TEXT_X + MARK + 8)
#define TEXT_W (PANEL_W - 2 * TEXT_X)

static uint16_t mark_color(state_kind_t kind)
{
    switch (kind) {
    case STATE_GOOD:
        return COL_GOOD;
    case STATE_ALERT:
        return COL_ALERT;
    case STATE_BUSY:
        return COL_MUTE;
    default:
        return COL_INK;
    }
}

void state_line_draw(state_kind_t kind, const char *word, int y)
{
    int mark_y = y + (font_20.line_height - MARK) / 2;

    panel_fill_rect(TEXT_X, mark_y, MARK, MARK, mark_color(kind));
    panel_draw_text(WORD_X, y, word, &font_20, kind == STATE_ALERT ? COL_ALERT : COL_INK);
}

int state_line_subject(const char *text)
{
    int h = panel_draw_text_wrapped(TEXT_X, STATE_SUBJECT_Y, TEXT_W, text, &font_mono_16, COL_MUTE);

    return STATE_DETAIL_Y + h - font_mono_16.line_height;
}

int state_line_detail(const char *text, int y)
{
    return y + panel_draw_text_wrapped(TEXT_X, y, TEXT_W, text, &font_20, COL_INK);
}

// Wrapped text grows down, so the lines are counted first.
void state_line_hold(const char *text)
{
    int lines = panel_text_width(text, &font_16) > TEXT_W ? 2 : 1;

    panel_draw_text_wrapped(TEXT_X, STATE_HOLD_Y - (lines - 1) * font_16.line_height, TEXT_W, text,
                            &font_16, COL_MUTE);
}
