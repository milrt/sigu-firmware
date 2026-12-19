// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/seed_entry.h"
#include "core/display_priv.h"
#include "components/header.h"
#include "components/softkeys.h"
#include "components/state_line.h"
#include "components/word_picker.h"
#include "shared/hash.h"
#include "shared/mem_util.h"
#include "core/text.h"
#include "bip39_wordlist.h"
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define WORDS_MAX 24
#define WORD_LEN_MAX 8
#define TEXT_X 12
#define MAIN_Y 40
#define ASK_Y 92
#define HINT_Y (ASK_Y + 30)
#define COUNT_Y 48

enum phase {
    PHASE_COUNT,
    PHASE_WORD,
    PHASE_REVIEW,
};

static const char *title;
static enum phase phase;
static uint8_t total;
static uint8_t pos;
// The user opened WORD from REVIEW. Accepting the word goes back to REVIEW at the same place.
static bool editing;
static bool bad_checksum;
static bool offer_passphrase;

static uint16_t idx[WORDS_MAX];
// The last words with a valid checksum, one bit per word. This is derived from the seed.
static uint8_t valid[BIP39_WORDLIST_EN_SIZE / 8];

static bool finished;
static char mnemonic[WORDS_MAX * (WORD_LEN_MAX + 1)];

const char *seed_entry_mnemonic(void)
{
    return finished ? mnemonic : NULL;
}

static void wipe_work(void)
{
    word_picker_wipe();
    mem_zeroize(idx, sizeof(idx));
    mem_zeroize(valid, sizeof(valid));
    pos = 0;
}

void seed_entry_clear(void)
{
    wipe_work();
    mem_zeroize(mnemonic, sizeof(mnemonic));
    finished = false;
}

// The last n/3 of the 11n bits are the checksum. They are the low bits of the last word.
// The other bits are the entropy, and SHA-256 goes over them.
// We take the last word from `last` and not from idx[]. Its low bits don't change the result.
static bool checksum_of(uint16_t last, uint8_t *cs)
{
    uint8_t bits[WORDS_MAX * 11 / 8 + 1] = {0};
    uint8_t hash[32] = {0};
    size_t ent_bytes = (size_t)total * 4 / 3;
    unsigned int cs_bits = total / 3;
    bool ok;

    for (size_t i = 0; i < total; i++) {
        uint16_t v = i + 1 < total ? idx[i] : last;

        for (int b = 10; b >= 0; b--) {
            size_t at = i * 11 + (10 - b);

            if (v & (1U << b)) {
                bits[at / 8] |= 0x80 >> (at % 8);
            }
        }
    }

    ok = hash_sha256(bits, ent_bytes, hash, sizeof(hash)) == PSA_SUCCESS;
    *cs = hash[0] >> (8 - cs_bits);

    mem_zeroize(bits, sizeof(bits));
    mem_zeroize(hash, sizeof(hash));
    return ok;
}

static bool checksum_ok(void)
{
    uint16_t last = idx[total - 1];
    uint8_t cs;

    return checksum_of(last, &cs) && cs == (last & ((1U << (total / 3)) - 1));
}

// The high bits of the last word are entropy. Each value of them gives exactly one valid word.
// That is 128 of the 2048 words for 12 words, and 8 for 24.
static void build_valid(void)
{
    unsigned int cs_bits = total / 3;

    mem_zeroize(valid, sizeof(valid));
    for (uint16_t w = 0; w < BIP39_WORDLIST_EN_SIZE; w += 1U << cs_bits) {
        uint8_t cs;

        if (checksum_of(w, &cs)) {
            valid[(w | cs) / 8] |= 1U << ((w | cs) % 8);
        }
    }
}

// For the last word, we only offer words with a valid checksum.
static void start_word(const char *w)
{
    word_picker_start(w, pos + 1 == total ? valid : NULL);
}

static void set_main(const char *text)
{
    panel_draw_text(TEXT_X, MAIN_Y, text, &font_mono_28, COL_INK);
}

// The title of the flow, with "word 3 of 12" on the right.
static void set_header(const char *what, uint8_t n)
{
    char note[24] = "";
    size_t len = 0;

    text_add(note, sizeof(note), &len, what);
    text_add_u32(note, sizeof(note), &len, n);
    text_add(note, sizeof(note), &len, " of ");
    text_add_u32(note, sizeof(note), &len, total);
    header_draw_note(title, note, COL_MUTE);
}

void seed_entry_count_draw(const char *t)
{
    header_draw(t);
    panel_draw_text(TEXT_X, COUNT_Y, "How many words?", &font_20, COL_INK);
    softkeys_set("cancel", "12", "24");
}

static void draw_word(void)
{
    set_header("word ", pos + 1);
    word_picker_draw();
}

