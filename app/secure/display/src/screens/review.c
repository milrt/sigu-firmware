// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/header.h"
#include "components/label.h"
#include "components/softkeys.h"
#include "bitcoin/bitcoin_core.h"
#include "shared/bitcoin_service_defs.h"
#include "shared/tx_records.h"
#include "core/text.h"
#include "files/files.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

// The review screen opens when the tx waits for the user, so there is always a tx_id.
// Each draw reads the tx_id and its rows in the same tick, and no IPC message can come in between.
// If the tx_id is not the one that the review opened with, we drop the tx.
// Approve passes that tx_id back, so a press only approves the tx on the screen.
// If NS has swapped it in the meantime, the approval fails and drops the session.

// One total row, one row per output, one fee row.
// tx_session_get_summary() returns nothing else,
// and tx_session_confirm() refuses a tx if its external outputs don't all fit in `shown`.
#define SUMMARY_MAX_LINES (BITCOIN_TX_MAX_SHOWN_OUTPUTS + 2)

// The review is one long receipt: a block per output, the total that is sent, the fee,
// and the line that signs. The next key moves the focus down by one block.
// The view follows by whole blocks, so no block is ever cut.
// If a block is taller than the view, we can't show it and drop the tx.
#define VIEW_Y (HEADER_H + 4)
#define VIEW_B (PANEL_H - SOFTKEYS_HEIGHT - 2)
#define VIEW_H (VIEW_B - VIEW_Y)
#define BODY_X 12
#define BODY_WIDTH 216
#define PAD_TOP 4
#define PAD_BOTTOM 10
#define LINE_GAP 4
// The ink-colored edge on the left of the selected block.
#define EDGE_W 4
#define END_H 50
#define END_PAD 6
#define TRACK_W 2
#define TRACK_X (PANEL_W - 2 * TRACK_W)
#define TEXT_MAX 40
#define UNIT "BTC"
#define UNIT_GAP 5
// The locks and RBF, one per line.
#define DETAILS_MAX 3

// In mono fonts, a line holds 19 characters at 18 px and 21 at 16 px.
// A P2WSH or P2TR address has 62 characters, and only fits in 3 lines at 16 px.
#define ADDRESS_BIG_MAX 48

#define TX_POLL_TICKS 10

// Approve does nothing for the first second.
// If the user presses a key for the screen before, just when the tx arrives,
// that press must not approve it.
// Without an external output, the last line is only two presses away,
// so there this is the main protection.
#define ARM_TICKS 50

enum block_kind {
    BLOCK_OUTPUT,
    BLOCK_SEND,
    BLOCK_FEE,
    BLOCK_END,
};

typedef struct {
    uint8_t kind;
    uint32_t row;
    int top;
    int h;
} block_t;

// The tx_id that the review opened with.
static uint8_t shown_tx_id[32];
static bool approved;
static int shown_ticks;
static uint32_t row_count;
static int tx_ticks;

// The selected block. The last one is the line that signs, and OK only signs there.
static uint32_t focus;

// Everything that one draw reads, all in the same tick as the tx_id.
static bitcoin_tx_summary_t rows[SUMMARY_MAX_LINES];
static char amounts[SUMMARY_MAX_LINES][TEXT_MAX];
static bool high_fee;
static bool fee_claimed;
static char details[DETAILS_MAX][32];
static uint32_t details_count;
static char share[32];
static block_t blocks[SUMMARY_MAX_LINES + 1];
static uint32_t blocks_count;

// If this was a sign job, go back to its screen, which shows the result. Otherwise go to status.
static void leave(void)
{
    bool sign_job = files_job_state() != FILES_JOB_IDLE && files_job_is_sign();

    display_show(sign_job ? &sign_job_screen : &status_screen, NULL);
}

bool review_tx_waiting(void)
{
    uint8_t tx_id[32];

    return bitcoin_core_tx_get_tx_id(bitcoin_core_session_production(), tx_id) == PSA_SUCCESS;
}

static uint32_t end_block(void)
{
    return blocks_count - 1;
}

