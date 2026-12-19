// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>

// PIN entry with three keys. One slot sits after the digits, which show as stars.
// The slot starts at a random digit. The next key counts it up, the back key down,
// and the select key adds it. The random start means the number of presses tells someone who
// watches the keys nothing.
// The entry pauses with a blank slot at the start and after the first BITCOIN_PATTERN_PREFIX_LEN
// digits: the next key starts the slot, and the back key cancels or says "retry". Everywhere
// else the next place gets its digit at once. After the last digit, select confirms and back
// says "retry". No single digit is deleted.
// The labels come from the same state as the actions, so each key says what it does.
//
// The line shows a place for every digit, centered: "* * * * - 7 _ _ _" for a PIN.
//
// The caller owns the screen, clears the frame and calls pin_entry_draw().
// With pin_entry_show_pattern(), the anti-phishing pattern shows under the digits once the first
// BITCOIN_PATTERN_PREFIX_LEN are in, and the entry goes on with no extra step.

// A PIN is always 8 digits: the pattern after the first 4, and as many after it.
// A fake that shows the wrong pattern learns half the PIN at most.
#define PIN_ENTRY_LEN 8

enum pin_entry_step {
    PIN_ENTRY_MORE,   // redraw
    PIN_ENTRY_DONE,   // pin_entry_pin() is set
    PIN_ENTRY_CANCEL, // cancel with nothing typed, or no random digit: the digits are wiped
    PIN_ENTRY_RETRY,  // retry after a look at the pattern: the digits are wiped, the caller starts
                      // again with the tries left. Without a look the entry starts again itself.
    PIN_ENTRY_PHRASE, // pin_entry_pin() is set, and the user asked for a passphrase
};

// `note` is one line under the stars, or NULL. Both strings must live until the next start.
void pin_entry_start(const char *title, const char *note, uint16_t note_color);

// A code that is not a secret: exactly `n` digits, at most PIN_ENTRY_LEN, shown as they are.
// Its slot starts at 0.
// The next pin_entry_start() hides the digits again.
void pin_entry_start_code(const char *title, const char *note, size_t n);

// After pin_entry_start(), for the PIN of the stored wallet.
// Each time the digit that completes the prefix is added, a view is counted.
void pin_entry_show_pattern(void);

// After pin_entry_start(), for a PIN that opens a wallet.
// After the last digit the next key says "phrase" and select "open":
// the next key then returns PIN_ENTRY_PHRASE, and select PIN_ENTRY_DONE.
// A caller can come back to the entry after PHRASE, and it is still at its last step.
void pin_entry_offer_passphrase(void);

void pin_entry_draw(void);

enum pin_entry_step pin_entry_del(void);
enum pin_entry_step pin_entry_next(void);
enum pin_entry_step pin_entry_ok(void);

// The PIN from the last finished entry, or NULL.
const char *pin_entry_pin(void);

// Wipes the digits and the pattern.
void pin_entry_wipe(void);
