// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>

// PIN entry with three keys. The digits show as stars, with one slot after them.
// The next key puts a digit in the slot, then counts up. The select key adds the digit.
// If the slot is blank, it confirms.
// The back key first clears the slot, then deletes digits, then cancels.
// The labels come from the same state as the actions, so each key says what it does.
// The caller owns the screen, clears the frame and calls pin_entry_draw().

#define PIN_ENTRY_MIN 4
#define PIN_ENTRY_MAX 12

enum pin_entry_step {
    PIN_ENTRY_MORE,   // redraw
    PIN_ENTRY_DONE,   // pin_entry_pin() is set
    PIN_ENTRY_CANCEL, // cancel with nothing typed. The digits are wiped.
};

// `note` is one line under the stars, or NULL. Both strings must stay valid until the next start.
void pin_entry_start(const char *title, const char *note, uint16_t note_color);

// For a code that is not secret.
// It has exactly `n` digits, at most PIN_ENTRY_MAX, and we show them.
// The next pin_entry_start() hides the digits again.
void pin_entry_start_code(const char *title, const char *note, size_t n);

void pin_entry_draw(void);

enum pin_entry_step pin_entry_del(void);
enum pin_entry_step pin_entry_next(void);
enum pin_entry_step pin_entry_ok(void);

// Returns the PIN from the last finished entry, or NULL.
const char *pin_entry_pin(void);

void pin_entry_wipe(void);