static void draw_review(void)
{
    set_header("check ", pos + 1);
    set_main(bip39_wordlist_en[idx[pos]]);
    if (bad_checksum) {
        state_line_draw(STATE_ALERT, "checksum wrong", ASK_Y);
        panel_draw_text(TEXT_X, HINT_Y, "edit the wrong word", &font_20, COL_INK);
    } else {
        panel_draw_text(TEXT_X, ASK_Y, "same as on paper?", &font_20, COL_INK);
    }
    if (pos + 1 < total) {
        softkeys_set("edit", NULL, "ok");
    } else if (offer_passphrase) {
        softkeys_set("edit", "phrase", "open");
    } else {
        softkeys_set("edit", NULL, "done");
    }
}

void seed_entry_draw(void)
{
    switch (phase) {
    case PHASE_COUNT:
        seed_entry_count_draw(title);
        break;
    case PHASE_WORD:
        draw_word();
        break;
    case PHASE_REVIEW:
        draw_review();
        break;
    }
}

static void load_word(uint8_t i)
{
    const char *w = bip39_wordlist_en[idx[i]];

    pos = i;
    if (pos + 1 == total) {
        build_valid();
    }
    start_word(w);
}

static void build_mnemonic(void)
{
    size_t at = 0;

    for (uint8_t i = 0; i < total; i++) {
        const char *w = bip39_wordlist_en[idx[i]];
        size_t n = strlen(w);

        if (i) {
            mnemonic[at++] = ' ';
        }
        memcpy(&mnemonic[at], w, n);
        at += n;
    }
    mnemonic[at] = '\0';
}

// If the checksum is wrong, it goes back to the first word and shows the warning.
static bool words_ok(void)
{
    if (!checksum_ok()) {
        bad_checksum = true;
        pos = 0;
        return false;
    }
    build_mnemonic();
    finished = true;
    return true;
}

static enum seed_entry_step finish(void)
{
    if (!words_ok()) {
        return SEED_ENTRY_MORE;
    }
    wipe_work();
    return SEED_ENTRY_DONE;
}

static enum seed_entry_step cancel(void)
{
    seed_entry_clear();
    return SEED_ENTRY_CANCEL;
}

// The check and the count page don't draw the picker, so wipe its letters here.
static void accept(uint16_t word)
{
    idx[pos] = word;
    if (editing) {
        editing = false;
        bad_checksum = false;
        phase = PHASE_REVIEW;
        word_picker_wipe();
    } else if (++pos == total) {
        pos = 0;
        phase = PHASE_REVIEW;
        word_picker_wipe();
    } else {
        // start_word() uses pos to set the filter, so change pos first.
        if (pos + 1 == total) {
            build_valid();
        }
        start_word("");
    }
}

static void leave_word(void)
{
    if (editing) {
        editing = false;
        phase = PHASE_REVIEW;
        word_picker_wipe();
    } else if (pos > 0) {
        load_word(pos - 1);
    } else {
        phase = PHASE_COUNT;
        word_picker_wipe();
    }
}

static void start_words(uint8_t n)
{
    total = n;
    phase = PHASE_WORD;
    pos = 0;
    start_word("");
}

static enum seed_entry_step word_ok(void)
{
    uint16_t w;

    switch (word_picker_ok(&w)) {
    case WORD_PICKER_WORD:
        accept(w);
        break;
    case WORD_PICKER_LEAVE:
        return cancel();
    case WORD_PICKER_MORE:
        break;
    }
    return SEED_ENTRY_MORE;
}

enum seed_entry_step seed_entry_del(void)
{
    switch (phase) {
    case PHASE_COUNT:
        return cancel();
    case PHASE_WORD:
        if (!word_picker_del()) {
            leave_word();
        }
        break;
    case PHASE_REVIEW:
        editing = true;
        phase = PHASE_WORD;
        load_word(pos);
        break;
    }
    return SEED_ENTRY_MORE;
}

enum seed_entry_step seed_entry_next(void)
{
    switch (phase) {
    case PHASE_COUNT:
        start_words(12);
        break;
    case PHASE_WORD:
        word_picker_next();
        break;
    case PHASE_REVIEW:
        if (offer_passphrase && pos + 1 == total) {
            return words_ok() ? SEED_ENTRY_PHRASE : SEED_ENTRY_MORE;
        }
        break;
    }
    return SEED_ENTRY_MORE;
}

enum seed_entry_step seed_entry_ok(void)
{
    switch (phase) {
    case PHASE_COUNT:
        start_words(24);
        break;
    case PHASE_WORD:
        return word_ok();
    case PHASE_REVIEW:
        if (pos + 1 < total) {
            pos++;
            bad_checksum = false;
        } else {
            return finish();
        }
        break;
    }
    return SEED_ENTRY_MORE;
}

void seed_entry_start(const char *t)
{
    seed_entry_clear();
    title = t;
    phase = PHASE_COUNT;
    total = 12;
    editing = false;
    bad_checksum = false;
    offer_passphrase = false;
}

void seed_entry_offer_passphrase(void)
{
    offer_passphrase = true;
}
