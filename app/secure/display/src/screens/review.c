// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/header.h"
#include "components/softkeys.h"
#include "bitcoin/bitcoin_core.h"
#include "shared/bitcoin_service_defs.h"
#include "shared/tx_records.h"
#include "core/text.h"
#include "files/files.h"
#include <stdbool.h>
#include <string.h>

// The screen opens when the tx waits for the user, so there is always a tx_id.
// Each page reads the tx_id and its rows in the same tick, and no IPC message can come in between.
// If the tx_id is not the one that the review opened with, we drop the tx.
// Approve passes that tx_id back, so a press only approves the tx on the screen.
// If NS has swapped it in the meantime, the approval fails and drops the session.

// One total row, one row per output, one fee row.
// tx_session_get_summary() returns nothing else,
// and tx_session_confirm() refuses a tx if its external outputs don't all fit in `shown`.
#define SUMMARY_MAX_LINES (BITCOIN_TX_MAX_SHOWN_OUTPUTS + 2)

// The total page has four slots: Send, Fee, the lock line and the prompt.
// An output page has three: what it is, the amount and the address.
#define BODY_SLOTS 4
#define BODY_X 12
#define BODY_Y 42
#define BODY_WIDTH 216
#define BODY_GAP 6
#define TEXT_MAX 40

// Nothing scrolls, so an address that doesn't fit would be cut off.
// A P2WSH or P2TR address has 62 characters, and only fits in the address slot at 16 px.
#define ADDRESS_BIG_MAX 48

#define TX_POLL_TICKS 10

// Approve does nothing for the first second.
// If the user presses a key for the screen before, just when the tx arrives,
// that press must not approve it.
// Without an external output, the total page is the first page,
// so there this is the only protection.
#define ARM_TICKS 50

// The slots. Each page fills them again, with font and color. An empty slot takes no space.
// An address has up to 62 characters, so the slots wrap.
// The end of an address matters as much as its start, so we never cut anything.
typedef struct {
    char text[BITCOIN_ADDRESS_MAX_SIZE];
    const font_t *font;
    uint16_t color;
} slot_t;

static slot_t slots[BODY_SLOTS];

// The tx_id that the review opened with.
static uint8_t shown_tx_id[32];
static bool approved;
static int shown_ticks;

// How many summary lines the tx has, and the page on the screen.
// Nothing scrolls, so each output has its own page. The last page is the total and the fee.
static uint32_t row_count;
static uint32_t page;
static int tx_ticks;

// If this was a card sign job, go back to its screen, which shows the result.
// Otherwise go to status.
static void leave(void)
{
    bool card_job = files_job_state() != FILES_JOB_IDLE && files_job_kind() == BITCOIN_JOB_SIGN;

    display_show(card_job ? &sign_job_screen : &status_screen, NULL);
}

bool review_tx_waiting(void)
{
    uint8_t tx_id[32];

    return bitcoin_core_tx_get_tx_id(bitcoin_core_session_production(), tx_id) == PSA_SUCCESS;
}

// The slots are stacked.
// Only this screen has the amber band and the amber approve tile,
// so amber always means that a transaction waits.
static void paint(const char *counter, const char *ok)
{
    int y = BODY_Y;

    panel_clear(COL_BG);
    header_draw("Review", &font_24, COL_ACCENT, COL_ON_ACCENT);
    for (int i = 0; i < BODY_SLOTS; i++) {
        if (slots[i].text[0] == '\0') {
            continue;
        }
        y += panel_draw_text_wrapped(BODY_X, y, BODY_WIDTH, slots[i].text, slots[i].font,
                                     slots[i].color);
        y += BODY_GAP;
    }
    if (ok) {
        softkeys_set_sign("reject", counter, ok);
    } else {
        softkeys_set("reject", counter, NULL);
    }
}

static void set_slot(int i, const char *text, const font_t *font, uint16_t color)
{
    size_t len = 0;

    slots[i].text[0] = '\0';
    text_add(slots[i].text, sizeof(slots[i].text), &len, text);
    slots[i].font = font;
    slots[i].color = color;
}

// The partition logs the summary on the secure UART with the same tx_format_btc(),
// so both show the same string.
// If an amount were cut, it would be a different number, so then the page fails.
static bool set_amount(int slot, const char *prefix, uint64_t sats, const font_t *font,
                       uint16_t color)
{
    char amount[32];
    char text[TEXT_MAX] = "";
    size_t len = 0;

    if (!tx_format_btc(sats, amount, sizeof(amount))) {
        return false;
    }

    if (!text_add(text, sizeof(text), &len, prefix) ||
        !text_add(text, sizeof(text), &len, amount) ||
        !text_add(text, sizeof(text), &len, " BTC")) {
        return false;
    }

    set_slot(slot, text, font, color);
    return true;
}

