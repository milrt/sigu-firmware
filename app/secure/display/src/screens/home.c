// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/header.h"
#include "components/softkeys.h"
#include "components/tiles.h"
#include "bitcoin/bitcoin_core.h"
#include "shared/bitcoin_service_defs.h"
#include "core/text.h"
#include "files/files.h"
#include "files/firmware.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Home has four tiles, each with its current value.
// Wallet and Device open a second set of tiles, so nothing is more than two levels down.
// The back key goes up one level.
// On Home itself it does nothing, because pressing it once too often must not lock the wallet.
// To lock, use Close in the Wallet tiles.
// Each set remembers the selected tile, so a screen goes back to the tile that opened it.
// The Device tiles also open from the status screen when no wallet is open.

// The same as on the status screen.
#define TX_POLL_TICKS 10
#define REFRESH_TICKS 50

enum set {
    SET_HOME,
    SET_WALLET,
    SET_DEVICE,
    SET_COUNT,
};

// `ok` is the label of the OK key on this tile. NULL means "open".
typedef struct {
    tile_t tile;
    void (*open)(void);
    const char *ok;
} entry_t;

static enum set set;
static uint8_t focus[SET_COUNT];
static uint8_t top[SET_COUNT];
static entry_t entries[TILES_MAX];
static uint8_t count;
static bool wallet_open;
// Nothing is stored and nothing is open, like on the status screen. False if the status call fails.
static bool no_wallet;
static char fp_text[12];
static char files_text[12];
static char version[16];
static char installs_text[12];
static int tx_ticks;
static int refresh_ticks;

static void show_set(enum set s, uint8_t f);
static bool refresh(void);

static void open_files(void)
{
    display_show(&files_screen, NULL);
}

static void open_receive(void)
{
    display_show(&receive_screen, NULL);
}

static void open_wallet(void)
{
    show_set(SET_WALLET, 0);
}

static void open_device(void)
{
    show_set(SET_DEVICE, 0);
}

static void open_export(void)
{
    display_show(&export_screen, NULL);
}

static void open_temp(void)
{
    display_show(&temp_wallet_screen, NULL);
}

// OK on the Theme tile switches to the next theme at once and saves it,
// so we need no settings screen. We write the record on each press.
// So after a power cut, the user gets the theme they saw last.
static void next_theme(void)
{
    config_t c = *display_config();

    theme_set((theme_get() + 1) % theme_count());
    c.theme = theme_get();
    display_config_save(&c);
    refresh();
}

static void open_firmware(void)
{
    display_show(&firmware_screen, NULL);
}

static void open_verify(void)
{
    display_show(&verify_screen, NULL);
}

static void open_camera(void)
{
    display_show(&camera_screen, NULL);
}

static void add(const char *label, const char *value, const font_t *font, const char *unit,
                uint8_t flags, void (*open)(void))
{
    if (count < TILES_MAX) {
        entries[count++] = (entry_t){
            .tile = {.label = label, .value = value, .font = font, .unit = unit, .flags = flags},
            .open = open,
            .ok = NULL,
        };
    }
}

// "73c5 da0a", as on the status screen and the receive screen.
static void load_wallet(void)
{
    wallet_session_t *w = bitcoin_core_session_production();
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;
    uint8_t fp[BITCOIN_FINGERPRINT_SIZE];
    size_t len = 0;

    if (bitcoin_core_status(w, &state, &attempts) != PSA_SUCCESS) {
        state = UINT32_MAX;
    }
    wallet_open = state == BITCOIN_STATUS_OPEN;
    no_wallet = state == BITCOIN_STATUS_NONE;
    fp_text[0] = '\0';
    if (!wallet_open || bitcoin_core_get_fingerprint(w, fp) != PSA_SUCCESS) {
        text_add(fp_text, sizeof(fp_text), &len, "????");
        return;
    }
    text_add_hex(fp_text, sizeof(fp_text), &len, fp, 2);
    text_add(fp_text, sizeof(fp_text), &len, " ");
    text_add_hex(fp_text, sizeof(fp_text), &len, fp + 2, 2);
}

