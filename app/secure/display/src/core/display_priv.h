// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "display/display.h"
#include "core/config.h"
#include "drivers/panel.h"
#include "components/tiles.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    const char *name;
    uint16_t bg, surface, select, ink, mute, good, alert, accent, on_accent;
} theme_t;

// The active palette. The COL_* macros read it, so a change shows on the next frame.
extern const theme_t *display_theme;

#define COL_BG (display_theme->bg)
#define COL_SURFACE (display_theme->surface)
#define COL_SELECT (display_theme->select)
#define COL_INK (display_theme->ink)
#define COL_MUTE (display_theme->mute)
#define COL_GOOD (display_theme->good)
#define COL_ALERT (display_theme->alert)
// The accent color means that money leaves the wallet:
// the review, and a payment that waits on the card.
// Don't use it for anything else, so that the user learns what it means.
#define COL_ACCENT (display_theme->accent)
#define COL_ON_ACCENT (display_theme->on_accent)

#define TICK_MS 20

// One screen. Every member may be NULL.
// Each draw makes a whole frame: panel_clear(), then all elements.
// The coordinator flushes once per tick.
typedef struct {
    void (*enter)(void *arg);
    void (*exit)(void);
    void (*on_del)(void);
    void (*on_next)(void);
    void (*on_ok)(void);
    void (*tick)(void);
} display_screen_ops_t;

// Switches to `ops` after the current callback has returned.
// You can call this from any screen callback.
void display_show(const display_screen_ops_t *ops, void *arg);

// Turns the backlight up and restarts the idle timer.
void display_wake(void);

// No dimming while the current screen is open, for screens you look at without pressing a key.
// Call it from enter() or later. The next screen switch ends it. The idle lock still works.
void display_stay_lit(void);

// Switches to theme `i`. If the index is too high, it returns false and changes nothing.
bool theme_set(uint32_t i);

uint32_t theme_get(void);
uint32_t theme_count(void);
// The name of theme `i` for the Theme tile, or NULL if the index is too high.
const char *theme_name(uint32_t i);

// The config record as it is in ITS.
// To change it, copy it and pass the copy to display_config_save().
const config_t *display_config(void);

// Writes the whole record to ITS, but only if it differs from the saved one.
// If that fails, the saved record doesn't change.
void display_config_save(const config_t *c);

// Closes the open production wallet and shows the status screen.
void display_lock(void);

extern const display_screen_ops_t status_screen;
extern const display_screen_ops_t review_screen;
extern const display_screen_ops_t home_screen;
extern const display_screen_ops_t temp_wallet_screen;
extern const display_screen_ops_t wallet_setup_screen;
extern const display_screen_ops_t unlock_screen;
extern const display_screen_ops_t files_screen;
extern const display_screen_ops_t sign_job_screen;
extern const display_screen_ops_t signed_qr_screen;
extern const display_screen_ops_t firmware_screen;
extern const display_screen_ops_t export_screen;
extern const display_screen_ops_t receive_screen;
extern const display_screen_ops_t verify_screen;
extern const display_screen_ops_t reset_screen;
extern const display_screen_ops_t camera_screen;

// True if a transaction waits for the user. Then the review screen has something to show.
bool review_tx_waiting(void);

// Opens the home tiles and selects the first one.
// display_show(&home_screen) goes back to the tiles that were open, with the same one selected.
void home_show_main(void);
// Opens the Device tiles and selects the first one.
// Without a wallet, the back key goes to the status screen.
void home_show_device(void);
// Resets home to its first tiles. So a screen that was opened from status also goes back there.
void home_reset(void);
// The header of home and status. `title` is the name of the place.
// `note` is on the right in `color` (the fingerprint, or nothing if NULL).
// News about an install replaces the note.
void home_draw_header(const char *title, const char *note, uint16_t color);
// The Device tile. It shows news about an install, or else the app version.
tile_t home_device_tile(void);

// Opens wallet setup: at the word count for a new wallet, or at the words for a restore.
void setup_show_new(void);
void setup_show_restore(void);

// Opens Wipe wallet at its confirm page.
void reset_show_wallet(void);