// If an amount doesn't fit, we use a smaller font, so it is never cut.
static const font_t *const amount_fonts[] = {&font_mono_28, &font_mono_18, &font_mono_16};

#define AMOUNT_FONTS (sizeof(amount_fonts) / sizeof(amount_fonts[0]))

// Text in the fonts `on` and `f` should share a baseline. Returns the y for `f` if `on` is at `y`.
static int same_baseline(int y, const font_t *on, const font_t *f)
{
    return y + (on->line_height - on->base_line) - (f->line_height - f->base_line);
}

static int amount_width(const char *text, const font_t *f)
{
    return panel_text_width(text, f) + UNIT_GAP + panel_text_width(UNIT, &font_16);
}

// Returns the largest font, beginning with `start`, in which the text fits.
// The smallest one fits the longest possible amount, "21000000.00000000".
static const font_t *amount_font(const char *text, const font_t *start)
{
    size_t i = 0;

    while (i < AMOUNT_FONTS && amount_fonts[i] != start) {
        i++;
    }
    for (; i < AMOUNT_FONTS; i++) {
        if (amount_width(text, amount_fonts[i]) <= BODY_WIDTH) {
            return amount_fonts[i];
        }
    }
    return amount_fonts[AMOUNT_FONTS - 1];
}

// The zeros before the first significant digit are muted, so the value is easier to see.
// Both parts come from the one string of tx_format_btc(), drawn side by side in a mono font.
// An amount that is all zeros is completely in `color`.
static void draw_amount(int x, int y, const char *text, const font_t *f, uint16_t color)
{
    char zeros[TEXT_MAX];
    size_t n = strspn(text, "0.");

    if (text[n] == '\0' || n >= sizeof(zeros)) {
        n = 0;
    }
    memcpy(zeros, text, n);
    zeros[n] = '\0';
    if (n) {
        panel_draw_text(x, y, zeros, f, COL_MUTE);
        x += panel_text_width(zeros, f);
    }
    panel_draw_text(x, y, text + n, f, color);
    x += panel_text_width(text + n, f);
    panel_draw_text(x + UNIT_GAP, same_baseline(y, f, &font_16), UNIT, &font_16, COL_MUTE);
}

// We always show the whole address, without groups.
// Each line has a fixed number of mono characters, so we know the height before we draw it.
static const font_t *address_font(const char *address)
{
    return strlen(address) <= ADDRESS_BIG_MAX ? &font_mono_18 : &font_mono_16;
}

static size_t address_per_line(const font_t *f)
{
    size_t per = (size_t)(BODY_WIDTH / panel_text_width("0", f));

    return per ? per : 1;
}

static int address_height(const char *address)
{
    const font_t *f = address_font(address);
    size_t per = address_per_line(f);

    return (int)((strlen(address) + per - 1) / per) * f->line_height;
}

static void draw_address(int y, const char *address)
{
    const font_t *f = address_font(address);
    size_t per = address_per_line(f);
    size_t n = strlen(address);
    char line[BITCOIN_ADDRESS_MAX_SIZE];

    for (size_t i = 0; i < n; i += per) {
        size_t k = n - i < per ? n - i : per;

        memcpy(line, address + i, k);
        line[k] = '\0';
        panel_draw_text(BODY_X, y, line, f, COL_INK);
        y += f->line_height;
    }
}

static bool read_row(uint32_t line, uint8_t kind, bitcoin_tx_summary_t *out)
{
    if (bitcoin_core_tx_get_summary(bitcoin_core_session_production(), line, out) != PSA_SUCCESS) {
        return false;
    }
    return out->kind == kind;
}

