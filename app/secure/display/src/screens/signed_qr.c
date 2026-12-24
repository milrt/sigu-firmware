// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/header.h"
#include "components/qr.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "core/display_priv.h"
#include "files/files.h"
#include "qrcodegen.h"
#include <stdbool.h>
#include <stdint.h>

// Shows the signed PSBT as an animated QR code, to scan with the wallet app.
// The text comes from NS. That is fine: a wrong signature would not be valid.
// Any key goes back to the result.

// All codes have the same version, so the size doesn't jump.
// 9 is the largest one with 4 pixels per module. With 3, cameras read it much worse.
#define QR_VERSION 9
#define QR_BUF_SIZE qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION)
// Trying all masks to find the best one would make each code several times slower.
#define QR_MASK qrcodegen_Mask_0

_Static_assert(QR_BUF_SIZE - 1 <= PANEL_MONO_MAX, "the QR does not fit the panel pool");

static uint8_t qr[QR_BUF_SIZE];
static bool have;
static bool fresh;

bool display_ur_code(const char *text)
{
    uint8_t tmp[QR_BUF_SIZE];

    have = qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_LOW, QR_VERSION, QR_VERSION, QR_MASK,
                                true);
    fresh = true;
    return have;
}

static void draw(void)
{
    if (have) {
        qr_draw(qr);
        return;
    }
    panel_clear(COL_BG);
    header_draw("Sign");
    state_line_draw(STATE_BUSY, "making QR codes...", STATE_Y);
    softkeys_set("back", NULL, NULL);
}

static void signed_qr_enter(void *arg)
{
    (void)arg;

    have = false;
    fresh = false;
    if (!files_job_show_qr()) {
        display_show(&sign_job_screen, NULL);
        return;
    }
    display_stay_lit(); // the user is scanning, not pressing keys
    draw();
}

static void signed_qr_exit(void)
{
    files_job_hide_qr();
}

static void signed_qr_back(void)
{
    display_show(&sign_job_screen, NULL);
}

static void signed_qr_tick(void)
{
    if (fresh) {
        fresh = false;
        draw();
    }
}

const display_screen_ops_t signed_qr_screen = {
    .enter = signed_qr_enter,
    .exit = signed_qr_exit,
    .on_del = signed_qr_back,
    .on_next = signed_qr_back,
    .on_ok = signed_qr_back,
    .tick = signed_qr_tick,
};
