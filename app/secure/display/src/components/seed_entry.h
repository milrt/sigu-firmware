// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// BIP39 seed entry: the word count, each word, then a check of every word.
// The caller owns the screen, clears the frame and calls seed_entry_draw().
//
// The last word offers only words with a valid checksum, built when the last word starts.
// If none matches the prefix, the full list shows, and the check still tests the checksum.

enum seed_entry_step {
    SEED_ENTRY_MORE,   // redraw
    SEED_ENTRY_DONE,   // seed_entry_mnemonic() is set
    SEED_ENTRY_CANCEL, // the user left, and the words are wiped
    SEED_ENTRY_PHRASE, // seed_entry_mnemonic() is set, and the user asked for a passphrase
};

// Starts at the word count. `title` is the header of that first page.
void seed_entry_start(const char *title);

// After seed_entry_start(), for words that open a wallet.
// On the check of the last word the next key says "phrase" and select "open":
// the next key then returns SEED_ENTRY_PHRASE, and select SEED_ENTRY_DONE.
// After PHRASE the words stay, so the caller can come back to the same check.
void seed_entry_offer_passphrase(void);

void seed_entry_draw(void);

// The word count page, shared with the setup of a new wallet: NEXT is 12 words, OK 24.
void seed_entry_count_draw(const char *title);

enum seed_entry_step seed_entry_del(void);
enum seed_entry_step seed_entry_next(void);
enum seed_entry_step seed_entry_ok(void);

// The mnemonic from the last finished entry, words joined by one space, or NULL.
const char *seed_entry_mnemonic(void);

// Wipes the entered words and the mnemonic.
void seed_entry_clear(void);