// The locks and RBF, if the tx has any.
// A locktime below 500000000 is a block height, otherwise it is a unix time.
static void set_details(const bitcoin_tx_details_t *d)
{
    size_t len = 0;

    details_count = 0;
    if (d->locktime_active) {
        details[0][0] = '\0';
        text_add(details[0], sizeof(details[0]), &len, "after ");
        if (d->locktime < 500000000u) {
            text_add(details[0], sizeof(details[0]), &len, "block ");
            text_add_u32(details[0], sizeof(details[0]), &len, d->locktime);
        } else {
            text_add_utc_date(details[0], sizeof(details[0]), &len, d->locktime);
            text_add(details[0], sizeof(details[0]), &len, " UTC");
        }
        details_count++;
    }
    if (d->relative_lock) {
        len = 0;
        details[details_count][0] = '\0';
        text_add(details[details_count], sizeof(details[0]), &len, "relative lock");
        details_count++;
    }
    if (d->rbf) {
        len = 0;
        details[details_count][0] = '\0';
        text_add(details[details_count], sizeof(details[0]), &len, "RBF");
        details_count++;
    }
}

// "1.7 % of what you send".
// This is the only number that the screen computes itself, from two that it shows.
// The signature commits to the amounts, not to this line.
// We round up, so the share is never shown too low.
// Fee and send are at most TX_MAX_MONEY, so fee * 1000 fits in a u64.
// Empty if the tx sends nothing.
static void set_share(uint64_t fee, uint64_t send)
{
    size_t len = 0;
    uint64_t permille;

    share[0] = '\0';
    if (send == 0) {
        return;
    }
    permille = (fee * 1000u + send - 1) / send;
    if (permille > UINT32_MAX) {
        permille = UINT32_MAX;
    }
    text_add_u32(share, sizeof(share), &len, (uint32_t)(permille / 10));
    text_add(share, sizeof(share), &len, ".");
    text_add_u32(share, sizeof(share), &len, (uint32_t)(permille % 10));
    text_add(share, sizeof(share), &len, " % of what you send");
}

// Reads every row and the details. The signature commits to these numbers.
// The partition logs the summary on the secure UART with the same tx_format_btc(),
// so both show the same string.
// If an amount were cut, it would be a different number, so then the read fails.
static bool read_tx(void)
{
    bitcoin_tx_details_t d;

    for (uint32_t i = 0; i < row_count; i++) {
        uint8_t kind = i == 0               ? BITCOIN_TX_SUMMARY_KIND_TOTAL
                       : i == row_count - 1 ? BITCOIN_TX_SUMMARY_KIND_FEE
                                            : BITCOIN_TX_SUMMARY_KIND_OUTPUT;

        if (!read_row(i, kind, &rows[i]) ||
            !tx_format_btc(rows[i].amount, amounts[i], sizeof(amounts[i]))) {
            return false;
        }
    }
    if (bitcoin_core_tx_get_details(bitcoin_core_session_production(), &d) != PSA_SUCCESS) {
        return false;
    }
    high_fee = d.high_fee;
    fee_claimed = d.fee_claimed;
    set_details(&d);
    set_share(rows[row_count - 1].amount, rows[0].amount);
    return true;
}

static int block_height(const block_t *b)
{
    switch (b->kind) {
    case BLOCK_OUTPUT:
        return PAD_TOP + font_16.line_height +
               amount_font(amounts[b->row], &font_mono_28)->line_height + LINE_GAP +
               address_height(rows[b->row].address) + PAD_BOTTOM;
    case BLOCK_SEND:
        return PAD_TOP + font_16.line_height +
               amount_font(amounts[b->row], &font_mono_28)->line_height + PAD_BOTTOM;
    case BLOCK_FEE:
        return PAD_TOP + font_16.line_height +
               amount_font(amounts[b->row], &font_mono_18)->line_height +
               (share[0] ? font_16.line_height : 0) + (int)details_count * font_16.line_height +
               PAD_BOTTOM;
    default:
        return END_H;
    }
}

static void add_block(uint8_t kind, uint32_t row, int *y)
{
    block_t *b = &blocks[blocks_count++];

    b->kind = kind;
    b->row = row;
    b->top = *y;
    b->h = block_height(b);
    *y += b->h;
}

