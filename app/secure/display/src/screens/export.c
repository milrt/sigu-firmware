// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "core/text.h"
#include "components/header.h"
#include "components/qr.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "bitcoin/bitcoin_core.h"
#include "files/files.h"
#include "shared/descriptor.h"
#include "qrcodegen.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Saves the open wallet to the card as a watch-only descriptor.
// NS gets the xpub and the fingerprint from the partition and writes the file,
// so the file is an NS claim.
// The "qr" key shows the same descriptor, but the partition makes that one from its own key.
// The fingerprint and the first receive address also come from the partition,
// and the user compares them with the wallet app that imports the file.

#define FIRST_ADDRESS_PATH "m/84'/0'/0'/0/0"

#define TEXT_X 12
#define TEXT_W 216
// Uses the same layout as Receive: a row with the fingerprint,
// and the first address in groups of 4.
#define GROUP 4
#define KIND_Y 36
#define FP_Y 60
#define ADDRESS_LABEL_Y 88
#define ADDRESS_Y 110
// After saving, the state line and the file name are at the top, so the address is smaller.
#define DONE_ADDRESS_Y (STATE_DETAIL_Y + 26)

#define FP_HEX_SIZE (2 * BITCOIN_FINGERPRINT_SIZE + 1)

// The descriptor always has 154 bytes.
// That is exactly what version 7 can hold at ECC level L (45x45).
#define QR_VERSION_MAX 7
#define QR_BUF_SIZE qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_MAX)

_Static_assert(QR_BUF_SIZE - 1 <= PANEL_MONO_MAX, "the QR does not fit the panel pool");

static bool have_wallet;
static char fp_text[FP_HEX_SIZE + 1];
static char name[sizeof("wallet-.txt") + FP_HEX_SIZE];
static char address[BITCOIN_ADDRESS_MAX_SIZE];
static char grouped[BITCOIN_ADDRESS_MAX_SIZE + BITCOIN_ADDRESS_MAX_SIZE / GROUP];
static files_job_state_t shown_state;
static uint8_t qr[QR_BUF_SIZE];
static uint8_t qr_tmp[QR_BUF_SIZE];
static bool qr_shown;

static bool our_job(void)
{
    return files_job_state() != FILES_JOB_IDLE && files_job_kind() == BITCOIN_JOB_EXPORT;
}

static const char *reason(uint32_t code)
{
    switch (code) {
    case BITCOIN_FILES_OK:
        return "saved to card";
    case BITCOIN_FILES_NO_CARD:
        return "no card";
    case BITCOIN_FILES_READ_FAILED:
        return "cannot read the wallet key";
    case BITCOIN_FILES_WRITE_FAILED:
        return "cannot write the card";
    default:
        return "failed";
    }
}

// NS gives the file the same name.
static void load(void)
{
    wallet_session_t *w = bitcoin_core_session_production();
    uint8_t fp[BITCOIN_FINGERPRINT_SIZE];
    size_t len = 0;

    have_wallet =
        bitcoin_core_get_fingerprint(w, fp) == PSA_SUCCESS &&
        bitcoin_core_get_address(w, FIRST_ADDRESS_PATH, address, sizeof(address)) == PSA_SUCCESS;
    if (!have_wallet) {
        return;
    }
    fp_text[0] = '\0';
    text_add_hex(fp_text, sizeof(fp_text), &len, fp, 2);
    text_add(fp_text, sizeof(fp_text), &len, " ");
    text_add_hex(fp_text, sizeof(fp_text), &len, fp + 2, 2);
    len = 0;
    grouped[0] = '\0';
    text_add_grouped(grouped, sizeof(grouped), &len, address, GROUP);
    len = 0;
    name[0] = '\0';
    text_add(name, sizeof(name), &len, "wallet-");
    text_add_hex(name, sizeof(name), &len, fp, sizeof(fp));
    text_add(name, sizeof(name), &len, ".txt");
}

