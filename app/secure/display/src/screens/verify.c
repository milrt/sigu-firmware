// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "attest/attest.h"
#include "components/header.h"
#include "components/label.h"
#include "components/pin_entry.h"
#include "components/qr.h"
#include "components/softkeys.h"
#include "qrcodegen.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The user types the code from the verify page and scans the QR code with that page.
// This screen never says that the device is genuine, because a fake could show the same words.
// It needs no wallet, so the user can check a new device before it holds a seed.

#define TITLE "Verify device"

// Version 6 at ECC level L holds 134 bytes (41x41).
#define QR_VERSION 6
#define QR_BUF_SIZE qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION)

_Static_assert(QR_BUF_SIZE - 1 <= PANEL_MONO_MAX, "the QR does not fit the panel pool");
_Static_assert(ATTEST_SIZE <= 134, "the attestation does not fit the QR");

enum phase {
    PHASE_CODE,
    PHASE_QR,
    PHASE_FAILED,
};

static enum phase phase;
static uint8_t qr[QR_BUF_SIZE];
// The encoder also takes its input from here.
static uint8_t qr_tmp[QR_BUF_SIZE];

static bool make_qr(const char *code)
{
    return attest_sign(code, qr_tmp) == PSA_SUCCESS &&
           qrcodegen_encodeBinary(qr_tmp, ATTEST_SIZE, qr, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN,
                                  QR_VERSION, qrcodegen_Mask_AUTO, true);
}

static void draw(void)
{
    if (phase == PHASE_QR) {
        qr_draw(qr);
        return;
    }
    panel_clear(COL_BG);
    if (phase == PHASE_CODE) {
        pin_entry_draw();
        return;
    }
    header_draw(TITLE, &font_16, COL_SURFACE, COL_MUTE);
    label_draw("cannot sign", &font_20, COL_INK, LABEL_CENTER, 0, 0);
    softkeys_set("back", NULL, NULL);
}

static void code_step(enum pin_entry_step s)
{
    if (s == PIN_ENTRY_CANCEL) {
        display_show(&menu_screen, NULL);
        return;
    }
    if (s == PIN_ENTRY_DONE) {
        phase = make_qr(pin_entry_pin()) ? PHASE_QR : PHASE_FAILED;
        pin_entry_wipe();
    }
    draw();
}

static void verify_enter(void *arg)
{
    (void)arg;

    phase = PHASE_CODE;
    pin_entry_start_code(TITLE, "code from the phone", ATTEST_CODE_LEN);
    draw();
}

static void verify_exit(void)
{
    pin_entry_wipe();
}

// After the code was shown, any key goes back to the menu.
static void verify_del(void)
{
    if (phase == PHASE_CODE) {
        code_step(pin_entry_del());
    } else {
        display_show(&menu_screen, NULL);
    }
}

static void verify_next(void)
{
    if (phase == PHASE_CODE) {
        code_step(pin_entry_next());
    } else {
        display_show(&menu_screen, NULL);
    }
}

static void verify_ok(void)
{
    if (phase == PHASE_CODE) {
        code_step(pin_entry_ok());
    } else {
        display_show(&menu_screen, NULL);
    }
}

const display_screen_ops_t verify_screen = {
    .enter = verify_enter,
    .exit = verify_exit,
    .on_del = verify_del,
    .on_next = verify_next,
    .on_ok = verify_ok,
};