// The card as NS last reported it. The count and the names are NS claims.
static void add_sign(void)
{
    uint32_t card = files_card();
    uint32_t n = files_count();
    size_t len = 0;

    if (card != BITCOIN_CARD_MOUNTED) {
        add("Sign", card == BITCOIN_CARD_NONE ? "no card" : "card error", NULL, NULL,
            card == BITCOIN_CARD_NONE ? 0 : TILE_ALERT, open_files);
        return;
    }
    files_text[0] = '\0';
    text_add_u32(files_text, sizeof(files_text), &len, n);
    add("Sign", files_text, &font_mono_28, n == 1 ? "file" : "files", n ? TILE_WAITING : 0,
        open_files);
}

// The app version from the header in slot0. It can only change with a reset.
static void load_version(void)
{
    fw_image_t img;
    size_t len = 0;

    if (version[0]) {
        return;
    }
    if (firmware_now_header(&img)) {
        text_add_u32(version, sizeof(version), &len, img.major);
        text_add(version, sizeof(version), &len, ".");
        text_add_u32(version, sizeof(version), &len, img.minor);
        text_add(version, sizeof(version), &len, ".");
        text_add_u32(version, sizeof(version), &len, img.revision);
    } else {
        text_add(version, sizeof(version), &len, "?");
    }
}

// News about an install.
// It is either a failed install, taken from the install record on the first boot after it,
// or a new app that waits for its confirmation, as NS reads it from the MCUboot trailers.
static const char *fw_news(bool *alert)
{
    *alert = firmware_install_failed();
    if (*alert) {
        return "install failed";
    }
    if (files_fw_status() == BITCOIN_FW_CONFIRMING) {
        return "confirming";
    }
    return NULL;
}

// The status screen shows the same tile.
tile_t home_device_tile(void)
{
    bool alert;
    const char *news = fw_news(&alert);

    load_version();
    if (news) {
        return (tile_t){.label = "Device", .value = news, .flags = alert ? TILE_ALERT : 0};
    }
    return (tile_t){.label = "Device", .value = version, .font = &font_mono_18};
}

static void add_device(void)
{
    if (count < TILES_MAX) {
        entries[count++] = (entry_t){.tile = home_device_tile(), .open = open_device, .ok = NULL};
    }
}

// The install files on the card, as NS reports them. The Device tile shows the version.
static void add_firmware(void)
{
    uint32_t n = files_install_count();
    size_t len = 0;

    if (n == 0) {
        add("Firmware", "no files", NULL, NULL, 0, open_firmware);
        return;
    }
    installs_text[0] = '\0';
    text_add_u32(installs_text, sizeof(installs_text), &len, n);
    add("Firmware", installs_text, &font_mono_28, n == 1 ? "file" : "files", 0, open_firmware);
}

// Shows which wallet is open.
// A typo in the passphrase opens another wallet,
// so the user must be able to see it in this tile and in the fingerprint in the header.
static void add_wallet(void)
{
    wallet_session_t *w = bitcoin_core_session_production();

    add(bitcoin_core_is_temporary(w) ? "Temp wallet" : "Wallet",
        bitcoin_core_has_passphrase(w) ? "with phrase" : "no phrase", NULL, NULL, 0, open_wallet);
}