// Calculates the layout: every output, the total that is sent, the fee, the last line.
// Returns false if a block doesn't fit in the view.
static bool layout(int *total)
{
    int y = 0;

    blocks_count = 0;
    for (uint32_t i = 1; i < row_count - 1; i++) {
        add_block(BLOCK_OUTPUT, i, &y);
    }
    add_block(BLOCK_SEND, 0, &y);
    add_block(BLOCK_FEE, row_count - 1, &y);
    add_block(BLOCK_END, 0, &y);
    for (uint32_t i = 0; i < blocks_count; i++) {
        if (blocks[i].h > VIEW_H) {
            return false;
        }
    }
    *total = y;
    return true;
}

// The view starts at the selected block, or as far down as it can go.
// It always starts at the edge of a block.
static int view_offset(int total)
{
    const block_t *cur = &blocks[focus];
    int off = total > VIEW_H ? total - VIEW_H : 0;

    if (cur->top < off) {
        off = cur->top;
    }
    for (uint32_t i = 0; i < blocks_count; i++) {
        if (blocks[i].top < off && off < blocks[i].top + blocks[i].h) {
            off = blocks[i].top + blocks[i].h;
        }
    }
    return off;
}

static void draw_caption(int y, const char *text, uint16_t color)
{
    panel_draw_text(BODY_X, y + PAD_TOP, text, &font_16, color);
}

static void draw_output(int y, uint32_t row)
{
    const font_t *f = amount_font(amounts[row], &font_mono_28);
    char text[TEXT_MAX] = "";
    size_t len = 0;

    text_add(text, sizeof(text), &len, "to ");
    text_add_u32(text, sizeof(text), &len, row);
    text_add(text, sizeof(text), &len, " of ");
    text_add_u32(text, sizeof(text), &len, row_count - 2);
    draw_caption(y, text, COL_MUTE);
    y += PAD_TOP + font_16.line_height;
    draw_amount(BODY_X, y, amounts[row], f, COL_INK);
    draw_address(y + f->line_height + LINE_GAP, rows[row].address);
}

// The fee is less prominent than the amounts, unless it is high.
static void draw_fee(int y, uint32_t row)
{
    const font_t *f = amount_font(amounts[row], &font_mono_18);
    uint16_t color = high_fee ? COL_ALERT : COL_INK;

    draw_caption(y, fee_claimed ? "Fee not verified" : "Fee", COL_MUTE);
    y += PAD_TOP + font_16.line_height;
    draw_amount(BODY_X, y, amounts[row], f, color);
    y += f->line_height;
    if (share[0]) {
        panel_draw_text(BODY_X, y, share, &font_16, high_fee ? COL_ALERT : COL_MUTE);
        y += font_16.line_height;
    }
    for (uint32_t i = 0; i < details_count; i++) {
        panel_draw_text(BODY_X, y, details[i], &font_16, COL_MUTE);
        y += font_16.line_height;
    }
}

// The line that signs. It only turns amber, like the sign key, when it is selected.
// So the user has gone through every block above it first. A high fee turns it red.
static void draw_end(int y, bool on)
{
    int w = TRACK_X - 4;
    uint16_t fill = COL_SURFACE;
    uint16_t fg = COL_MUTE;
    const char *text = "sign";

    if (approved) {
        text = "signing";
    } else if (on) {
        fill = high_fee ? COL_ALERT : COL_ACCENT;
        fg = high_fee ? COL_BG : COL_ON_ACCENT;
        text = high_fee ? "high fee, ready" : "all read, ready";
    }
    panel_fill_rect(0, y + END_PAD, w, END_H - END_PAD, fill);
    label_draw_centered_in(text, &font_20, fg, 0, w,
                           y + END_PAD + (END_H - END_PAD - font_20.line_height) / 2);
}