static bool read_row(uint32_t line, uint8_t kind, bitcoin_tx_summary_t *out)
{
    if (bitcoin_core_tx_get_summary(bitcoin_core_session_production(), line, out) != PSA_SUCCESS) {
        return false;
    }
    return out->kind == kind;
}

// One external destination, with the whole address on one screen.
// We don't group the address and never shorten it.
static bool fill_output_page(uint32_t p)
{
    uint32_t outputs = row_count - 2;
    bitcoin_tx_summary_t row;
    char text[TEXT_MAX] = "";
    size_t len = 0;

    if (!read_row(p + 1, BITCOIN_TX_SUMMARY_KIND_OUTPUT, &row)) {
        return false;
    }

    text_add(text, sizeof(text), &len, "to ");
    text_add_u32(text, sizeof(text), &len, p + 1);
    text_add(text, sizeof(text), &len, " of ");
    text_add_u32(text, sizeof(text), &len, outputs);
    set_slot(0, text, &font_16, COL_MUTE);

    if (!set_amount(1, "", row.amount, &font_24, COL_INK)) {
        return false;
    }

    set_slot(2, row.address, strlen(row.address) <= ADDRESS_BIG_MAX ? &font_20 : &font_16, COL_INK);
    set_slot(3, "", &font_16, COL_MUTE);
    return true;
}

// The locks and RBF on one line. Empty if the tx has none.
// A locktime below 500000000 is a block height, otherwise it is a unix time.
static void add_details(char *text, size_t size, const bitcoin_tx_details_t *d)
{
    size_t len = 0;

    if (d->locktime_active) {
        text_add(text, size, &len, "after ");
        if (d->locktime < 500000000u) {
            text_add(text, size, &len, "block ");
            text_add_u32(text, size, &len, d->locktime);
        } else {
            text_add_utc_date(text, size, &len, d->locktime);
            text_add(text, size, &len, " UTC");
        }
    }
    if (d->relative_lock) {
        text_add(text, size, &len, len ? ", relative lock" : "relative lock");
    }
    if (d->rbf) {
        text_add(text, size, &len, len ? ", RBF" : "RBF");
    }
}

// The last page.
// The user checks the total that leaves the wallet before the press,
// so it is the largest thing here. The fee is less prominent, unless it is high.
// Approve only signs from this page.
// The next key only moves forward, so this page comes after all output pages.
static bool fill_total_page(void)
{
    bitcoin_tx_summary_t total;
    bitcoin_tx_summary_t fee;
    bitcoin_tx_details_t details;
    // The longest line fits: "after block 499999999, relative lock, RBF".
    char text[64] = "";

    if (!read_row(0, BITCOIN_TX_SUMMARY_KIND_TOTAL, &total) ||
        !read_row(row_count - 1, BITCOIN_TX_SUMMARY_KIND_FEE, &fee) ||
        bitcoin_core_tx_get_details(bitcoin_core_session_production(), &details) != PSA_SUCCESS) {
        return false;
    }

    if (!set_amount(0, "Send ", total.amount, &font_24, COL_INK) ||
        !set_amount(1, "Fee ", fee.amount, &font_20, details.high_fee ? COL_ALERT : COL_MUTE)) {
        return false;
    }

    add_details(text, sizeof(text), &details);
    set_slot(2, text, &font_16, COL_MUTE);

    // The page has no room for a longer fee line.
    // So the warning is in the prompt, next to the key that signs.
    if (approved) {
        set_slot(3, "signing", &font_20, COL_MUTE);
    } else if (details.high_fee) {
        set_slot(3, "high fee, OK to sign", &font_20, COL_ALERT);
    } else {
        set_slot(3, "press OK to sign", &font_20, COL_ACCENT);
    }
    return true;
}

