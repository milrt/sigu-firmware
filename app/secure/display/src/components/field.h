// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/panel.h"
#include <stdbool.h>

// A box under the header for typed text. It makes clear that this is an input and not a title.
#define FIELD_Y 36
#define FIELD_H 44
// The text starts here. The space on the left and right is for the scroll marks.
#define FIELD_TEXT_X 24
// Room for the text and the caret after it.
#define FIELD_TEXT_W (PANEL_W - 2 * FIELD_TEXT_X - 3)

// Draws the box and `text` in font_mono_28.
// If `caret` is 0 or more, it draws the caret that many px after FIELD_TEXT_X.
// With -1 there is no caret. Uses up to three ops.
void field_draw(const char *text, int caret);

// Shows that text is cut off on the left or right of the box. Uses one op each.
void field_draw_marks(bool left, bool right);
