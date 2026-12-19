// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// The editor for the BIP39 passphrase.
// The step before it offers "phrase" on the next key and "open" on select,
// so we need no extra question screen. "open" uses passphrase_entry_none().
// The caller owns the screen, clears the frame and calls passphrase_entry_draw().

enum passphrase_entry_step {
    PASSPHRASE_ENTRY_MORE,   // redraw
    PASSPHRASE_ENTRY_DONE,   // passphrase_entered() is set. It may be "", BIP39 allows that.
    PASSPHRASE_ENTRY_CANCEL, // cancel, or back with nothing typed. The text is wiped.
};

// Opens the editor with an empty field.
void passphrase_entry_start(void);

// Uses no passphrase: passphrase_entered() returns "".
void passphrase_entry_none(void);

void passphrase_entry_draw(void);

enum passphrase_entry_step passphrase_entry_del(void);
enum passphrase_entry_step passphrase_entry_next(void);
enum passphrase_entry_step passphrase_entry_ok(void);

// Returns the passphrase from the last finished entry, or NULL.
const char *passphrase_entered(void);

// Wipes the typed text and the passphrase.
void passphrase_clear(void);
