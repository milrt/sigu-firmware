// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

// Starts the backlight PWM with the light off, then resets the ST7789 and sends the init sequence.
// The panel stays blank. It is write-only, so we can't detect a failure.
void panel_hw_init(void);

// Starts sending w*h RGB565 pixels to the window at (x, y), and returns.
// The pixels must already be in the byte order of the panel, at most 65535 bytes.
// Don't change them until panel_hw_write_done() returns true.
// The SPIM22 interrupt comes when the last byte is out. Only call this when the last write is done.
void panel_hw_write_start(uint16_t x, uint16_t y, uint16_t w, uint16_t h, const uint16_t *pixels);

// Returns true if no write is running. It also ends a write when its last byte is out.
bool panel_hw_write_done(void);

void panel_hw_blank(bool on);

// Sets the backlight brightness from 0 to 100. A higher value counts as 100.
void panel_hw_backlight(uint8_t percent);

// GAMSET curve 0-3: gamma 2.2, 1.8, 2.5 or 1.0.
void panel_hw_gamma(uint8_t curve);
