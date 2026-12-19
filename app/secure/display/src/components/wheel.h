// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

// Cell codes in addition to printable ASCII. WHEEL_DONE draws the check mark.
#define WHEEL_DONE '\0'
#define WHEEL_MODE '\x01'
#define WHEEL_DEL '\x02'
#define WHEEL_CANCEL '\x03'
#define WHEEL_LEFT '\x04'
#define WHEEL_RIGHT '\x05'

// The top of the wheel row, under the field and everything that belongs to it.
#define WHEEL_Y 152

// Draws up to five cells of `choices` around `sel`, with `sel` on a tile.
void wheel_draw(const char *choices, uint8_t n, uint8_t sel);
