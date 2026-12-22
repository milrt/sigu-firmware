// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "shared/bitcoin_service_defs.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// The viewfinder of the camera, to aim at a QR code. Under it is the last code that NS decoded.
// NS sends both (TFM_BITCOIN_CAMERA_VIEW), so everything here is an NS claim.
// NS runs the camera and the decoder while this screen is open. Any key goes back.

// Smaller than the panel. 160 x 160 pixels take 51 ms on the wire, and a camera frame takes 120 ms.
// The whole panel would take 115 ms, and then you see each picture come in from the top.
#define VIEW_SCALE 2
#define VIEW_SIZE (BITCOIN_VIEW_W * VIEW_SCALE)
#define VIEW_X ((PANEL_W - VIEW_SIZE) / 2)
// One band (24 px) from the top, so that the code under it is in its own bands.
// The panel always sends a band with text completely, and the picture changes with every frame.
#define VIEW_Y 24
// The picture as the decoder sees it, so the colors do not follow the theme.
#define VIEW_DARK RGB565(0x000000)
#define VIEW_LIGHT RGB565(0xFFFFFF)

#define CODE_X 12
#define CODE_Y (VIEW_Y + VIEW_SIZE + 8)
#define CODE_W (PANEL_W - 2 * CODE_X)
#define CODE_LINES 2
// Ends the last line if the code doesn't fit.
#define CUT_MARK "..."
#define CUT_LEN (sizeof(CUT_MARK) - 1)
// This is less than BITCOIN_CAMERA_CODE_MAX.
// So if NS had to cut a code, it never fits completely and always shows the mark.
#define CODE_LINE_MAX ((BITCOIN_CAMERA_CODE_MAX - 1) / CODE_LINES)

_Static_assert(BITCOIN_VIEW_SIZE <= PANEL_MONO_MAX, "the picture does not fit the panel pool");
_Static_assert(BITCOIN_VIEW_W == BITCOIN_VIEW_H && VIEW_SIZE <= PANEL_W && VIEW_SIZE <= PANEL_H,
               "the picture does not fit the panel");
_Static_assert(CODE_LINE_MAX > CUT_LEN, "a line has no room for the mark");

static uint8_t view[BITCOIN_VIEW_SIZE];
// The code as NS sent it. code_n is 0 if there is none.
static uint8_t code[BITCOIN_CAMERA_CODE_MAX];
static size_t code_n;
static bool open;
// We have a picture, and we got a picture or a code since the last draw.
static bool have;
static bool fresh;

uint8_t *display_camera_view(void)
{
    have = true;
    fresh = true;
    return view;
}

void display_camera_code(const uint8_t *c, size_t n)
{
    if (n == 0 || n > sizeof(code)) {
        return;
    }
    memcpy(code, c, n);
    code_n = n;
    fresh = true;
}

bool display_camera_open(void)
{
    return open;
}

// How many chars fit on a line. In a mono font every char is as wide as "0".
static size_t line_chars(void)
{
    size_t n = (size_t)(CODE_W / panel_text_width("0", &font_mono_16));

    return n < CODE_LINE_MAX ? n : CODE_LINE_MAX;
}

// Draws the code in mono lines. If it is too long, the last line ends with the mark.
// A byte that is not printable ASCII shows as '?'.
static void draw_code(void)
{
    char line[CODE_LINE_MAX + 1];
    size_t per = line_chars();
    bool cut = code_n > CODE_LINES * per;
    size_t at = 0;

    for (int row = 0; row < CODE_LINES && at < code_n; row++) {
        size_t n = code_n - at < per ? code_n - at : per;
        int y = CODE_Y + row * font_mono_16.line_height;

        if (cut && row == CODE_LINES - 1) {
            n = per - CUT_LEN;
        }
        for (size_t i = 0; i < n; i++) {
            uint8_t b = code[at + i];

            line[i] = b >= 0x20 && b <= 0x7e ? (char)b : '?';
        }
        line[n] = '\0';
        panel_draw_text(CODE_X, y, line, &font_mono_16, COL_MUTE);
        if (cut && row == CODE_LINES - 1) {
            panel_draw_text(CODE_X + panel_text_width(line, &font_mono_16), y, CUT_MARK,
                            &font_mono_16, COL_INK);
        }
        at += n;
    }
}

static void draw(void)
{
    // The picture only uses rects and a bitmap, no text.
    // So the panel only sends the pixels under them.
    panel_clear(COL_BG);
    panel_fill_rect(VIEW_X, VIEW_Y, VIEW_SIZE, VIEW_SIZE, VIEW_LIGHT);
    if (have) {
        panel_draw_mono(VIEW_X, VIEW_Y, view, BITCOIN_VIEW_W, BITCOIN_VIEW_H, VIEW_SCALE,
                        VIEW_DARK);
    }
    draw_code();
}

// A picture or a code from before the screen opened is old, so don't show it.
static void camera_enter(void *arg)
{
    (void)arg;

    open = true;
    have = false;
    code_n = 0;
    fresh = false;
    // The user is aiming, not pressing keys.
    display_stay_lit();
    draw();
}

static void camera_exit(void)
{
    open = false;
}

static void camera_back(void)
{
    display_show(&home_screen, NULL);
}

static void camera_tick(void)
{
    if (fresh) {
        fresh = false;
        draw();
    }
}

const display_screen_ops_t camera_screen = {
    .enter = camera_enter,
    .exit = camera_exit,
    .on_del = camera_back,
    .on_next = camera_back,
    .on_ok = camera_back,
    .tick = camera_tick,
};