// Draws the tx with the numbers from tx_session.
// The signature commits to these numbers, so the screen computes nothing itself.
// The page counter is over the next key,
// so it shows how many pages there are and which key turns them.
// Returns false if this is not the tx that the review opened with.
// We read the tx_id in the same tick as the rows.
// So NS can't show the rows of another tx between two polls of review_tick().
static bool draw_page(uint32_t p)
{
    uint8_t tx_id[32];
    char text[TEXT_MAX] = "";
    size_t len = 0;
    bool total = p == row_count - 2;

    if (bitcoin_core_tx_get_tx_id(bitcoin_core_session_production(), tx_id) != PSA_SUCCESS ||
        memcmp(tx_id, shown_tx_id, sizeof(tx_id)) != 0) {
        return false;
    }
    if (!(total ? fill_total_page() : fill_output_page(p))) {
        return false;
    }

    text_add_u32(text, sizeof(text), &len, p + 1);
    text_add(text, sizeof(text), &len, "/");
    text_add_u32(text, sizeof(text), &len, row_count - 1);
    paint(text, total && !approved ? "sign" : NULL);
    return true;
}

// Counts the summary lines. Only DOES_NOT_EXIST means "that was the last row".
// On any other status we close the screen and never show a short summary.
// Otherwise the user would approve without seeing where all of the money goes.
static bool count_rows(void)
{
    bitcoin_tx_summary_t row;
    uint32_t count = 0;

    for (uint32_t i = 0; i < SUMMARY_MAX_LINES; i++) {
        psa_status_t status =
            bitcoin_core_tx_get_summary(bitcoin_core_session_production(), i, &row);

        if (status == PSA_ERROR_DOES_NOT_EXIST) {
            break;
        }
        if (status != PSA_SUCCESS) {
            return false;
        }
        count++;
    }

    // A transaction always has at least a total line and a fee line.
    if (count < 2) {
        return false;
    }

    row_count = count;
    return true;
}

static void review_enter(void *arg)
{
    (void)arg;

    tx_ticks = 0;
    shown_ticks = 0;
    page = 0;
    approved = false;

    if (bitcoin_core_tx_get_tx_id(bitcoin_core_session_production(), shown_tx_id) != PSA_SUCCESS ||
        !count_rows() || !draw_page(page)) {
        leave();
        return;
    }

    // The panel may be dimmed when a tx arrives, but the user needs to read it now.
    display_wake();
}

// This is the only way to refuse on the panel.
// The poll loop in NS then gets PSA_ERROR_BAD_STATE and reports that signing failed.
// A card job ends here as REJECTED, so that the later report from NS can't replace the reason.
static void review_del(void)
{
    bitcoin_core_tx_abort(bitcoin_core_session_production());
    files_job_reject();
    leave();
}

// If the press fails, the session was dropped or already gone.
// So nobody can sign the tx on the screen anymore.
static void review_ok(void)
{
    if (approved || page != row_count - 2 || shown_ticks < ARM_TICKS) {
        return;
    }
    if (bitcoin_core_tx_approve_user(bitcoin_core_session_production(), shown_tx_id) !=
        PSA_SUCCESS) {
        leave();
        return;
    }

    approved = true;
    if (!draw_page(page)) {
        leave();
    }
}

// Goes to the next page, and from the last page back to the first.
// So the user can reach every output with one key.
// If a page fails before the approval, we drop the tx like a reject does.
// After the approval we only leave, because NS signs and then aborts the session.
static void review_next(void)
{
    page = (page + 1) % (row_count - 1);
    if (draw_page(page)) {
        return;
    }
    if (approved) {
        leave();
    } else {
        review_del();
    }
}

// NS sends one tx per review. If the tx_id changes while the review is open, NS has swapped the tx.
// If it is gone before the approval, a swap has started (a new BEGIN).
// We must not just show the new tx, or the user might page through it and sign it.
// So we drop it like a reject does, and a card job ends as rejected.
// After the approval, NS signs and then aborts the session, and we only leave the screen.
static void review_tick(void)
{
    uint8_t tx_id[32];

    if (shown_ticks < ARM_TICKS) {
        shown_ticks++;
    }
    if (++tx_ticks < TX_POLL_TICKS) {
        return;
    }
    tx_ticks = 0;

    if (bitcoin_core_tx_get_tx_id(bitcoin_core_session_production(), tx_id) != PSA_SUCCESS) {
        if (approved) {
            leave();
        } else {
            review_del();
        }
    } else if (memcmp(tx_id, shown_tx_id, sizeof(tx_id)) != 0) {
        review_del();
    }
}

const display_screen_ops_t review_screen = {
    .enter = review_enter,
    .on_del = review_del,
    .on_next = review_next,
    .on_ok = review_ok,
    .tick = review_tick,
};
