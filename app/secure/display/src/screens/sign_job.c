// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/header.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "components/viewfinder.h"
#include "core/text.h"
#include "bitcoin/bitcoin_core.h"
#include "files/files.h"
#include <stdbool.h>
#include <stdint.h>

// One sign job, from the file list to the result. The PSBT comes from the card or the camera.
// NS reads it, drives the tx session and writes the signed file.
// The scan progress, the picture and "saved" are NS claims.
// Only the numbers on the review screen come from the partition.

#define TX_POLL_TICKS 10

// Layout of a scan. The text goes above the picture, because below it there is only room for a bar.
#define TEXT_X 12
#define TEXT_W (PANEL_W - 2 * TEXT_X)
#define SCAN_TEXT_Y 2
#define SCAN_BAR_Y (VIEWFINDER_Y + VIEWFINDER_SIZE + 6)
#define SCAN_BAR_H 4

static files_job_state_t shown_state;
static files_scan_t shown_scan;
static bool shown_scanning;
static bool reviewed;
static int tx_ticks;

static const char *reason(uint32_t code)
{
    switch (code) {
    case BITCOIN_FILES_OK:
        return "saved to card";
    case BITCOIN_FILES_NO_CARD:
        return "no card";
    case BITCOIN_FILES_READ_FAILED:
        return "cannot read the file";
    case BITCOIN_FILES_TOO_BIG:
        return "PSBT too big";
    case BITCOIN_FILES_BAD_PSBT:
        return "not a valid PSBT";
    case BITCOIN_FILES_NOT_SIGNED:
        return "the wallet did not sign it";
    case BITCOIN_FILES_WRITE_FAILED:
        return "cannot write the card";
    case BITCOIN_FILES_NO_CAMERA:
        return "no camera";
    case BITCOIN_FILES_REJECTED:
        return "rejected";
    default:
        return "failed";
    }
}

// The text is in its own band, so a new picture doesn't send it again.
static void draw_scan(const files_scan_t *scan)
{
    char count[16] = "";
    size_t len = 0;

    if (!scan->on) {
        header_draw("Sign");
        state_line_draw(STATE_BUSY, "starting camera...", STATE_Y);
        return;
    }
    viewfinder_draw();
    if (scan->count == 0) {
        panel_draw_text(TEXT_X, SCAN_TEXT_Y, "Point at the QR code", &font_16, COL_INK);
        return;
    }
    text_add_u32(count, sizeof(count), &len, scan->have);
    text_add(count, sizeof(count), &len, " of ");
    text_add_u32(count, sizeof(count), &len, scan->count);
    panel_draw_text(TEXT_X, SCAN_TEXT_Y, count, &font_16, COL_INK);
    panel_fill_rect(TEXT_X, SCAN_BAR_Y, TEXT_W, SCAN_BAR_H, COL_SURFACE);
    panel_fill_rect(TEXT_X, SCAN_BAR_Y, TEXT_W * scan->have / scan->count, SCAN_BAR_H, COL_INK);
}

// A scan has no file name until NS has saved the signed PSBT.
static int draw_name(void)
{
    const char *name = files_job_name();

    return name[0] ? state_line_subject(name) : STATE_SUBJECT_Y;
}

static const char *busy_text(void)
{
    if (reviewed) {
        return "saving...";
    }
    return files_job_kind() == BITCOIN_JOB_SIGN_SCAN ? "reading PSBT..." : "reading card...";
}

// BITCOIN_FILES_OK comes from NS, so we say "signed" only if we really signed in this job.
static const char *done_text(bool ok)
{
    if (files_job_amounts_changed()) {
        return "signed before with other amounts";
    }
    if (files_job_code() == BITCOIN_FILES_OK && !ok) {
        return "the card says saved, but nothing was signed";
    }
    return reason(files_job_code());
}

static void draw(void)
{
    bool ok = files_job_has_qr();

    shown_state = files_job_state();
    shown_scan = *files_job_scan();
    shown_scanning = files_job_scanning();
    panel_clear(COL_BG);
    if (shown_scanning) {
        draw_scan(&shown_scan);
        softkeys_set("cancel", NULL, NULL);
        return;
    }
    header_draw("Sign");
    // The file name is an NS claim, so it is muted and never the title.
    if (shown_state == FILES_JOB_DONE) {
        state_line_draw(ok ? STATE_GOOD : STATE_ALERT, ok ? "signed" : "not signed", STATE_Y);
        state_line_detail(done_text(ok), draw_name());
        softkeys_set("back", ok ? "qr" : NULL, "done");
        return;
    }
    state_line_draw(STATE_BUSY, busy_text(), STATE_Y);
    (void)draw_name();
    state_line_hold("keep the card in");
    softkeys_set("cancel", NULL, NULL);
}

// The file list opens this screen with a new REQUESTED job.
// The review comes back with BUSY or DONE.
static void job_enter(void *arg)
{
    files_job_state_t state = files_job_state();

    (void)arg;

    if (state == FILES_JOB_IDLE) {
        display_show(&files_screen, NULL);
        return;
    }
    if (state == FILES_JOB_REQUESTED) {
        reviewed = false;
    }
    tx_ticks = 0;
    if (files_job_scanning()) {
        display_stay_lit(); // the user is aiming, not pressing keys
    }
    draw();
}

// Also called when the device locks. That ends the scan, and NS notices with its next report.
static void job_exit(void)
{
    if (files_job_scanning()) {
        files_job_close();
    }
    viewfinder_close();
}

// Abort the tx only if the job is BUSY.
// Before NS takes the job, a tx in the session doesn't belong to it.
static void job_leave(void)
{
    if (files_job_state() == FILES_JOB_BUSY) {
        bitcoin_core_tx_abort(bitcoin_core_session_production());
    }
    files_job_close();
    display_show(&files_screen, NULL);
}

// Shows the signed PSBT as QR codes. Any key there comes back to this result.
static void job_next(void)
{
    if (files_job_has_qr()) {
        display_show(&signed_qr_screen, NULL);
    }
}

static void job_ok(void)
{
    if (files_job_state() == FILES_JOB_DONE) {
        job_leave();
    }
}

// The camera runs once NS has sent its first report. Open the viewfinder then.
static void scan_tick(void)
{
    const files_scan_t *scan = files_job_scan();

    if (scan->on && !display_camera_open()) {
        viewfinder_open();
    }
    if (viewfinder_fresh() || scan->on != shown_scan.on || scan->have != shown_scan.have ||
        scan->count != shown_scan.count) {
        draw();
    }
}

// Open the review only if the job is BUSY.
// Before NS takes the job, a tx in the session comes from another NS caller.
static void job_tick(void)
{
    if (files_job_scanning()) {
        scan_tick();
        return;
    }
    viewfinder_close();
    if (files_job_state() == FILES_JOB_BUSY && !reviewed && ++tx_ticks >= TX_POLL_TICKS) {
        tx_ticks = 0;
        if (review_tx_waiting()) {
            reviewed = true;
            display_show(&review_screen, NULL);
            return;
        }
    }
    if (files_job_state() != shown_state || shown_scanning) {
        draw();
    }
}

const display_screen_ops_t sign_job_screen = {
    .enter = job_enter,
    .exit = job_exit,
    .on_del = job_leave,
    .on_next = job_next,
    .on_ok = job_ok,
    .tick = job_tick,
};
