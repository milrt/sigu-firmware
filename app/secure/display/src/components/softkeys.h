// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The bar is the bottom SOFTKEYS_HEIGHT rows.
#define SOFTKEYS_HEIGHT 40

// Draws a cell over each key that has a label: back, next and select, left to right.
// NULL or "" leaves the key with no cell. Every frame with a bar calls it once.
void softkeys_set(const char *del, const char *next, const char *ok);

// The same, with the select cell in amber.
// Only the review screen uses it, for the press that signs.
void softkeys_set_sign(const char *del, const char *next, const char *ok);

// The same, with the select cell in red, for the press that wipes.
void softkeys_set_danger(const char *del, const char *next, const char *ok);
