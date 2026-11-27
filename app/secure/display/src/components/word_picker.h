// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Picks one of the 2048 BIP39 words with three keys.
// The next key only offers letters that still lead to a word,
// so the user can't type a wrong prefix.
// With four words or fewer left, the next key goes through the words instead.
// BIP39 words differ in their first four letters, so this takes at most four letters.
//
// Eight other words start with a word like "can".
// So the letters also include the word itself as a choice, shown as a check mark.
// After the letters come a backspace cell (only with a prefix) and a cancel cell.
// The back key goes backwards and wraps around.
// So from the first letter, one press reaches cancel and two reach backspace.
// When the user picks from the list, the back key removes a letter.

#pragma once

#include <stdbool.h>
#include <stdint.h>

// Starts at `word`, or empty with "". `valid` has one bit for each word to offer. NULL offers all.
void word_picker_start(const char *word, const uint8_t *valid);

// Draws the prefix, the wheel or the list, and the soft keys.
// The caller clears the frame and draws the header.
void word_picker_draw(void);

// Goes one step back.
// Returns false if the prefix was already empty, so the caller decides what to do.
bool word_picker_del(void);

void word_picker_next(void);

enum word_picker_step {
    WORD_PICKER_MORE,  // a letter was added or removed
    WORD_PICKER_WORD,  // *word is set
    WORD_PICKER_LEAVE, // the user chose cancel, so the caller leaves the word
};

enum word_picker_step word_picker_ok(uint16_t *word);

void word_picker_wipe(void);
