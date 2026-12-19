// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>

// PIN entry with three keys. The digits show as stars, with one slot after them.
// The slot starts at a random digit.
// The next key counts up, the back key counts down, and the select key adds the digit.
// Because of the random start, someone who watches the keys learns nothing from the number
// of presses.
// The entry pauses with a blank slot at the start and
// after the first BITCOIN_PATTERN_PREFIX_LEN digits.
// There the next key starts the slot, and the back key cancels or says "retry".
// Everywhere else the next digit starts right away.
// After the last digit, select confirms and back says "retry". A single digit can't be deleted.
// The labels come from the same state as the actions, so each key says what it does.
//
// The line shows a place for every digit, centered: "* * * * - 7 _ _ _" for a PIN.
//
// The caller owns the screen, clears the frame and calls pin_entry_draw().
// With pin_entry_show_pattern(), the anti-phishing pattern appears under the digits
// after the first BITCOIN_PATTERN_PREFIX_LEN, and the entry goes on without an extra step.

// A PIN always has 8 digits: 4 before the pattern and 4 after it.
// So a fake device with the wrong pattern learns at most half of the PIN.
#define PIN_ENTRY_LEN 8

enum pin_entry_step {
    PIN_ENTRY_MORE,   // redraw
    PIN_ENTRY_DONE,   // pin_entry_pin() is set
    PIN_ENTRY_CANCEL, // cancel with nothing typed, or no random digit. The digits are wiped.
    PIN_ENTRY_RETRY,  // retry after a look at the pattern. The digits are wiped, and the caller
                      // starts again with the tries that are left. Without a look, the entry
                      // restarts itself.
    PIN_ENTRY_PHRASE, // pin_entry_pin() is set, and the user wants a passphrase
};

// `note` is one line under the stars, or NULL. Both strings must stay valid until the next start.
void pin_entry_start(const char *title, const char *note, uint16_t note_color);

// For a code that is not secret.
// It has exactly `n` digits, at most PIN_ENTRY_LEN, and we show them. Its slot starts at 0.
// The next pin_entry_start() hides the digits again.
void pin_entry_start_code(const char *title, const char *note, size_t n);

// Call this after pin_entry_start(), for the PIN of the stored wallet.
// Each time the user completes the prefix, we count a view.
void pin_entry_show_pattern(void);

// Call this after pin_entry_start(), for a PIN that opens a wallet.
// After the last digit, the next key says "phrase" and returns PIN_ENTRY_PHRASE,
// and select says "open" and returns PIN_ENTRY_DONE.
// After PHRASE the entry stays at its last step, so the caller can come back to it.
void pin_entry_offer_passphrase(void);

void pin_entry_draw(void);

enum pin_entry_step pin_entry_del(void);
enum pin_entry_step pin_entry_next(void);
enum pin_entry_step pin_entry_ok(void);

// Returns the PIN from the last finished entry, or NULL.
const char *pin_entry_pin(void);

// Wipes the digits and the pattern.
void pin_entry_wipe(void);
