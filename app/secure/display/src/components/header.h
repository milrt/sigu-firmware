// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/panel.h"
#include <stdint.h>

#define HEADER_H 30

// The screen name, small and on the background, so the screen's own value is the large thing.
// One op. Only the review has a band, in amber.
void header_draw(const char *title);

// As header_draw(), with `note` right-aligned on the same line in `color`. Two ops.
void header_draw_note(const char *title, const char *note, uint16_t color);
