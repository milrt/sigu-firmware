// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/viewfinder.h"
#include "core/display_priv.h"
#include <stdint.h>

#define VIEW_X ((PANEL_W - VIEWFINDER_SIZE) / 2)
// The picture as the decoder sees it, so the colors do not follow the theme.
#define VIEW_DARK RGB565(0x000000)
#define VIEW_LIGHT RGB565(0xFFFFFF)

_Static_assert(BITCOIN_VIEW_SIZE <= PANEL_MONO_MAX, "the picture does not fit the panel pool");
_Static_assert(BITCOIN_VIEW_W == BITCOIN_VIEW_H && VIEWFINDER_SIZE <= PANEL_W &&
                   VIEWFINDER_Y + VIEWFINDER_SIZE <= PANEL_H,
               "the picture does not fit the panel");

static uint8_t view[BITCOIN_VIEW_SIZE];
static bool open;
static bool have;  // got a picture since viewfinder_open()
static bool fresh; // got one since the last viewfinder_fresh()

uint8_t *display_camera_view(void)
{
    have = true;
    fresh = true;
    return view;
}

bool display_camera_open(void)
{
    return open;
}

void viewfinder_open(void)
{
    open = true;
    have = false;
    fresh = false;
}

void viewfinder_close(void)
{
    open = false;
}

bool viewfinder_fresh(void)
{
    bool was = fresh;

    fresh = false;
    return was;
}

void viewfinder_draw(void)
{
    panel_fill_rect(VIEW_X, VIEWFINDER_Y, VIEWFINDER_SIZE, VIEWFINDER_SIZE, VIEW_LIGHT);
    if (have) {
        panel_draw_mono(VIEW_X, VIEWFINDER_Y, view, BITCOIN_VIEW_W, BITCOIN_VIEW_H,
                        VIEWFINDER_SCALE, VIEW_DARK);
    }
}
