// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/panel.h"
#include <stdbool.h>

// A box under the header for typed text, so it reads as input and not as a title.
#define FIELD_Y 36
#define FIELD_H 44
// The text starts here. The pad left and right holds the scroll marks.
#define FIELD_TEXT_X 24
// Room for the text and the caret after it.
#define FIELD_TEXT_W (PANEL_W - 2 * FIELD_TEXT_X - 3)

// Draws the box and `text` in font_mono_28. A `caret` of 0 or more draws the caret that many
// px after FIELD_TEXT_X, and -1 draws none. Up to three ops.
void field_draw(const char *text, int caret);

// Marks text cut off left or right of the box. One op each.
void field_draw_marks(bool left, bool right);
