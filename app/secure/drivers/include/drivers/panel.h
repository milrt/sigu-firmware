// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The panel as the screens draw it.
// A frame is a list of draw calls from panel_clear() to panel_flush().
// The flush only sends the bands that changed, one at a time.

#pragma once

#include "drivers/font.h"
#include <stdbool.h>
#include <stdint.h>

#define PANEL_W 240
#define PANEL_H 240

// Converts 0xRRGGBB to RGB565. The low bits are cut off, not rounded.
#define RGB565(hex)                                                                                \
    ((uint16_t)((((hex) >> 8) & 0xF800) | (((hex) >> 5) & 0x07E0) | (((hex) >> 3) & 0x001F)))

// The check mark glyph, the last one in every font.
#define PANEL_SYMBOL_OK "\x7f"

// Turns the panel on.
void panel_init(void);

// Starts a new frame with a `color` background. The draw calls after this make up the frame.
void panel_clear(uint16_t color);

void panel_fill_rect(int x, int y, int w, int h, uint16_t color);

// Draws one line of text with its line box at (x, y), blended over what is already there.
void panel_draw_text(int x, int y, const char *s, const font_t *f, uint16_t fg);

// Draws text wrapped to `w` pixels. Returns its height, which is one line for an empty string.
int panel_draw_text_wrapped(int x, int y, int w, const char *s, const font_t *f, uint16_t fg);

int panel_text_width(const char *s, const font_t *f);

// How many bytes of 1-bit bitmaps fit in one frame.
// A 45x45 QR code (version 7) needs 254 bytes, and the viewfinder of the camera (80x80) needs 800.
#define PANEL_MONO_MAX 800

// Draws a `w` x `h` bitmap. Each set bit is a `scale` x `scale` square in `fg`.
// A clear bit changes nothing.
// `bits` is row-major and LSB-first, like in qrcodegen: bit i = row * w + col.
void panel_draw_mono(int x, int y, const uint8_t *bits, int w, int h, int scale, uint16_t fg);

// Starts sending the bands that changed, and returns.
// A band takes 11.5 ms on the wire, and the partition doesn't wait for it.
// The SPIM22 interrupt says when a band is out, and then panel_flush_step() sends the next one.
// Nothing may draw while panel_busy() is true. A flush does nothing then.
void panel_flush(void);
void panel_flush_step(void);
bool panel_busy(void);

// Waits until the flush is done. We need this for the first frame, before the interrupt is on.
void panel_flush_wait(void);

// Sets the backlight brightness from 0 to 100. A higher value counts as 100.
void panel_backlight(uint8_t percent);
