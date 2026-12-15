// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "display/display.h"
#include "core/config.h"
#include "drivers/panel.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct {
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
// The accent color means that money leaves the wallet.
// Only the review screen uses it, so that the user learns what it means.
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

// Switches to theme `i`. If the index is too high, it returns false and changes nothing.
bool theme_set(uint32_t i);

uint32_t theme_get(void);
uint32_t theme_count(void);

// The config record as it is in ITS.
// To change it, copy it and pass the copy to display_config_save().
const config_t *display_config(void);

// Writes the whole record to ITS, but only if it differs from the saved one.
// If that fails, the saved record doesn't change.
void display_config_save(const config_t *c);

// Removes the record and shows the defaults at once. Returns false if ITS fails.
bool display_config_wipe(void);

// Closes the open production wallet and shows the status screen.
void display_lock(void);

extern const display_screen_ops_t status_screen;
extern const display_screen_ops_t review_screen;
extern const display_screen_ops_t menu_screen;
extern const display_screen_ops_t temp_wallet_screen;
extern const display_screen_ops_t wallet_setup_screen;
extern const display_screen_ops_t unlock_screen;
extern const display_screen_ops_t settings_screen;
extern const display_screen_ops_t files_screen;
extern const display_screen_ops_t sign_job_screen;
extern const display_screen_ops_t firmware_screen;
extern const display_screen_ops_t export_screen;
extern const display_screen_ops_t receive_screen;
extern const display_screen_ops_t verify_screen;
extern const display_screen_ops_t reset_screen;

// True if a transaction waits for the user. Then the review screen has something to show.
bool review_tx_waiting(void);

// Opens the main menu and selects the first item.
// display_show(&menu_screen) goes back to the menu that was open.
void menu_show_main(void);
