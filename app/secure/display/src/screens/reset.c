// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "core/text.h"
#include "components/header.h"
#include "components/pin_entry.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "bitcoin/bitcoin_core.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Wipe wallet. It needs the PIN and shows the pattern after the first digits, like unlock does.

#define TEXT_X 12
#define TEXT_W 216
#define TEXT_Y 38

enum phase {
    PHASE_CONFIRM,
    PHASE_PIN,
    PHASE_WIPE,
    PHASE_MSG,
};

#define TITLE "Wipe wallet"

static const char *const warning =
    "Removes the wallet from this device. Only the backup words can restore it.";

static const char *const unreadable_warning =
    "This app cannot read the stored wallet. A newer app may. Wiping removes it. Only the "
    "backup words can restore it.";

static enum phase phase;
static bool pending;
static bool wiped;
// The record has a format that this app can't read.
// Wiping it needs no PIN, because we can't check one.
static bool unreadable;
static const char *msg;
static state_kind_t msg_kind;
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
    if (attempts == 1) {
        text_add(note, sizeof(note), &len, "last try, then wipe");
        note_color = COL_ALERT;
        return;
    }
    text_add(note, sizeof(note), &len, prefix);
    text_add_u32(note, sizeof(note), &len, attempts);
    text_add(note, sizeof(note), &len, " tries left");
}

static void draw(void)
{
    panel_clear(COL_BG);
    if (phase == PHASE_PIN) {
        pin_entry_draw();
        return;
    }
    header_draw(TITLE);
    switch (phase) {
    case PHASE_CONFIRM:
        // The warning is the only thing on the screen, so it is large. The wipe key is red.
        panel_draw_text_wrapped(TEXT_X, TEXT_Y, TEXT_W, unreadable ? unreadable_warning : warning,
                                &font_20, COL_INK);
        softkeys_set_danger("back", NULL, "wipe");
        break;
    case PHASE_WIPE:
    case PHASE_MSG:
        state_line_draw(pending ? STATE_BUSY : msg_kind, msg, STATE_Y);
        softkeys_set(pending || wiped ? NULL : "back", NULL, pending ? NULL : "done");
        break;
    case PHASE_PIN:
        break;
    }
}

static void show(enum phase p)
{
    phase = p;
    draw();
}

static void show_msg(const char *text, state_kind_t kind)
{
    msg = text;
    msg_kind = kind;
    show(PHASE_MSG);
}

static void start_pin(const char *prefix)
{
    set_note(prefix);
    pin_entry_start(TITLE, note, note_color);
    pin_entry_show_pattern();
    show(PHASE_PIN);
}

// Looking at the pattern may have used the last try and wiped the wallet.
static void retry(void)
{
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;

    if (bitcoin_core_status(bitcoin_core_session_production(), &state, &attempts) == PSA_SUCCESS &&
        state == BITCOIN_STATUS_NONE) {
        wiped = true;
        show_msg("wallet wiped", STATE_PLAIN);
        return;
    }
    start_pin("");
}

static void pin_step(enum pin_entry_step s)
{
    if (s == PIN_ENTRY_CANCEL) {
        show(PHASE_CONFIRM);
        return;
    }
    if (s == PIN_ENTRY_RETRY) {
        retry();
        return;
    }
    if (s == PIN_ENTRY_DONE) {
        pending = true;
        msg = "wiping...";
        show(PHASE_WIPE);
        return;
    }
    draw();
}

// The last wrong PIN also removes the record. So we need the status to tell a retry from a wipe.
static void wipe_done(psa_status_t status)
{
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;

    if (status == PSA_SUCCESS ||
        (bitcoin_core_status(bitcoin_core_session_production(), &state, &attempts) == PSA_SUCCESS &&
         state == BITCOIN_STATUS_NONE)) {
        wiped = true;
        show_msg("wallet wiped", STATE_PLAIN);
    } else if (status == PSA_ERROR_INVALID_SIGNATURE) {
        start_pin("wrong PIN, ");
    } else if (status == PSA_ERROR_DOES_NOT_EXIST) {
        show_msg("no stored wallet", STATE_PLAIN);
    } else {
        show_msg("wipe failed", STATE_ALERT);
    }
}

// After a wipe, the status screen continues with wallet setup.
static void leave(void)
{
    display_show(wiped ? &status_screen : &home_screen, NULL);
}

// If there is no wallet, don't ask for a PIN.
static void open_wipe(void)
{
    bool exists = false;
    psa_status_t status;

    unreadable = false;
    status = bitcoin_core_stored(bitcoin_core_session_production(), &exists);
    if (status == PSA_ERROR_DATA_INVALID) {
        unreadable = true;
        show(PHASE_CONFIRM);
    } else if (status != PSA_SUCCESS) {
        show_msg("cannot read the wallet", STATE_ALERT);
    } else if (!exists) {
        show_msg("no stored wallet", STATE_PLAIN);
    } else {
        show(PHASE_CONFIRM);
    }
}

static void confirm(void)
{
    if (unreadable) {
        pending = true;
        msg = "wiping...";
        show(PHASE_WIPE);
    } else {
        start_pin("");
    }
}

static void reset_del(void)
{
    switch (phase) {
    case PHASE_CONFIRM:
    case PHASE_MSG:
        leave();
        break;
    case PHASE_PIN:
        pin_step(pin_entry_del());
        break;
    case PHASE_WIPE:
        break;
    }
}

static void reset_next(void)
{
    if (phase == PHASE_PIN) {
        pin_step(pin_entry_next());
    }
}

static void reset_ok(void)
{
    switch (phase) {
    case PHASE_CONFIRM:
        confirm();
        break;
    case PHASE_PIN:
        pin_step(pin_entry_ok());
        break;
    case PHASE_MSG:
        leave();
        break;
    case PHASE_WIPE:
        break;
    }
}

// We wipe one tick later, so that the panel shows "wiping..." before PBKDF2 blocks the thread.
static void reset_tick(void)
{
    psa_status_t status;

    if (phase != PHASE_WIPE || !pending) {
        return;
    }
    pending = false;
    if (unreadable) {
        status = bitcoin_core_discard_unreadable(bitcoin_core_session_production());
    } else {
        status = bitcoin_core_destroy(bitcoin_core_session_production(), pin_entry_pin());
    }
    pin_entry_wipe();
    wipe_done(status);
}

void reset_show_wallet(void)
{
    display_show(&reset_screen, NULL);
}

static void reset_enter(void *arg)
{
    (void)arg;

    pending = false;
    wiped = false;
    unreadable = false;
    open_wipe();
}

// The PIN must not stay in RAM after we leave the screen.
static void reset_exit(void)
{
    pin_entry_wipe();
}

const display_screen_ops_t reset_screen = {
    .enter = reset_enter,
    .exit = reset_exit,
    .on_del = reset_del,
    .on_next = reset_next,
    .on_ok = reset_ok,
    .tick = reset_tick,
};
