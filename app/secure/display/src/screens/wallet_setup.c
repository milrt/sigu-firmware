// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "core/display_priv.h"
#include "components/header.h"
#include "components/list.h"
#include "components/passphrase_entry.h"
#include "components/pattern.h"
#include "components/pin_entry.h"
#include "components/seed_entry.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "bitcoin/bitcoin_core.h"
#include "shared/bitcoin_service_defs.h"
#include "shared/mem_util.h"
#include "core/text.h"
#include "bip39_wordlist.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// New wallet: count -> create -> word pages -> quiz -> PIN twice -> save -> pattern -> open.
// Restore: seed entry -> recover -> PIN twice -> save -> pattern -> open.
// A new wallet record has a new pattern secret, so it never shows the pattern of the old one.
//
// The seed never leaves the partition.
// bitcoin_core_create() writes the new words directly into the buffer of this screen,
// and no call returns them later.
// The partition has only one thread, so no NS message can come in between.

#define TITLE_NEW "New wallet"
#define WORDS_MAX 24
#define PAGE_WORDS 4
#define QUIZ_N 3
#define QUIZ_CHOICES 4
// A word page: the number in a muted mono column, right-aligned at NUM_R, then the word.
#define WORD_Y 36
#define WORD_STEP 32
#define NUM_R 40
#define WORD_X 52
// Puts the number on the baseline of the word.
#define NUM_DY 7
#define HINT_X 12
#define HINT_Y 174
#define ASK_X 12
#define ASK_Y 36
#define QUIZ_Y 68

enum phase {
    PHASE_COUNT,
    PHASE_CREATING,
    PHASE_SHOW,
    PHASE_QUIZ,
    PHASE_SEED,
    PHASE_PIN,
    PHASE_PIN_AGAIN,
    PHASE_SAVING,
    PHASE_PATTERN,
    PHASE_PASS,
    PHASE_OPEN,
    PHASE_MSG,
};

static enum phase phase;
static uint8_t sel;
static const char *msg;
// A phase that shows "busy" makes its call on the next tick.
static bool pending;
// After this message we go to the status screen. If false, we go back to the word pages.
static bool msg_leaves;
// The session holds the create or recover of this screen, so exit() must drop it.
static bool started;
// Restore from words. If false, it is a new wallet. Only the titles differ.
static bool restoring;

static char mnemonic[BITCOIN_MNEMONIC_MAX_SIZE];
// A copy of the mnemonic, split into words for the pages and the quiz.
static char words_buf[BITCOIN_MNEMONIC_MAX_SIZE];
static const char *word[WORDS_MAX];
static uint8_t total;
static uint8_t page;

static uint8_t quiz_pos[QUIZ_N];
static uint8_t q;
static const char *cand[QUIZ_CHOICES];
static uint8_t right_slot;

static char pin1[PIN_ENTRY_LEN + 1];

static void wipe_all(void)
{
    mem_zeroize(mnemonic, sizeof(mnemonic));
    mem_zeroize(words_buf, sizeof(words_buf));
    mem_zeroize(word, sizeof(word));
    mem_zeroize(quiz_pos, sizeof(quiz_pos));
    mem_zeroize(cand, sizeof(cand));
    mem_zeroize(pin1, sizeof(pin1));
    right_slot = 0;
    total = 0;
    seed_entry_clear();
    pin_entry_wipe();
    pattern_view_wipe();
    passphrase_clear();
}

static uint8_t split_words(void)
{
    char *p = words_buf;
    uint8_t n = 0;

    memcpy(words_buf, mnemonic, sizeof(words_buf));
    while (*p && n < WORDS_MAX) {
        word[n++] = p;
        while (*p && *p != ' ') {
            p++;
        }
        if (*p) {
            *p++ = '\0';
        }
    }
    return n;
}

static bool rand_u16(uint16_t *v)
{
    return psa_generate_random((uint8_t *)v, sizeof(*v)) == PSA_SUCCESS;
}

static bool cand_used(uint8_t k)
{
    for (uint8_t j = 0; j < k; j++) {
        if (cand[j] == cand[k]) {
            return true;
        }
    }
    return false;
}

// Makes the choices: the right word and three other words from the list, in random order.
static bool make_question(void)
{
    const char *right = word[quiz_pos[q]];
    uint16_t r;

    if (!rand_u16(&r)) {
        return false;
    }
    right_slot = r % QUIZ_CHOICES;
    for (uint8_t k = 0; k < QUIZ_CHOICES; k++) {
        if (k == right_slot) {
            cand[k] = right;
            continue;
        }
        do {
            if (!rand_u16(&r)) {
                return false;
            }
            cand[k] = bip39_wordlist_en[r % BIP39_WORDLIST_EN_SIZE];
        } while (strcmp(cand[k], right) == 0 || cand_used(k));
    }
    sel = 0;
    return true;
}

