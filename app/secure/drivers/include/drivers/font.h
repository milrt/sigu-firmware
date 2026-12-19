// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

// ASCII 0x20 to 0x7E, then the check mark at 0x7F.
#define FONT_FIRST 0x20
#define FONT_GLYPHS 96

typedef struct {
    uint32_t bitmap;
    uint16_t adv;
    uint8_t w;
    uint8_t h;
    int8_t x;
    int8_t y;
} font_glyph_t;

// 4bpp alpha, high nibble first, packed across rows. adv and kern are in 1/16 px.
// The index for kern is [(left - 1) * kern_right_n + (right - 1)]. Class 0 means no kerning.
typedef struct font {
    const uint8_t *bitmap;
    const font_glyph_t *glyph;
    const uint8_t *kern_left;
    const uint8_t *kern_right;
    const int8_t *kern;
    uint8_t kern_right_n;
    uint8_t line_height;
    uint8_t base_line;
} font_t;

// Atkinson Hyperlegible Next. font_16 is semibold, for names and captions.
// font_20 is medium, for text, the keys and a status word.
extern const font_t font_16;
extern const font_t font_20;

// Atkinson Hyperlegible Mono, medium.
// For amounts, addresses, the fingerprint, the PIN digits, and the typed words and passphrase.
// 0 and o, 1 and l are easy to tell apart, and digits stay in their column.
extern const font_t font_mono_16;
extern const font_t font_mono_18;
extern const font_t font_mono_28;
