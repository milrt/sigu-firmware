// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/panel.h"
#include <stdint.h>

#define HEADER_H 30

// Draws the name of the screen, small and directly on the background,
// so that the main value of the screen stands out. Uses one op.
// Only the review has a band, in amber.
void header_draw(const char *title);

// Like header_draw(), with `note` right-aligned on the same line in `color`. Uses two ops.
void header_draw_note(const char *title, const char *note, uint16_t color);
