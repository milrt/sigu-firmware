// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// Without the top row of the bar.
#define SOFTKEYS_HEIGHT 42

// Draws the bar and the labels of the back, next and select keys.
// With NULL or "" a key has no label. Call this once in every frame that has the bar.
void softkeys_set(const char *del, const char *next, const char *ok);

// Like softkeys_set(), with the select key on an amber tile.
// Only the review screen uses this, for the press that signs.
void softkeys_set_sign(const char *del, const char *next, const char *ok);
