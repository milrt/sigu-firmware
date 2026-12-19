// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/label.h"
#include "components/softkeys.h"
#include "components/tiles.h"
#include "bitcoin/bitcoin_core.h"
#include "shared/bitcoin_service_defs.h"
#include "shared/tx_records.h"
#include "core/text.h"
#include "files/files.h"
#include "files/firmware.h"
#include <string.h>

// How often we check for a tx.
// We check the status word far less often:
// it mostly changes on the panel itself, we read it again whenever we come back here,
// and it needs a PS lookup while the wallet is locked.
#define TX_POLL_TICKS 10
#define STATUS_POLL_TICKS 50

// The locked view: a box with the padlock, and under it a box for what waits on the card.
#define BOX_X 6
#define BOX_W (PANEL_W - 2 * BOX_X)
#define LOCK_Y 32
#define LOCK_H 84
#define LOCK_TEXT_X (BOX_X + 60)
#define WAIT_Y (LOCK_Y + LOCK_H + 4)
#define WAIT_H 52
#define PAD 10
#define EDGE_H 4

// Not a BITCOIN_STATUS_*. OK opens the Device tiles then.
#define STATE_UNKNOWN UINT32_MAX

#define ENTRIES_MAX 4

typedef struct {
    tile_t tile;
    void (*open)(void);
} entry_t;

static char status_word[32];
static char status_note[32];
static uint16_t note_color;
static char wait_text[16];
static entry_t entries[ENTRIES_MAX];
static uint8_t count;
static uint8_t focus;
static uint8_t top;
static int tx_ticks;
static int status_ticks;
// The state on the panel. The keys act on what the user sees, not on a newer state.
static uint32_t shown_state = STATE_UNKNOWN;

// Short words for a 240 px panel.
// Returns NULL for a value that this build doesn't know,
// so the caller shows the number and doesn't guess.
// "No wallet" and "locked" have their own layouts, and with an open wallet we go to the home tiles.
static const char *status_word_str(uint32_t s)
{
    switch (s) {
    case BITCOIN_STATUS_SETUP:
        return "setting up";
    case BITCOIN_STATUS_UNREADABLE:
        return "unreadable";
    default:
        return NULL;
    }
}

static void set_note(uint32_t state, uint32_t attempts)
{
    size_t len = 0;

    status_note[0] = '\0';
    note_color = COL_MUTE;
    if (state == BITCOIN_STATUS_UNREADABLE) {
        // This may be a wallet in a newer format. Never offer to set up a new one over it.
        text_add(status_note, sizeof(status_note), &len, "update app or reset");
        note_color = COL_ALERT;
    } else if (attempts == 1) {
        text_add(status_note, sizeof(status_note), &len, "last try, then wipe");
        note_color = COL_ALERT;
    } else if (attempts != BITCOIN_ATTEMPTS_NA && attempts < BITCOIN_PIN_TRIES) {
        // Only shown after a wrong PIN, which may have come from someone else.
        text_add_u32(status_note, sizeof(status_note), &len, attempts);
        text_add(status_note, sizeof(status_note), &len, " tries left");
    }
}

// Like on home. No wallet is open here, so there is no fingerprint.
static void draw_header(void)
{
    home_draw_header("sigu", NULL, COL_MUTE);
}

// A state without a choice: setup was interrupted, this build can't read the wallet,
// or there is an error.
static void paint_word(void)
{
    panel_clear(COL_BG);
    draw_header();
    label_draw(status_word, &font_20, COL_INK, LABEL_CENTER, 0, -14);
    label_draw(status_note, &font_16, note_color, LABEL_CENTER, 0, 16);
    softkeys_set(NULL, NULL, "device");
}

// A padlock made of rects: two posts and a bar for the shackle, then the body.
static void draw_padlock(int x, int y)
{
    panel_fill_rect(x + 4, y, 16, 3, COL_MUTE);
    panel_fill_rect(x + 4, y, 3, 14, COL_MUTE);
    panel_fill_rect(x + 17, y, 3, 14, COL_MUTE);
    panel_fill_rect(x, y + 12, 24, 20, COL_INK);
}

// Shows what waits on the card, so the user knows why to unlock.
// It is a payment, so the edge is amber. The name is an NS claim.
// If it is too long for the box, we show a count.
static void draw_waiting(void)
{
    uint32_t n = files_count();
    const char *name = files_name(0);
    size_t len = 0;

    if (files_card() != BITCOIN_CARD_MOUNTED || n == 0) {
        return;
    }
    panel_fill_rect(BOX_X, WAIT_Y, BOX_W, WAIT_H, COL_SURFACE);
    panel_fill_rect(BOX_X, WAIT_Y, BOX_W, EDGE_H, COL_ACCENT);
    if (n == 1 && name && panel_text_width(name, &font_mono_16) <= BOX_W - 2 * PAD) {
        panel_draw_text(BOX_X + PAD, WAIT_Y + 8, name, &font_mono_16, COL_INK);
        panel_draw_text(BOX_X + PAD, WAIT_Y + 28, "waits on the card", &font_16, COL_MUTE);
        return;
    }
    wait_text[0] = '\0';
    text_add_u32(wait_text, sizeof(wait_text), &len, n);
    text_add(wait_text, sizeof(wait_text), &len, n == 1 ? " file" : " files");
    panel_draw_text(BOX_X + PAD, WAIT_Y + 8, wait_text, &font_16, COL_INK);
    panel_draw_text(BOX_X + PAD, WAIT_Y + 28, n == 1 ? "waits on the card" : "wait on the card",
                    &font_16, COL_MUTE);
}

