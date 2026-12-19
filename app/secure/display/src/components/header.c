// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/header.h"
#include "core/display_priv.h"

#define TEXT_X 12
#define TEXT_Y ((HEADER_H - font_16.line_height) / 2)

void header_draw(const char *title)
{
    panel_draw_text(TEXT_X, TEXT_Y, title, &font_16, COL_INK);
}

void header_draw_note(const char *title, const char *note, uint16_t color)
{
    header_draw(title);
    panel_draw_text(PANEL_W - TEXT_X - panel_text_width(note, &font_16), TEXT_Y, note, &font_16,
                    color);
}
