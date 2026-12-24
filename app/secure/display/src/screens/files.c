// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/header.h"
#include "components/list.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "bitcoin/bitcoin_core.h"
#include "files/files.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Lists the PSBTs on the card, as NS reported them. The last row scans one with the camera.
// The list can change under this screen, so the tick reloads on a new generation.
// OK asks NS to sign the selected file or to start the scan. Then sign_job.c takes over.

static const char *labels[BITCOIN_FILES_MAX + 1];
static uint32_t shown_gen;
static uint8_t n; // number of files, labels[n] is the scan row
static uint8_t sel;
static bool wallet_open;

// The fingerprint is in RAM. The status call would need a PS lookup while the wallet is locked.
static void load(void)
{
    uint8_t fp[BITCOIN_FINGERPRINT_SIZE];

    shown_gen = files_generation();
    wallet_open =
        bitcoin_core_get_fingerprint(bitcoin_core_session_production(), fp) == PSA_SUCCESS;
    n = files_count();
    for (uint8_t i = 0; i < n; i++) {
        labels[i] = files_name(i);
    }
    labels[n] = "Scan QR code";
    if (sel > n) {
        sel = 0;
    }
}

// Returns NULL if there is a list to pick from. Only a card error counts as a failure.
// `kind` tells that if it is not NULL.
static const char *empty_text(state_kind_t *kind)
{
    if (kind) {
        *kind = STATE_PLAIN;
    }
    if (!wallet_open) {
        return "open a wallet first";
    }
    if (files_card() == BITCOIN_CARD_NONE) {
        return "insert SD card";
    }
    if (files_card() != BITCOIN_CARD_MOUNTED) {
        if (kind) {
            *kind = STATE_ALERT;
        }
        return "SD card error";
    }
    return NULL;
}

static void draw(void)
{
    state_kind_t kind;
    const char *empty = empty_text(&kind);

    panel_clear(COL_BG);
    header_draw("Sign");
    if (empty) {
        state_line_draw(kind, empty, STATE_Y);
        softkeys_set("back", NULL, NULL);
        return;
    }
    list_draw(labels, n + 1, sel);
    softkeys_set("back", n > 0 ? "next" : NULL, sel < n ? "open" : "scan");
}

static void files_enter(void *arg)
{
    (void)arg;

    sel = 0;
    load();
    draw();
}

static void files_del(void)
{
    display_show(&home_screen, NULL);
}

static void files_next(void)
{
    if (!empty_text(NULL) && n > 0) {
        sel = (sel + 1) % (n + 1);
        draw();
    }
}

// If the list has changed since the last draw, the user hasn't seen the new one.
// Let the tick draw it first.
static void files_ok(void)
{
    if (files_generation() != shown_gen || empty_text(NULL)) {
        return;
    }
    if (sel < n ? files_job_request_sign(labels[sel]) : files_job_request_sign_scan()) {
        display_show(&sign_job_screen, NULL);
    }
}

static void files_tick(void)
{
    if (files_generation() != shown_gen) {
        load();
        draw();
    }
}

const display_screen_ops_t files_screen = {
    .enter = files_enter,
    .on_del = files_del,
    .on_next = files_next,
    .on_ok = files_ok,
    .tick = files_tick,
};
