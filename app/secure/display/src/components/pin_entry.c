// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/pin_entry.h"
#include "core/display_priv.h"
#include "components/header.h"
#include "components/pattern.h"
#include "components/softkeys.h"
#include "shared/mem_util.h"
#include <psa/crypto.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TEXT_X 12
#define MAIN_Y 44
#define NOTE_Y 84
#define PATTERN_Y 108
#define SLOT_BLANK (-1)
// A 6-digit code is shown as two groups of 3, like in authenticator apps.
#define CODE_GROUP 3

static const char *title;
static const char *note;
static uint16_t note_color;

static char digits[PIN_ENTRY_LEN + 1];
static size_t len;
// The digit in the slot, 0 to 9, or SLOT_BLANK.
static int8_t cur;
static bool finished;

static size_t len_max;
// Show the digits and not stars. Only for a code, never for a PIN.
static bool plain;
static bool with_pattern;
// The pattern of the first digits is on the screen.
static bool pattern_on;

const char *pin_entry_pin(void)
{
    return finished ? digits : NULL;
}

void pin_entry_wipe(void)
{
    mem_zeroize(digits, sizeof(digits));
    len = 0;
    cur = SLOT_BLANK;
    finished = false;
    pattern_on = false;
    pattern_view_wipe();
}

static bool can_finish(void)
{
    return cur == SLOT_BLANK && len == len_max;
}

// Returns the char for place `i`: the typed digit, the slot or a blank.
static char place(size_t i)
{
    if (i < len) {
        return plain ? digits[i] : '*';
    }
    if (i == len && cur != SLOT_BLANK) {
        return (char)('0' + cur);
    }
    return '_';
}

static int char_width(char c)
{
    const char s[2] = {c, '\0'};

    return panel_text_width(s, &font_24);
}

static void draw_char(int x, int w, char c)
{
    const char s[2] = {c, '\0'};

    panel_draw_text(x + (w - char_width(c)) / 2, MAIN_Y, s, &font_24, COL_INK);
}

// Each digit has a fixed cell, so nothing moves while the slot counts through digits
// of different widths. A PIN gets a "-" after the pattern digits.
// A 6-digit code gets a gap between its groups, so it doesn't look like a PIN.
// This needs one text op per place: at most PIN_ENTRY_LEN + 1 of OPS_MAX.
static void draw_line(void)
{
    int cell = 0;
    size_t split = 0;
    char mark = ' ';
    int x;

    if (!plain && len_max > BITCOIN_PATTERN_PREFIX_LEN) {
        split = BITCOIN_PATTERN_PREFIX_LEN;
        mark = '-';
    } else if (plain && len_max == 2 * CODE_GROUP) {
        split = CODE_GROUP;
    }
    for (const char *c = "0123456789*_"; *c; c++) {
        int w = char_width(*c);
        cell = w > cell ? w : cell;
    }
    cell += char_width(' ');
    x = (PANEL_W - (int)(len_max + (split ? 1 : 0)) * cell) / 2;
    for (size_t i = 0; i < len_max; i++) {
        if (split && i == split) {
            if (mark != ' ') {
                draw_char(x, cell, mark);
            }
            x += cell;
        }
        draw_char(x, cell, place(i));
        x += cell;
    }
}

// The entry waits with a blank slot at the first digit, and after the pattern.
// So the user can stop there before typing more of the PIN into a device that may be a fake.
static bool is_pause(void)
{
    return len == 0 || (!plain && len == BITCOIN_PATTERN_PREFIX_LEN);
}

static const char *del_label(void)
{
    if (cur != SLOT_BLANK) {
        return "down";
    }
    return len ? "retry" : "cancel";
}

static const char *next_label(void)
{
    if (len == len_max) {
        return NULL;
    }
    return cur == SLOT_BLANK ? "digit" : "up";
}

static const char *ok_label(void)
{
    if (cur != SLOT_BLANK) {
        return "add";
    }
    return can_finish() ? "done" : NULL;
}

void pin_entry_draw(void)
{
    header_draw(title, &font_16, COL_SURFACE, COL_MUTE);
    draw_line();
    if (note) {
        panel_draw_text(TEXT_X, NOTE_Y, note, &font_16, note_color);
    }
    if (pattern_on) {
        pattern_view_draw_small(PATTERN_Y);
    }
    softkeys_set(del_label(), next_label(), ok_label());
}

// For a PIN, the slot starts at a random digit.
// So someone who watches the keys learns nothing from the number of presses.
// Returns false if we get no random digit, because starting at 0 would show them the PIN.
static bool start_slot(void)
{
    uint8_t b = 0;

    if (plain) {
        cur = 0;
        return true;
    }
    do {
        if (psa_generate_random(&b, 1) != PSA_SUCCESS) {
            return false;
        }
    } while (b >= 250); // 250 is a multiple of 10, so all digits are equally likely
    cur = (int8_t)(b % 10);
    return true;
}

static enum pin_entry_step no_random(void)
{
    pin_entry_wipe();
    return PIN_ENTRY_CANCEL;
}

// With a digit in the slot, the back key counts down.
// Without one, it cancels, or starts again if there are digits.
// We never delete a single digit: if the user changed a digit before the pattern,
// we would have to show a new pattern, and each look costs a try.
// After a look, the caller starts again with the tries that are left.
enum pin_entry_step pin_entry_del(void)
{
    if (cur != SLOT_BLANK) {
        cur = (int8_t)((cur + 9) % 10);
        return PIN_ENTRY_MORE;
    }
    if (len == 0) {
        pin_entry_wipe();
        return PIN_ENTRY_CANCEL;
    }
    bool looked = with_pattern && len >= BITCOIN_PATTERN_PREFIX_LEN;

    pin_entry_wipe();
    return looked ? PIN_ENTRY_RETRY : PIN_ENTRY_MORE;
}

enum pin_entry_step pin_entry_next(void)
{
    if (len == len_max) {
        return PIN_ENTRY_MORE;
    }
    if (cur != SLOT_BLANK) {
        cur = (int8_t)((cur + 1) % 10);
    } else if (!start_slot()) {
        return no_random();
    }
    return PIN_ENTRY_MORE;
}

enum pin_entry_step pin_entry_ok(void)
{
    if (cur != SLOT_BLANK && len < len_max) {
        digits[len++] = (char)('0' + cur);
        cur = SLOT_BLANK;
        if (with_pattern && len == BITCOIN_PATTERN_PREFIX_LEN) {
            pattern_view_start(digits);
            pattern_on = true;
        }
        // The next digit starts right away. Only at a pause we wait for the next key.
        if (len < len_max && !is_pause() && !start_slot()) {
            return no_random();
        }
        return PIN_ENTRY_MORE;
    }
    if (can_finish()) {
        finished = true;
        return PIN_ENTRY_DONE;
    }
    return PIN_ENTRY_MORE;
}

void pin_entry_start(const char *t, const char *n, uint16_t color)
{
    pin_entry_wipe();
    title = t;
    note = n;
    note_color = color;
    len_max = PIN_ENTRY_LEN;
    plain = false;
    with_pattern = false;
}

void pin_entry_show_pattern(void)
{
    with_pattern = true;
}

void pin_entry_start_code(const char *t, const char *n, size_t count)
{
    pin_entry_start(t, n, COL_MUTE);
    if (count > PIN_ENTRY_LEN) {
        count = PIN_ENTRY_LEN;
    }
    len_max = count;
    plain = true;
}