static void build(void)
{
    count = 0;
    load_wallet();
    load_version();
    switch (set) {
    case SET_HOME:
        add_sign();
        add("Receive", "address", NULL, NULL, 0, open_receive);
        add_wallet();
        add_device();
        break;
    case SET_WALLET:
        add("Export", "card, QR", NULL, NULL, 0, open_export);
        add("Temp wallet", "not stored", NULL, NULL, 0, open_temp);
        add("Close", "locks now", NULL, NULL, 0, display_lock);
        break;
    case SET_DEVICE:
        add("Theme", theme_name(theme_get()), NULL, NULL, 0, next_theme);
        entries[count - 1].ok = "change";
        add_firmware();
        add("Verify", "check device", NULL, NULL, 0, open_verify);
        add("Camera", "viewfinder", NULL, NULL, 0, open_camera);
        // If we can't read the record, keep the tile,
        // because the user needs it to remove the record.
        if (!no_wallet) {
            add("Wipe wallet", "with PIN", NULL, NULL, TILE_ALERT, reset_show_wallet);
        }
        break;
    case SET_COUNT:
        break;
    }
    if (focus[set] >= count) {
        focus[set] = 0;
    }
}

// News about an install replaces the note on home and status, so the user can't miss it.
// The Device tile shows it too.
void home_draw_header(const char *title, const char *note, uint16_t color)
{
    bool alert;
    const char *news = fw_news(&alert);

    if (news) {
        header_draw_note(title, news, alert ? COL_ALERT : COL_MUTE);
    } else if (note) {
        header_draw_note(title, note, color);
    } else {
        header_draw(title);
    }
}

// The name of the place on the left, the fingerprint of the open wallet on the right.
// The Sign tile shows the card.
static void draw_header(void)
{
    static const char *const titles[SET_COUNT] = {"sigu", "Wallet", "Device"};

    home_draw_header(titles[set], wallet_open ? fp_text : NULL, COL_MUTE);
}

static void draw(void)
{
    tile_t tiles[TILES_MAX];
    const char *ok = entries[focus[set]].ok;

    for (uint8_t i = 0; i < count; i++) {
        tiles[i] = entries[i].tile;
    }
    panel_clear(COL_BG);
    draw_header();
    tiles_draw(tiles, count, focus[set], &top[set]);
    softkeys_set(set == SET_HOME ? NULL : "back", "next", ok ? ok : "open");
}

// The Home and Wallet tiles need an open wallet. Without one, the status screen shows why.
static bool refresh(void)
{
    build();
    if (set != SET_DEVICE && !wallet_open) {
        display_show(&status_screen, NULL);
        return false;
    }
    draw();
    return true;
}

static void show_set(enum set s, uint8_t f)
{
    set = s;
    focus[s] = f;
    top[s] = 0;
    refresh();
}

void home_show_main(void)
{
    set = SET_HOME;
    focus[SET_HOME] = 0;
    top[SET_HOME] = 0;
    display_show(&home_screen, NULL);
}

void home_reset(void)
{
    set = SET_HOME;
}

void home_show_device(void)
{
    set = SET_DEVICE;
    focus[SET_DEVICE] = 0;
    top[SET_DEVICE] = 0;
    display_show(&home_screen, NULL);
}

static void home_enter(void *arg)
{
    (void)arg;

    tx_ticks = 0;
    refresh_ticks = 0;
    refresh();
}

static void home_del(void)
{
    switch (set) {
    case SET_HOME:
        break;
    case SET_WALLET:
        show_set(SET_HOME, 2);
        break;
    default:
        if (wallet_open) {
            show_set(SET_HOME, 3);
        } else {
            display_show(&status_screen, NULL);
        }
        break;
    }
}

static void home_next(void)
{
    focus[set] = (focus[set] + 1) % count;
    draw();
}

static void home_ok(void)
{
    entries[focus[set]].open();
}

// While a wallet is open, the panel usually shows home.
// So if a tx waits, we open the review from here.
static void home_tick(void)
{
    if (++tx_ticks >= TX_POLL_TICKS) {
        tx_ticks = 0;
        if (review_tx_waiting()) {
            display_show(&review_screen, NULL);
            return;
        }
    }
    if (++refresh_ticks >= REFRESH_TICKS) {
        refresh_ticks = 0;
        refresh();
    }
}

const display_screen_ops_t home_screen = {
    .enter = home_enter,
    .on_del = home_del,
    .on_next = home_next,
    .on_ok = home_ok,
    .tick = home_tick,
};
