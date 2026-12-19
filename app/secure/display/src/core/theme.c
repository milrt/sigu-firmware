// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define THEME(nm, bk, sf, sl, ik, mu, gd, al, ac, oa)                                              \
    {.name = (nm),                                                                                 \
     .bg = RGB565(bk),                                                                             \
     .surface = RGB565(sf),                                                                        \
     .select = RGB565(sl),                                                                         \
     .ink = RGB565(ik),                                                                            \
     .mute = RGB565(mu),                                                                           \
     .good = RGB565(gd),                                                                           \
     .alert = RGB565(al),                                                                          \
     .accent = RGB565(ac),                                                                         \
     .on_accent = RGB565(oa)}

// The config record in ITS stores the theme as an index, so only add new themes at the end.
// The first one is the default. RGB565 can show every value here exactly, so the grays stay gray.
// Green has one bit more, so a gray between two steps would turn green or pink.
// Every text color has a contrast of at least 4.5:1 on bg, and on_accent has it on accent.
static const theme_t themes[] = {
    THEME("Dark", 0x101010, 0x212021, 0x393839, 0xF7F3EF, 0xA5A29C, 0x39D78C, 0xFF695A, 0xFFB221,
          0x101010),
    THEME("Light", 0xF7F7F7, 0xE7E7E7, 0xD6D7D6, 0x101818, 0x525D63, 0x107539, 0xC62818, 0xB54900,
          0xFFFFFF),
};

#define N_THEMES (sizeof(themes) / sizeof(themes[0]))

const theme_t *display_theme = &themes[0];

bool theme_set(uint32_t i)
{
    if (i >= N_THEMES) {
        return false;
    }
    display_theme = &themes[i];
    return true;
}

uint32_t theme_get(void)
{
    return (uint32_t)(display_theme - themes);
}

uint32_t theme_count(void)
{
    return N_THEMES;
}

const char *theme_name(uint32_t i)
{
    return i < N_THEMES ? themes[i].name : NULL;
}