static bool pos_used(uint8_t i)
{
    for (uint8_t j = 0; j < i; j++) {
        if (quiz_pos[j] == quiz_pos[i]) {
            return true;
        }
    }
    return false;
}

// Use new positions each time, so that after a mistake the quiz doesn't ask
// for the same words again.
static bool start_quiz(void)
{
    uint16_t r;

    for (uint8_t i = 0; i < QUIZ_N; i++) {
        do {
            if (!rand_u16(&r)) {
                return false;
            }
            quiz_pos[i] = r % total;
        } while (pos_used(i));
    }
    q = 0;
    return make_question();
}

// The words use the large mono font.
// There each letter has its own shape, so "rn" never looks like "m".
static void draw_show(void)
{
    char note[24] = "";
    size_t len = 0;
    uint8_t first = page * PAGE_WORDS;

    text_add(note, sizeof(note), &len, "words ");
    text_add_u32(note, sizeof(note), &len, first + 1);
    text_add(note, sizeof(note), &len, "-");
    text_add_u32(note, sizeof(note), &len, first + PAGE_WORDS);
    text_add(note, sizeof(note), &len, " of ");
    text_add_u32(note, sizeof(note), &len, total);
    header_draw_note(TITLE_NEW, note, COL_MUTE);

    for (uint8_t i = 0; i < PAGE_WORDS; i++) {
        char num[4] = "";
        int y = WORD_Y + i * WORD_STEP;

        len = 0;
        text_add_u32(num, sizeof(num), &len, first + i + 1);
        panel_draw_text(NUM_R - panel_text_width(num, &font_mono_18), y + NUM_DY, num,
                        &font_mono_18, COL_MUTE);
        panel_draw_text(WORD_X, y, word[first + i], &font_mono_28, COL_INK);
    }
    panel_draw_text(HINT_X, HINT_Y, "write them down in order", &font_16, COL_MUTE);
    softkeys_set(page ? "back" : "cancel", NULL, (page + 1) * PAGE_WORDS < total ? "next" : "done");
}

static void draw_quiz(void)
{
    char note[16] = "";
    char ask[24] = "";
    size_t len = 0;

    text_add(note, sizeof(note), &len, "check ");
    text_add_u32(note, sizeof(note), &len, q + 1);
    text_add(note, sizeof(note), &len, " of ");
    text_add_u32(note, sizeof(note), &len, QUIZ_N);
    header_draw_note(TITLE_NEW, note, COL_MUTE);
    len = 0;
    text_add(ask, sizeof(ask), &len, "Which is word #");
    text_add_u32(ask, sizeof(ask), &len, quiz_pos[q] + 1);
    text_add(ask, sizeof(ask), &len, "?");
    panel_draw_text(ASK_X, ASK_Y, ask, &font_20, COL_INK);
    list_draw_at(QUIZ_Y, LIST_STEP, cand, QUIZ_CHOICES, sel);
    softkeys_set("back", "next", "ok");
}

// Every message is a failure, except for a running step.
// After a wrong word we show the words again.
static void draw_msg(void)
{
    header_draw(restoring ? "Restore" : TITLE_NEW);
    state_line_draw(pending ? STATE_BUSY : STATE_ALERT, msg, STATE_Y);
    if (!pending && !msg_leaves) {
        state_line_detail("the words show again", STATE_Y + 32);
    }
    softkeys_set(NULL, NULL, pending ? NULL : "ok");
}

static void draw(void)
{
    panel_clear(COL_BG);
    switch (phase) {
    case PHASE_COUNT:
        seed_entry_count_draw(TITLE_NEW);
        break;
    case PHASE_SHOW:
        draw_show();
        break;
    case PHASE_QUIZ:
        draw_quiz();
        break;
    case PHASE_SEED:
        seed_entry_draw();
        break;
    case PHASE_PIN:
    case PHASE_PIN_AGAIN:
        pin_entry_draw();
        break;
    case PHASE_PATTERN:
        pattern_view_draw("Remember this pattern", "it shows after 4 PIN digits");
        softkeys_set(NULL, "phrase", "open");
        break;
    case PHASE_PASS:
        passphrase_entry_draw();
        break;
    case PHASE_CREATING:
    case PHASE_SAVING:
    case PHASE_OPEN:
    case PHASE_MSG:
        draw_msg();
        break;
    }
}

// exit() drops the setup and wipes the seed and the PINs.
static void leave(void)
{
    display_show(&status_screen, NULL);
}

static void show_msg(const char *text, bool leaves)
{
    phase = PHASE_MSG;
    msg = text;
    msg_leaves = leaves;
    pending = false;
    draw();
}

