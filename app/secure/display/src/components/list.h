// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

// Rows start at LIST_Y and are LIST_STEP apart. LIST_ROWS of them fit above the soft keys.
#define LIST_Y 36
#define LIST_STEP 32
#define LIST_ROWS 5

// Draws `labels`, with row `sel` highlighted.
// If there are more than LIST_ROWS, it scrolls so that `sel` is always visible.
// A track at the right edge then shows the position in the list.
void list_draw(const char *const *labels, uint8_t n, uint8_t sel);
// Like list_draw(), with `values[i]` right-aligned in row i. `values` and each entry may be NULL.
void list_draw_values(const char *const *labels, const char *const *values, uint8_t n, uint8_t sel);
// Like list_draw(), but the first row is at `y` and the rows are `step` px apart (at least 26).
// Shows as many as fit above the soft keys.
void list_draw_at(int y, int step, const char *const *labels, uint8_t n, uint8_t sel);
