// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "core/text.h"
#include "components/header.h"
#include "components/label.h"
#include "components/qr.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "bitcoin/bitcoin_core.h"
#include "qrcodegen.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Shows a receive address of the open wallet. The partition derives it, and NS never sees it.
// If a computer or phone shows an address, the user can check it against this screen.
// The "qr" key shows the same address as a QR code for a phone wallet.

#define PATH_PREFIX "m/84'/0'/0'/0/"
// The same limit as for change. So the review knows every address that we show here as ours.
#define INDEX_MAX 1000
#define GROUP 4

#define TEXT_X 12
#define TEXT_W 216
#define PATH_Y 36
#define ADDRESS_Y 62
#define FP_Y 166

// "73c5 da0a", like on the status screen.
#define FP_TEXT_SIZE (2 * BITCOIN_FINGERPRINT_SIZE + 2)

// A P2WPKH address in uppercase has 42 characters.
// Version 2 at ECC level L holds 47 in alphanumeric mode (25x25).
#define QR_VERSION_MAX 2
#define QR_BUF_SIZE qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_MAX)

_Static_assert(QR_BUF_SIZE - 1 <= PANEL_MONO_MAX, "the QR does not fit the panel pool");

static uint16_t shown_index;
static bool have_wallet;
static char path[sizeof(PATH_PREFIX) + 4];
static char address[BITCOIN_ADDRESS_MAX_SIZE];
static char grouped[BITCOIN_ADDRESS_MAX_SIZE + BITCOIN_ADDRESS_MAX_SIZE / GROUP];
static char index_text[sizeof("#999")];
static char fp_text[FP_TEXT_SIZE];
static bool temporary;
static uint8_t qr[QR_BUF_SIZE];
static uint8_t qr_tmp[QR_BUF_SIZE];
static bool qr_shown;

static void load(void)
{
    wallet_session_t *w = bitcoin_core_session_production();
    uint8_t fp[BITCOIN_FINGERPRINT_SIZE];
    size_t len = 0;

    path[0] = '\0';
    text_add(path, sizeof(path), &len, PATH_PREFIX);
    text_add_u32(path, sizeof(path), &len, shown_index);
    len = 0;
    index_text[0] = '\0';
    text_add(index_text, sizeof(index_text), &len, "#");
    text_add_u32(index_text, sizeof(index_text), &len, shown_index);

    have_wallet = bitcoin_core_get_fingerprint(w, fp) == PSA_SUCCESS &&
                  bitcoin_core_get_address(w, path, address, sizeof(address)) == PSA_SUCCESS;
    if (!have_wallet) {
        return;
    }
    // Groups of 4 are easier to compare.
    len = 0;
    grouped[0] = '\0';
    text_add_grouped(grouped, sizeof(grouped), &len, address, GROUP);
    temporary = bitcoin_core_is_temporary(w);
    len = 0;
    fp_text[0] = '\0';
    text_add_hex(fp_text, sizeof(fp_text), &len, fp, 2);
    text_add(fp_text, sizeof(fp_text), &len, " ");
    text_add_hex(fp_text, sizeof(fp_text), &len, fp + 2, 2);
}

// Bech32 ignores upper and lower case.
// In uppercase, the QR code can use the alphanumeric mode, as BIP173 suggests.
static bool make_qr(void)
{
    char upper[BITCOIN_ADDRESS_MAX_SIZE];
    size_t i;

    for (i = 0; address[i]; i++) {
        char c = address[i];

        upper[i] = c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
    }
    upper[i] = '\0';
    return qrcodegen_encodeText(upper, qr_tmp, qr, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN,
                                QR_VERSION_MAX, qrcodegen_Mask_AUTO, true);
}

static void draw(void)
{
    if (qr_shown) {
        qr_draw(qr);
        return;
    }
    panel_clear(COL_BG);
    if (!have_wallet) {
        header_draw("Receive");
        state_line_draw(STATE_PLAIN, "no wallet open", STATE_Y);
        softkeys_set("back", NULL, NULL);
        return;
    }
    header_draw_note("Receive", index_text, COL_MUTE);
    label_draw(path, &font_mono_16, COL_MUTE, LABEL_TOP_LEFT, TEXT_X, PATH_Y);
    // Four groups per line in the 18 px mono font. Lines only break between groups.
    panel_draw_text_wrapped(TEXT_X, ADDRESS_Y, TEXT_W, grouped, &font_mono_18, COL_INK);
    label_draw(temporary ? "temp wallet" : "fingerprint", &font_16, COL_MUTE, LABEL_TOP_LEFT,
               TEXT_X, FP_Y);
    panel_draw_text(PANEL_W - TEXT_X - panel_text_width(fp_text, &font_mono_16), FP_Y, fp_text,
                    &font_mono_16, COL_INK);
    softkeys_set("back", "qr", "next");
}

static void show(uint16_t i)
{
    shown_index = i % INDEX_MAX;
    load();
    draw();
}

// Always start at index 0. The Export screen shows the same address.
static void receive_enter(void *arg)
{
    (void)arg;

    qr_shown = false;
    show(0);
}

// Any key on the QR code goes back to the address and does nothing else.
static bool hide_qr(void)
{
    if (!qr_shown) {
        return false;
    }
    qr_shown = false;
    draw();
    return true;
}

static void receive_del(void)
{
    if (!hide_qr()) {
        display_show(&home_screen, NULL);
    }
}

// NEXT shows the QR code, like on the Export screen. OK goes to the next address.
static void receive_next(void)
{
    if (hide_qr() || !have_wallet) {
        return;
    }
    if (make_qr()) {
        qr_shown = true;
        draw();
    }
}

static void receive_ok(void)
{
    if (!hide_qr() && have_wallet) {
        show(shown_index + 1);
    }
}

const display_screen_ops_t receive_screen = {
    .enter = receive_enter,
    .on_del = receive_del,
    .on_next = receive_next,
    .on_ok = receive_ok,
};
