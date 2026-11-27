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
};

// Starts with the word count. `title` is the header of that first page.
void seed_entry_start(const char *title);

void seed_entry_draw(void);

enum seed_entry_step seed_entry_del(void);
enum seed_entry_step seed_entry_next(void);
enum seed_entry_step seed_entry_ok(void);

// Returns the mnemonic from the last finished entry, with one space between the words, or NULL.
const char *seed_entry_mnemonic(void);

// Wipes the entered words and the mnemonic.
void seed_entry_clear(void);
