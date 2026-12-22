// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display/display.h"
#include "core/config.h"
#include "core/display_priv.h"
#include "bitcoin/bitcoin_core.h"
#include "drivers/input.h"
#include "drivers/panel.h"
#include "drivers/tick.h"
#include "tfm_log.h"
#include <stdbool.h>
#include <stddef.h>
#include <zephyr/devicetree.h>

// The screen coordinator.
// It switches screens, sends the keys to them, dims the light and locks the wallet.
// The screens call bitcoin_core_* directly.

// 5 min without a key press.
// Only keys count, because we can't trust NS to tell us that a user is there.
#define LOCK_TICKS (5 * 60 * 1000 / TICK_MS)
// Backlight percent, from the board devicetree (sigu-backlight-*).
#define LIGHT_ON DT_PROP(DT_PATH(zephyr_user), sigu_backlight_on)
#define LIGHT_DIM DT_PROP(DT_PATH(zephyr_user), sigu_backlight_dim)

_Static_assert(LIGHT_ON >= 1 && LIGHT_ON <= 100, "sigu-backlight-on must be 1 to 100");
_Static_assert(LIGHT_DIM <= LIGHT_ON, "sigu-backlight-dim must be 0 to sigu-backlight-on");
// Seconds without a key press.
#define DIM_AFTER 10
#define DIM_TICKS (DIM_AFTER * 1000 / TICK_MS)

static const display_screen_ops_t *cur;
static const display_screen_ops_t *pending;
static void *pending_arg;
static int idle;
// The screen keeps the light on until the next switch.
static bool stay_lit;
static int lock_idle;
// The periods and the keys that came while the panel was busy with a frame.
static uint32_t owed;
static uint32_t owed_keys;
// The record as it is in ITS.
static config_t saved;

void display_wake(void)
{
    idle = 0;
    panel_backlight(LIGHT_ON);
}

void display_stay_lit(void)
{
    stay_lit = true;
    display_wake();
}

void display_show(const display_screen_ops_t *ops, void *arg)
{
    pending = ops;
    pending_arg = arg;
}

// A screen may ask for a switch in its own enter(), so repeat this until there is no switch left.
// Each pass clears what the last one drew.
static void apply_switch(void)
{
    while (pending) {
        const display_screen_ops_t *next = pending;
        void *arg = pending_arg;

        pending = NULL;
        if (cur && cur->exit) {
            cur->exit();
        }
        panel_clear(COL_BG);
        stay_lit = false;

        cur = next;
        if (cur->enter) {
            cur->enter(arg);
        }
    }
}

// Two keys can come in one tick.
// If the first one asked for a switch, the old screen must not get the second one.
static void route(void (*handler)(void))
{
    if (handler && !pending) {
        handler();
    }
}

static void route_keys(uint32_t keys)
{
    if (keys & INPUT_DEL) {
        route(cur->on_del);
    }
    if (keys & INPUT_NEXT) {
        route(cur->on_next);
    }
    if (keys & INPUT_OK) {
        route(cur->on_ok);
    }
}

// Adds `n` ticks without a key to `count`, up to `limit`.
// Returns true once, on the tick after the limit. `n` is the time since the last tick.
// NS can keep this thread busy with IPC calls,
// so we must count real time and not how many ticks ran.
static bool idle_for(int *count, bool any, int n, int limit)
{
    if (any) {
        *count = 0;
    } else if (*count < limit) {
        *count = *count + n < limit ? *count + n : limit;
    } else if (*count == limit) {
        (*count)++;
        return true;
    }
    return false;
}

// The switch calls exit() of the old screen, so it also wipes a half-typed PIN, seed or passphrase.
void display_lock(void)
{
    bitcoin_core_close(bitcoin_core_session_production()); // BAD_STATE means that nothing was open
    display_show(&status_screen, NULL);
}

const config_t *display_config(void)
{
    return &saved;
}

static bool same(const config_t *a, const config_t *b)
{
    return a->theme == b->theme;
}

void display_config_save(const config_t *c)
{
    if (same(c, &saved)) {
        return;
    }
    if (!config_write(c)) {
        ERROR("cannot write the panel config\n");
        return;
    }
    saved = *c;
}

// If anything is wrong with the record, we use the defaults for all of it.
// This must never stop the boot. theme_set() changes nothing if it fails,
// so the default theme stays.
static void load_config(void)
{
    config_t defaults = {.theme = theme_get()};

    if (!config_read(&saved) || !theme_set(saved.theme)) {
        saved = defaults;
    }
}

// Read the config before the first frame, so that the light comes on with the stored theme.
void display_init(void)
{
    panel_init();
    input_init();
    load_config();

    display_show(&status_screen, NULL);
    apply_switch();
    panel_flush();
    panel_flush_wait();
    display_wake();

    tick_start(TICK_MS);
}

void display_tick(void)
{
    owed += tick_ack();
    owed_keys |= input_poll();
    // A frame goes to the panel band by band while NS runs,
    // and no screen draws until all of it is there.
    // The keys and the idle time wait for the next tick after that.
    // So a key always goes to the screen that the user sees.
    if (panel_busy()) {
        return;
    }

    uint32_t passed = owed;
    uint32_t keys = owed_keys;
    int n = passed < LOCK_TICKS ? (int)passed : LOCK_TICKS;

    owed = 0;
    owed_keys = 0;

    if (keys) {
        route_keys(keys);
        apply_switch();
        display_wake();
    }
    // The lock timer still runs if a screen keeps the light on.
    if (idle_for(&idle, keys != 0 || stay_lit, n, DIM_TICKS)) {
        panel_backlight(LIGHT_DIM);
    }
    if (idle_for(&lock_idle, keys != 0, n, LOCK_TICKS)) {
        display_lock();
        apply_switch();
    }

    if (cur->tick) {
        cur->tick();
        apply_switch();
    }

    panel_flush();
}

void display_band(void)
{
    panel_flush_step();
}