static bool make_qr(void)
{
    wallet_session_t *w = bitcoin_core_session_production();
    uint8_t fp[BITCOIN_FINGERPRINT_SIZE];
    char xpub[BITCOIN_XPUB_MAX_SIZE];
    char desc[DESCRIPTOR_MAX_SIZE];

    return bitcoin_core_get_fingerprint(w, fp) == PSA_SUCCESS &&
           bitcoin_core_get_xpub(w, DESCRIPTOR_ACCOUNT_PATH, xpub, sizeof(xpub)) == PSA_SUCCESS &&
           descriptor_build(fp, xpub, desc, sizeof(desc)) != 0 &&
           qrcodegen_encodeText(desc, qr_tmp, qr, qrcodegen_Ecc_LOW, qrcodegen_VERSION_MIN,
                                QR_VERSION_MAX, qrcodegen_Mask_AUTO, true);
}

// Draws "fingerprint" on the left and the value on the right, on one baseline.
static void draw_fp_row(int y)
{
    int dy = font_16.line_height - font_mono_16.line_height;

    panel_draw_text(TEXT_X, y, "fingerprint", &font_16, COL_MUTE);
    panel_draw_text(PANEL_W - TEXT_X - panel_text_width(fp_text, &font_mono_16), y + dy, fp_text,
                    &font_mono_16, COL_INK);
}

static void draw_info(void)
{
    panel_draw_text(TEXT_X, KIND_Y, "watch-only", &font_16, COL_MUTE);
    draw_fp_row(FP_Y);
    panel_draw_text(TEXT_X, ADDRESS_LABEL_Y, "first address", &font_16, COL_MUTE);
    panel_draw_text_wrapped(TEXT_X, ADDRESS_Y, TEXT_W, grouped, &font_mono_18, COL_INK);
}

// The file name is an NS claim, so it is muted. The values under it come from the SP.
static void draw_done(void)
{
    bool ok = files_job_code() == BITCOIN_FILES_OK;

    if (ok) {
        state_line_draw(STATE_GOOD, "saved", STATE_Y);
        state_line_subject(name);
        draw_fp_row(STATE_DETAIL_Y);
        panel_draw_text_wrapped(TEXT_X, DONE_ADDRESS_Y, TEXT_W, grouped, &font_mono_16, COL_INK);
    } else {
        state_line_draw(STATE_ALERT, "not saved", STATE_Y);
        state_line_detail(reason(files_job_code()), STATE_SUBJECT_Y);
    }
    softkeys_set("back", NULL, "done");
}

static void draw(void)
{
    shown_state = files_job_state();
    if (qr_shown) {
        qr_draw(qr);
        return;
    }
    panel_clear(COL_BG);
    if (!have_wallet) {
        header_draw("Export");
        state_line_draw(STATE_PLAIN, "no wallet open", STATE_Y);
        softkeys_set("back", NULL, NULL);
        return;
    }
    header_draw_note("Export", "BIP84", COL_MUTE);
    if (!our_job()) {
        draw_info();
        softkeys_set("back", "qr", "save");
        return;
    }
    if (shown_state == FILES_JOB_DONE) {
        draw_done();
        return;
    }
    state_line_draw(STATE_BUSY, "saving...", STATE_Y);
    state_line_subject(name);
    state_line_hold("keep the card in");
    softkeys_set("cancel", NULL, NULL);
}

static void export_enter(void *arg)
{
    (void)arg;

    qr_shown = false;
    load();
    draw();
}

// Any key on the QR code goes back to the info and does nothing else.
static bool hide_qr(void)
{
    if (!qr_shown) {
        return false;
    }
    qr_shown = false;
    draw();
    return true;
}

// Don't close a job that is not ours.
static void export_leave(void)
{
    if (our_job()) {
        files_job_close();
    }
    display_show(&home_screen, NULL);
}

static void export_del(void)
{
    if (!hide_qr()) {
        export_leave();
    }
}

static void export_next(void)
{
    if (hide_qr() || !have_wallet || our_job()) {
        return;
    }
    if (make_qr()) {
        qr_shown = true;
        draw();
    }
}

static void export_ok(void)
{
    if (hide_qr()) {
        return;
    }
    if (!our_job()) {
        if (have_wallet && files_job_request_export()) {
            draw();
        }
    } else if (files_job_state() == FILES_JOB_DONE) {
        export_leave();
    }
}

static void export_tick(void)
{
    if (files_job_state() != shown_state) {
        draw();
    }
}

const display_screen_ops_t export_screen = {
    .enter = export_enter,
    .on_del = export_del,
    .on_next = export_next,
    .on_ok = export_ok,
    .tick = export_tick,
};
