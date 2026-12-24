// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/viewfinder.h"
#include "core/display_priv.h"
#include "shared/bitcoin_service_defs.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// The viewfinder of the camera, to aim at a QR code. Under it is the last code that NS decoded.
// NS sends both (TFM_BITCOIN_CAMERA_VIEW), so everything here is an NS claim.
// NS runs the camera and the decoder while this screen is open. Any key goes back.

#define CODE_X 12
#define CODE_Y (VIEWFINDER_Y + VIEWFINDER_SIZE + 8)
#define CODE_W (PANEL_W - 2 * CODE_X)
#define CODE_LINES 2
// Ends the last line if the code doesn't fit.
#define CUT_MARK "..."
#define CUT_LEN (sizeof(CUT_MARK) - 1)
// This is less than BITCOIN_CAMERA_CODE_MAX.
// So if NS had to cut a code, it never fits completely and always shows the mark.
#define CODE_LINE_MAX ((BITCOIN_CAMERA_CODE_MAX - 1) / CODE_LINES)

_Static_assert(CODE_LINE_MAX > CUT_LEN, "a line has no room for the mark");

// The code as NS sent it. code_n is 0 if there is none.
static uint8_t code[BITCOIN_CAMERA_CODE_MAX];
static size_t code_n;
static bool fresh; // got a code since the last draw

void display_camera_code(const uint8_t *c, size_t n)
{
    if (n == 0 || n > sizeof(code)) {
        return;
    }
    memcpy(code, c, n);
    code_n = n;
    fresh = true;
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
    viewfinder_draw();
    draw_code();
}

// A picture or a code from before the screen opened is old, so don't show it.
static void camera_enter(void *arg)
{
    (void)arg;

    viewfinder_open();
    code_n = 0;
    fresh = false;
    // The user is aiming, not pressing keys.
    display_stay_lit();
    draw();
}

static void camera_exit(void)
{
    viewfinder_close();
}

static void camera_back(void)
{
    display_show(&home_screen, NULL);
}

static void camera_tick(void)
{
    bool picture = viewfinder_fresh();

    if (picture || fresh) {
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