static void busy(enum phase p, const char *text)
{
    phase = p;
    msg = text;
    pending = true;
    draw();
}

static void start_pin(const char *note, uint16_t color)
{
    phase = PHASE_PIN;
    mem_zeroize(pin1, sizeof(pin1));
    pin_entry_start("Set PIN", note, color);
    draw();
}

static void show_words(void)
{
    phase = PHASE_SHOW;
    page = 0;
    draw();
}

static void creating_tick(void)
{
    wallet_session_t *w = bitcoin_core_session_production();
    psa_status_t status = bitcoin_core_create(w, total == 24 ? 32 : 16, mnemonic, sizeof(mnemonic));

    if (status == PSA_SUCCESS) {
        started = true;
    }
    if (status != PSA_SUCCESS || split_words() != total) {
        show_msg("create failed", true);
        return;
    }
    show_words();
}

static void restore(void)
{
    psa_status_t status =
        bitcoin_core_recover(bitcoin_core_session_production(), seed_entry_mnemonic());

    seed_entry_clear();
    if (status != PSA_SUCCESS) {
        show_msg("restore failed", true);
        return;
    }
    started = true;
    start_pin(NULL, COL_MUTE);
}

// Confirm always clears the session, so the setup is no longer ours.
static void saving_tick(void)
{
    uint8_t mac[BITCOIN_PATTERN_MAC_SIZE];
    psa_status_t status = bitcoin_core_confirm(bitcoin_core_session_production(), pin1, mac);

    started = false;
    mem_zeroize(mnemonic, sizeof(mnemonic));
    mem_zeroize(words_buf, sizeof(words_buf));
    mem_zeroize(word, sizeof(word));
    if (status == PSA_SUCCESS) {
        pattern_view_set(mac);
    }
    mem_zeroize(mac, sizeof(mac));
    if (status != PSA_SUCCESS) {
        show_msg(status == PSA_ERROR_BAD_STATE ? "setup interrupted" : "save failed", true);
        return;
    }
    phase = PHASE_PATTERN;
    draw();
}

// The wallet is saved.
// Open continues without a passphrase, and with the next key the user types one first.
// We keep the pattern until the wallet opens, because the back key in the editor returns to it.
static void pattern_ok(void)
{
    pattern_view_wipe();
    passphrase_entry_none();
    busy(PHASE_OPEN, "opening...");
}

static void pattern_next(void)
{
    phase = PHASE_PASS;
    passphrase_entry_start();
    draw();
}

static void open_tick(void)
{
    psa_status_t status =
        bitcoin_core_open(bitcoin_core_session_production(), pin1, passphrase_entered());

    mem_zeroize(pin1, sizeof(pin1));
    passphrase_clear();
    if (status != PSA_SUCCESS) {
        show_msg("saved, open failed", true);
        return;
    }
    leave();
}

static void setup_tick(void)
{
    if (!pending) {
        return;
    }
    pending = false;

    switch (phase) {
    case PHASE_CREATING:
        creating_tick();
        break;
    case PHASE_SAVING:
        saving_tick();
        break;
    case PHASE_OPEN:
        open_tick();
        break;
    default:
        break;
    }
}

static void quiz_ok(void)
{
    if (sel != right_slot) {
        show_msg("wrong word", false);
        return;
    }
    if (++q < QUIZ_N) {
        if (!make_question()) {
            show_msg("setup failed", true);
            return;
        }
        draw();
        return;
    }
    start_pin(NULL, COL_MUTE);
}

static void show_ok(void)
{
    if (++page * PAGE_WORDS < total) {
        draw();
        return;
    }
    page--;
    if (!start_quiz()) {
        show_msg("setup failed", true);
        return;
    }
    phase = PHASE_QUIZ;
    draw();
}

static void seed_step(enum seed_entry_step s)
{
    if (s == SEED_ENTRY_CANCEL) {
        leave();
        return;
    }
    if (s == SEED_ENTRY_DONE) {
        restore();
        return;
    }
    draw();
}

static void pin_step(enum pin_entry_step s)
{
    if (s == PIN_ENTRY_CANCEL) {
        leave();
        return;
    }
    if (s == PIN_ENTRY_DONE) {
        memcpy(pin1, pin_entry_pin(), sizeof(pin1));
        phase = PHASE_PIN_AGAIN;
        pin_entry_start("Repeat PIN", NULL, COL_MUTE);
    }
    draw();
}

