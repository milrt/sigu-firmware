// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// BIP39 seed entry: first the word count, then each word, then a check of all words.
// The caller owns the screen, clears the frame and calls seed_entry_draw().
//
// For the last word, we only offer words with a valid checksum.
// We build that list when the last word starts.
// If none of them matches the prefix, we show the full list,
// and the check at the end still tests the checksum.

enum seed_entry_step {
    SEED_ENTRY_MORE,   // redraw
    SEED_ENTRY_DONE,   // seed_entry_mnemonic() is set
    SEED_ENTRY_CANCEL, // the user left, the words are wiped
    SEED_ENTRY_PHRASE, // seed_entry_mnemonic() is set, and the user wants a passphrase
};

// Starts with the word count. `title` is the header of that first page.
void seed_entry_start(const char *title);

// Call this after seed_entry_start(), for words that open a wallet.
// On the check of the last word, the next key says "phrase" and returns SEED_ENTRY_PHRASE,
// and select says "open" and returns SEED_ENTRY_DONE.
// After PHRASE we keep the words, so the caller can come back to the same check.
void seed_entry_offer_passphrase(void);

void seed_entry_draw(void);

// The word count page. The setup of a new wallet uses it too. NEXT is 12 words, OK is 24.
void seed_entry_count_draw(const char *title);

enum seed_entry_step seed_entry_del(void);
enum seed_entry_step seed_entry_next(void);
enum seed_entry_step seed_entry_ok(void);

// Returns the mnemonic from the last finished entry, with one space between the words, or NULL.
const char *seed_entry_mnemonic(void);

// Wipes the entered words and the mnemonic.
void seed_entry_clear(void);