static void draw_block(const block_t *b, int y, bool on)
{
    if (on && b->kind != BLOCK_END) {
        panel_fill_rect(0, y, EDGE_W, b->h, COL_INK);
    }
    switch (b->kind) {
    case BLOCK_OUTPUT:
        draw_output(y, b->row);
        break;
    case BLOCK_SEND:
        draw_caption(y, "Send", COL_MUTE);
        draw_amount(BODY_X, y + PAD_TOP + font_16.line_height, amounts[b->row],
                    amount_font(amounts[b->row], &font_mono_28), COL_INK);
        break;
    case BLOCK_FEE:
        draw_fee(y, b->row);
        break;
    default:
        draw_end(y, on);
        break;
    }
}

// The track shows how much of the receipt is above and below the view.
static void draw_track(int off, int total)
{
    int thumb = VIEW_H * VIEW_H / total;

    panel_fill_rect(TRACK_X, VIEW_Y, TRACK_W, VIEW_H, COL_SURFACE);
    panel_fill_rect(TRACK_X, VIEW_Y + (VIEW_H - thumb) * off / (total - VIEW_H), TRACK_W, thumb,
                    COL_MUTE);
}

// Only this screen has the amber band and the amber sign cell,
// so amber always means that a transaction waits.
// We only draw whole blocks, so nothing needs clipping. The selected one always fits.
static void paint(int total)
{
    int off = view_offset(total);
    char where[TEXT_MAX] = "";
    size_t len = 0;
    bool end = focus == end_block();

    text_add_u32(where, sizeof(where), &len, focus + 1);
    text_add(where, sizeof(where), &len, " of ");
    text_add_u32(where, sizeof(where), &len, blocks_count);
    panel_clear(COL_BG);
    panel_fill_rect(0, 0, PANEL_W, HEADER_H, COL_ACCENT);
    panel_draw_text(BODY_X, (HEADER_H - font_16.line_height) / 2, "Review", &font_16,
                    COL_ON_ACCENT);
    panel_draw_text(PANEL_W - BODY_X - panel_text_width(where, &font_16),
                    (HEADER_H - font_16.line_height) / 2, where, &font_16, COL_ON_ACCENT);
    for (uint32_t i = 0; i < blocks_count; i++) {
        int y = VIEW_Y + blocks[i].top - off;

        if (y >= VIEW_Y && y + blocks[i].h <= VIEW_B) {
            draw_block(&blocks[i], y, i == focus);
        }
    }
    if (total > VIEW_H) {
        draw_track(off, total);
    }
    if (end && !approved) {
        softkeys_set_sign("reject", "top", "sign");
    } else {
        softkeys_set("reject", end ? "top" : "down", NULL);
    }
}

// Draws the tx with the numbers from tx_session.
// Returns false if this is not the tx that the review opened with,
// or if we can't show a row completely. We read the tx_id in the same tick as the rows.
// So NS can't show the rows of another tx between two polls of review_tick().
static bool draw_view(void)
{
    uint8_t tx_id[32];
    int total;

    if (bitcoin_core_tx_get_tx_id(bitcoin_core_session_production(), tx_id) != PSA_SUCCESS ||
        memcmp(tx_id, shown_tx_id, sizeof(tx_id)) != 0) {
        return false;
    }
    if (!read_tx() || !layout(&total) || focus >= blocks_count) {
        return false;
    }
    paint(total);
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
    focus = 0;
    approved = false;

    if (bitcoin_core_tx_get_tx_id(bitcoin_core_session_production(), shown_tx_id) != PSA_SUCCESS ||
        !count_rows() || !draw_view()) {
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
    if (approved || focus != end_block() || shown_ticks < ARM_TICKS) {
        return;
    }
    if (bitcoin_core_tx_approve_user(bitcoin_core_session_production(), shown_tx_id) !=
        PSA_SUCCESS) {
        leave();
        return;
    }

    approved = true;
    if (!draw_view()) {
        leave();
    }
}

// Moves the focus down by one block, and from the last line back to the top.
// So the user can reach every output with one key.
// If drawing fails before the approval, we drop the tx like a reject does.
// After the approval we only leave, because NS signs and then aborts the session.
static void review_next(void)
{
    focus = (focus + 1) % blocks_count;
    if (draw_view()) {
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
// We must not just show the new tx, or the user might read on and sign it.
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
