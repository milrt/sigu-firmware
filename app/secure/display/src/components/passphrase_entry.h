// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

// BIP39 passphrase entry: the editor. The step before it offers "phrase" on the next key and
// "open" on select, so there is no question screen. Open goes with passphrase_entry_none().
// The caller owns the screen, clears the frame and calls passphrase_entry_draw().

enum passphrase_entry_step {
    PASSPHRASE_ENTRY_MORE,   // redraw
    PASSPHRASE_ENTRY_DONE,   // passphrase_entered() is set. It may be "", as BIP39 allows.
    PASSPHRASE_ENTRY_CANCEL, // the cancel cell, or back with nothing typed: the text is wiped
};

// Starts the editor with an empty field.
void passphrase_entry_start(void);

// No passphrase: passphrase_entered() is "".
void passphrase_entry_none(void);

void passphrase_entry_draw(void);

enum passphrase_entry_step passphrase_entry_del(void);
enum passphrase_entry_step passphrase_entry_next(void);
enum passphrase_entry_step passphrase_entry_ok(void);

// The passphrase from the last finished entry, or NULL.
const char *passphrase_entered(void);

// Wipes the typed text and the passphrase.
void passphrase_clear(void);