// For a stored wallet that is locked, the only choice is to unlock it.
static void paint_locked(void)
{
    panel_clear(COL_BG);
    draw_header();
    panel_fill_rect(BOX_X, LOCK_Y, BOX_W, LOCK_H, COL_SURFACE);
    draw_padlock(BOX_X + 18, LOCK_Y + 26);
    panel_draw_text(LOCK_TEXT_X, LOCK_Y + 16, "Locked", &font_20, COL_INK);
    panel_draw_text(LOCK_TEXT_X, LOCK_Y + 44, status_note[0] ? status_note : "PIN to open",
                    &font_16, status_note[0] ? note_color : COL_MUTE);
    draw_waiting();
    softkeys_set(NULL, NULL, "unlock");
}

// This goes back to home, and home comes back here if no wallet is open.
static void open_temp(void)
{
    home_reset();
    display_show(&temp_wallet_screen, NULL);
}

static void add(tile_t tile, void (*open)(void))
{
    if (count < ENTRIES_MAX) {
        entries[count++] = (entry_t){.tile = tile, .open = open};
    }
}

// The first use, on one screen. A temp wallet is never stored, so it needs no setup.
// Verify is in the Device tiles.
static void build(void)
{
    count = 0;
    add((tile_t){.label = "New wallet", .value = "create"}, setup_show_new);
    add((tile_t){.label = "Restore", .value = "from words"}, setup_show_restore);
    add((tile_t){.label = "Temp wallet", .value = "not stored"}, open_temp);
    add(home_device_tile(), home_show_device);
}

static void paint_tiles(void)
{
    tile_t tiles[ENTRIES_MAX];

    for (uint8_t i = 0; i < count; i++) {
        tiles[i] = entries[i].tile;
    }
    panel_clear(COL_BG);
    draw_header();
    tiles_draw(tiles, count, focus, &top);
    softkeys_set(NULL, "next", "open");
}

static void refresh(void)
{
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;
    uint32_t was = shown_state;

    if (bitcoin_core_status(bitcoin_core_session_production(), &state, &attempts) != PSA_SUCCESS) {
        state = STATE_UNKNOWN;
    }
    // A new state starts on its first tile.
    // For the same state, we keep the tile that the user left.
    shown_state = state;
    if (state != was) {
        focus = 0;
        top = 0;
    }
    count = 0;

    if (state == BITCOIN_STATUS_OPEN) {
        home_show_main();
        return;
    }
    if (state == BITCOIN_STATUS_NONE) {
        build();
        paint_tiles();
        return;
    }
    set_note(state, attempts);
    if (state == BITCOIN_STATUS_LOCKED) {
        paint_locked();
        return;
    }

    const char *word = state == STATE_UNKNOWN ? "error" : status_word_str(state);

    if (word) {
        strcpy(status_word, word);
    } else {
        size_t len = 0;

        status_word[0] = '\0';
        text_add(status_word, sizeof(status_word), &len, "state ");
        text_add_u32(status_word, sizeof(status_word), &len, state);
    }
    paint_word();
}

// The review opens when the tx waits for the user.
// Before confirm() there is no tx_id that the press could belong to.
static void poll_tx(void)
{
    if (review_tx_waiting()) {
        display_show(&review_screen, NULL);
    }
}

static void status_enter(void *arg)
{
    (void)arg;

    tx_ticks = 0;
    status_ticks = 0;
    refresh();
}

static void status_ok(void)
{
    if (count) {
        entries[focus].open();
    } else if (shown_state == BITCOIN_STATUS_LOCKED) {
        display_show(&unlock_screen, NULL);
    } else {
        home_show_device();
    }
}

static void status_next(void)
{
    if (count) {
        focus = (focus + 1) % count;
        paint_tiles();
    }
}

static void status_tick(void)
{
    if (++tx_ticks >= TX_POLL_TICKS) {
        tx_ticks = 0;
        poll_tx();
    }
    if (++status_ticks >= STATUS_POLL_TICKS) {
        status_ticks = 0;
        refresh();
    }
}

const display_screen_ops_t status_screen = {
    .enter = status_enter,
    .on_next = status_next,
    .on_ok = status_ok,
    .tick = status_tick,
};
