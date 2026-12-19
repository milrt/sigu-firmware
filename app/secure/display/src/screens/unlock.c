// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/header.h"
#include "components/passphrase_entry.h"
#include "components/pin_entry.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "bitcoin/bitcoin_core.h"
#include "core/text.h"
#include <stdbool.h>
#include <stddef.h>

// PIN, with the pattern after the first digits -> open, or "phrase" and the passphrase first.
// The back key in the passphrase editor goes back to the full PIN.

#define TITLE "Unlock"

enum phase {
    PHASE_PIN,
    PHASE_PASS,
    PHASE_OPEN,
    PHASE_MSG,
};

static enum phase phase;
static const char *msg;
static state_kind_t msg_kind;
static bool pending;
static char note[32];
static uint16_t note_color;

// We read the tries that are left from PS, so the note is always right.
static void set_note(const char *prefix)
{
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;
    size_t len = 0;

    note[0] = '\0';
    note_color = COL_MUTE;
    // If no try was used, show nothing. The count only appears after a wrong PIN.
    if (bitcoin_core_status(bitcoin_core_session_production(), &state, &attempts) != PSA_SUCCESS ||
        attempts == BITCOIN_ATTEMPTS_NA || attempts >= BITCOIN_PIN_TRIES) {
        return;
    }
    // The red line is enough, and with the prefix it doesn't fit on the panel.
    if (attempts == 1) {
        text_add(note, sizeof(note), &len, "last try, then wipe");
        note_color = COL_ALERT;
        return;
    }
    text_add(note, sizeof(note), &len, prefix);
    text_add_u32(note, sizeof(note), &len, attempts);
    text_add(note, sizeof(note), &len, " tries left");
}

static void start_pin(const char *prefix)
{
    set_note(prefix);
    phase = PHASE_PIN;
    pin_entry_start(TITLE, note, note_color);
    pin_entry_show_pattern();
    pin_entry_offer_passphrase();
}

static void draw_msg(void)
{
    header_draw(TITLE);
    state_line_draw(pending ? STATE_BUSY : msg_kind, msg, STATE_Y);
    softkeys_set(pending ? NULL : "back", NULL, pending ? NULL : "done");
}

static void draw(void)
{
    panel_clear(COL_BG);
    switch (phase) {
    case PHASE_PIN:
        pin_entry_draw();
        break;
    case PHASE_PASS:
        passphrase_entry_draw();
        break;
    case PHASE_OPEN:
    case PHASE_MSG:
        draw_msg();
        break;
    }
}

// exit() wipes the PIN and the passphrase.
static void leave(void)
{
    display_show(&status_screen, NULL);
}

static void show_msg(const char *text, state_kind_t kind)
{
    msg_kind = kind;
    phase = PHASE_MSG;
    msg = text;
    draw();
}

// Looking at the pattern may have used the last try and wiped the wallet.
static void retry(void)
{
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;

    if (bitcoin_core_status(bitcoin_core_session_production(), &state, &attempts) == PSA_SUCCESS &&
        state == BITCOIN_STATUS_NONE) {
        show_msg("wallet wiped", STATE_PLAIN);
        return;
    }
    start_pin("");
}

// We open one tick later, so that the panel shows "opening..." before PBKDF2 blocks the thread.
static void start_open(void)
{
    phase = PHASE_OPEN;
    pending = true;
    msg = "opening...";
}

static void pin_step(enum pin_entry_step s)
{
    if (s == PIN_ENTRY_CANCEL) {
        leave();
        return;
    }
    if (s == PIN_ENTRY_RETRY) {
        retry();
    }
    if (s == PIN_ENTRY_PHRASE) {
        phase = PHASE_PASS;
        passphrase_entry_start();
    }
    if (s == PIN_ENTRY_DONE) {
        passphrase_entry_none();
        start_open();
    }
    draw();
}

static void pass_step(enum passphrase_entry_step s)
{
    if (s == PASSPHRASE_ENTRY_CANCEL) {
        phase = PHASE_PIN;
    } else if (s == PASSPHRASE_ENTRY_DONE) {
        start_open();
    }
    draw();
}

// A wrong PIN returns INVALID_SIGNATURE. The last wrong PIN also removes the record.
// So we need the status to tell a retry from a wipe.
static void open_failed(psa_status_t status)
{
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;

    if (bitcoin_core_status(bitcoin_core_session_production(), &state, &attempts) == PSA_SUCCESS &&
        state == BITCOIN_STATUS_NONE) {
        show_msg("wallet wiped", STATE_PLAIN);
        return;
    }
    if (status == PSA_ERROR_INVALID_SIGNATURE) {
        start_pin("wrong PIN, ");
        draw();
        return;
    }
    show_msg("unlock failed", STATE_ALERT);
}

static void unlock_tick(void)
{
    wallet_session_t *w = bitcoin_core_session_production();
    psa_status_t status;

    if (phase != PHASE_OPEN || !pending) {
        return;
    }
    pending = false;

    status = bitcoin_core_open(w, pin_entry_pin(), passphrase_entered());
    pin_entry_wipe();
    passphrase_clear();
    if (status == PSA_SUCCESS) {
        leave();
        return;
    }
    open_failed(status);
}

static void msg_back(void)
{
    if (!pending) {
        leave();
    }
}

static void unlock_del(void)
{
    switch (phase) {
    case PHASE_PIN:
        pin_step(pin_entry_del());
        break;
    case PHASE_PASS:
        pass_step(passphrase_entry_del());
        break;
    case PHASE_OPEN:
    case PHASE_MSG:
        msg_back();
        break;
    }
}

static void unlock_next(void)
{
    switch (phase) {
    case PHASE_PIN:
        pin_step(pin_entry_next());
        break;
    case PHASE_PASS:
        pass_step(passphrase_entry_next());
        break;
    case PHASE_OPEN:
    case PHASE_MSG:
        break;
    }
}

static void unlock_ok(void)
{
    switch (phase) {
    case PHASE_PIN:
        pin_step(pin_entry_ok());
        break;
    case PHASE_PASS:
        pass_step(passphrase_entry_ok());
        break;
    case PHASE_OPEN:
    case PHASE_MSG:
        msg_back();
        break;
    }
}

static void unlock_enter(void *arg)
{
    (void)arg;

    pending = false;
    start_pin("");
    draw();
}

// The PIN and the passphrase must not stay in RAM after we leave the screen.
static void unlock_exit(void)
{
    pin_entry_wipe();
    passphrase_clear();
}

const display_screen_ops_t unlock_screen = {
    .enter = unlock_enter,
    .exit = unlock_exit,
    .on_del = unlock_del,
    .on_next = unlock_next,
    .on_ok = unlock_ok,
    .tick = unlock_tick,
};