// Both buffers have PIN_ENTRY_LEN + 1 bytes and are zero padded, so one memcmp is enough.
static void pin_again_step(enum pin_entry_step s)
{
    if (s == PIN_ENTRY_CANCEL) {
        start_pin(NULL, COL_MUTE);
        return;
    }
    if (s == PIN_ENTRY_DONE) {
        bool same = memcmp(pin1, pin_entry_pin(), sizeof(pin1)) == 0;

        pin_entry_wipe();
        if (!same) {
            start_pin("PINs differ, try again", COL_ALERT);
            return;
        }
        busy(PHASE_SAVING, "saving...");
        return;
    }
    draw();
}

// A cancel goes back to the pattern, where the user can choose "open" or "phrase".
static void pass_step(enum passphrase_entry_step s)
{
    if (s == PASSPHRASE_ENTRY_CANCEL) {
        phase = PHASE_PATTERN;
    } else if (s == PASSPHRASE_ENTRY_DONE) {
        pattern_view_wipe();
        busy(PHASE_OPEN, "opening...");
        return;
    }
    draw();
}

static void msg_ok(void)
{
    if (pending) {
        return;
    }
    if (msg_leaves) {
        leave();
    } else {
        show_words();
    }
}

static void setup_del(void)
{
    switch (phase) {
    case PHASE_COUNT:
        leave();
        break;
    case PHASE_SHOW:
        if (page == 0) {
            leave();
            return;
        }
        page--;
        draw();
        break;
    case PHASE_QUIZ:
        show_words();
        break;
    case PHASE_SEED:
        seed_step(seed_entry_del());
        break;
    case PHASE_PIN:
        pin_step(pin_entry_del());
        break;
    case PHASE_PIN_AGAIN:
        pin_again_step(pin_entry_del());
        break;
    case PHASE_PASS:
        pass_step(passphrase_entry_del());
        break;
    case PHASE_MSG:
        msg_ok();
        break;
    default:
        break;
    }
}

static void setup_next(void)
{
    switch (phase) {
    case PHASE_COUNT:
        total = 12;
        busy(PHASE_CREATING, "creating...");
        break;
    case PHASE_QUIZ:
        sel = (sel + 1) % QUIZ_CHOICES;
        draw();
        break;
    case PHASE_SEED:
        seed_step(seed_entry_next());
        break;
    case PHASE_PIN:
        pin_step(pin_entry_next());
        break;
    case PHASE_PIN_AGAIN:
        pin_again_step(pin_entry_next());
        break;
    case PHASE_PATTERN:
        pattern_next();
        break;
    case PHASE_PASS:
        pass_step(passphrase_entry_next());
        break;
    default:
        break;
    }
}

static void setup_ok(void)
{
    switch (phase) {
    case PHASE_COUNT:
        total = 24;
        busy(PHASE_CREATING, "creating...");
        break;
    case PHASE_SHOW:
        show_ok();
        break;
    case PHASE_QUIZ:
        quiz_ok();
        break;
    case PHASE_SEED:
        seed_step(seed_entry_ok());
        break;
    case PHASE_PIN:
        pin_step(pin_entry_ok());
        break;
    case PHASE_PIN_AGAIN:
        pin_again_step(pin_entry_ok());
        break;
    case PHASE_PATTERN:
        pattern_ok();
        break;
    case PHASE_PASS:
        pass_step(passphrase_entry_ok());
        break;
    case PHASE_MSG:
        msg_ok();
        break;
    default:
        break;
    }
}

// The status screen only opens this if there is no wallet.
// Check again, because the state may have changed since.
static const bool restore_words = true;
static const bool new_words = false;

void setup_show_new(void)
{
    display_show(&wallet_setup_screen, (void *)&new_words);
}

void setup_show_restore(void)
{
    display_show(&wallet_setup_screen, (void *)&restore_words);
}

// New wallet and Restore are tiles on the status screen.
// So setup starts at the word count or at the words.
static void setup_enter(void *arg)
{
    uint32_t state = BITCOIN_STATUS_NONE;
    uint32_t attempts = BITCOIN_ATTEMPTS_NA;

    wipe_all();
    started = false;
    pending = false;
    sel = 0;
    if (bitcoin_core_status(bitcoin_core_session_production(), &state, &attempts) != PSA_SUCCESS ||
        state != BITCOIN_STATUS_NONE) {
        show_msg("wallet not empty", true);
        return;
    }
    restoring = arg && *(const bool *)arg;
    if (restoring) {
        phase = PHASE_SEED;
        seed_entry_start("Restore");
    } else {
        phase = PHASE_COUNT;
    }
    draw();
}

static void setup_exit(void)
{
    if (started) {
        bitcoin_core_abort_setup(bitcoin_core_session_production());
        started = false;
    }
    wipe_all();
}

const display_screen_ops_t wallet_setup_screen = {
    .enter = setup_enter,
    .exit = setup_exit,
    .on_del = setup_del,
    .on_next = setup_next,
    .on_ok = setup_ok,
    .tick = setup_tick,
};
