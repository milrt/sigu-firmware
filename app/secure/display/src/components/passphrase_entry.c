// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/passphrase_entry.h"
#include "core/display_priv.h"
#include "components/field.h"
#include "components/header.h"
#include "components/label.h"
#include "components/softkeys.h"
#include "components/wheel.h"
#include "components/word_picker.h"
#include "shared/bitcoin_service_defs.h"
#include "shared/mem_util.h"
#include "bip39_wordlist.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// The modes are one row under the field, with the current one highlighted.
#define MODE_X 12
#define MODE_Y 96
#define MODE_H 26
#define MODE_W ((PANEL_W - 2 * MODE_X) / MODE_COUNT)
#define HINT_Y (WHEEL_Y + 3)
// The edit cells, then space and the 32 ASCII punctuation chars.
#define CELLS_MAX 39

enum mode {
    MODE_LOWER,
    MODE_UPPER,
    MODE_DIGIT,
    MODE_SYMBOL,
    MODE_WORD,
    MODE_COUNT,
};

static const char *const mode_name[MODE_COUNT] = {"abc", "ABC", "123", "!@#", "word"};

static const char *const mode_set[MODE_WORD] = {
    "abcdefghijklmnopqrstuvwxyz",
    "ABCDEFGHIJKLMNOPQRSTUVWXYZ",
    "0123456789",
    " !\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~",
};

// The wheel starts on the mode cell.
// So the select key first says "mode", and each press goes to the next mode.
// The cursor and edit cells are to its left.
static const char edit_cells[] = {WHEEL_LEFT,   WHEEL_RIGHT, WHEEL_DEL,
                                  WHEEL_CANCEL, WHEEL_DONE,  WHEEL_MODE};

static char text[BITCOIN_PASSPHRASE_MAX_SIZE];
static size_t len;
// New chars go in at text[cursor], 0 to len.
static size_t cursor;
static enum mode mode;
static char cells[CELLS_MAX];
static uint8_t ncells;
static uint8_t sel;
// The word picker gets the keys.
static bool picking;

static bool finished;
static char entered[BITCOIN_PASSPHRASE_MAX_SIZE];

const char *passphrase_entered(void)
{
    return finished ? entered : NULL;
}

static void wipe_work(void)
{
    word_picker_wipe();
    mem_zeroize(text, sizeof(text));
    len = 0;
    cursor = 0;
    sel = 0;
    picking = false;
}

void passphrase_clear(void)
{
    wipe_work();
    mem_zeroize(entered, sizeof(entered));
    finished = false;
}

static void set_mode(enum mode m)
{
    size_t n;

    mode = m;
    sel = 0;
    ncells = 0;
    if (m == MODE_WORD) {
        return;
    }
    n = strlen(mode_set[m]);
    memcpy(cells, edit_cells, sizeof(edit_cells));
    memcpy(&cells[sizeof(edit_cells)], mode_set[m], n);
    ncells = sizeof(edit_cells) + n;
    sel = sizeof(edit_cells) - 1;
}

// Copies text[from, to) to `view` and returns its width.
static int span(char *view, size_t from, size_t to)
{
    memcpy(view, &text[from], to - from);
    view[to - from] = '\0';
    return panel_text_width(view, &font_mono_28);
}

// The visible part always includes the cursor.
// It starts as far left as the text before the cursor allows.
// It ends at FIELD_TEXT_W, so the text never reaches the scroll marks.
// In the worst case the frame needs 35 of the panel's 40 ops.
static void draw_text(void)
{
    char view[sizeof(text)];
    size_t start = 0;
    size_t end = cursor;
    int caret;

    while (span(view, start, cursor) > FIELD_TEXT_W) {
        start++;
    }
    caret = span(view, start, cursor);
    while (end < len && span(view, start, end + 1) <= FIELD_TEXT_W) {
        end++;
    }
    span(view, start, end);
    field_draw(view, caret);
    mem_zeroize(view, sizeof(view));
    field_draw_marks(start > 0, end < len);
}

static void draw_modes(void)
{
    for (enum mode m = 0; m < MODE_COUNT; m++) {
        int x = MODE_X + m * MODE_W;
        bool on = m == mode;

        if (on) {
            panel_fill_rect(x, MODE_Y, MODE_W, MODE_H, COL_SELECT);
        }
        label_draw_centered_in(mode_name[m], &font_16, on ? COL_INK : COL_MUTE, x, MODE_W,
                               MODE_Y + (MODE_H - font_16.line_height) / 2);
    }
}

static const char *ok_label(void)
{
    if (mode == MODE_WORD) {
        return "pick";
    }
    switch (cells[sel]) {
    case WHEEL_LEFT:
        return "left";
    case WHEEL_RIGHT:
        return "right";
    case WHEEL_DEL:
        return "del";
    case WHEEL_CANCEL:
        return "cancel";
    case WHEEL_DONE:
        return "done";
    case WHEEL_MODE:
        return "mode";
    default:
        return "add";
    }
}

// Says what passphrase_entry_del() will do:
// step the wheel back, delete a char, or close the editor.
static const char *del_label(void)
{
    if (mode != MODE_WORD) {
        return "prev";
    }
    return len > 0 ? "del" : "cancel";
}

static void draw_typing(void)
{
    header_draw("Passphrase");
    draw_text();
    draw_modes();
    if (mode == MODE_WORD) {
        label_draw_centered_in("pick a BIP39 word", &font_16, COL_MUTE, 0, PANEL_W, HINT_Y);
    } else {
        wheel_draw(cells, ncells, sel);
    }
    softkeys_set(del_label(), "next", ok_label());
}

void passphrase_entry_draw(void)
{
    if (picking) {
        header_draw("Passphrase word");
        word_picker_draw();
    } else {
        draw_typing();
    }
}

// Inserts all of `s` or nothing, so a word is never cut. The memmove also moves the NUL.
static void insert(const char *s)
{
    size_t n = strlen(s);

    if (len + n >= sizeof(text)) {
        return;
    }
    memmove(&text[cursor + n], &text[cursor], len - cursor + 1);
    memcpy(&text[cursor], s, n);
    len += n;
    cursor += n;
}

// Moving the NUL also clears the old last byte.
static void backspace(void)
{
    if (cursor == 0) {
        return;
    }
    memmove(&text[cursor - 1], &text[cursor], len - cursor + 1);
    len--;
    cursor--;
}

static enum passphrase_entry_step finish(void)
{
    memcpy(entered, text, sizeof(entered));
    finished = true;
    wipe_work();
    return PASSPHRASE_ENTRY_DONE;
}

static enum passphrase_entry_step cancel(void)
{
    passphrase_clear();
    return PASSPHRASE_ENTRY_CANCEL;
}

static void pick_ok(void)
{
    uint16_t w;
    enum word_picker_step step = word_picker_ok(&w);

    if (step == WORD_PICKER_MORE) {
        return;
    }
    if (step == WORD_PICKER_WORD) {
        insert(bip39_wordlist_en[w]);
        set_mode(MODE_LOWER);
    }
    word_picker_wipe();
    picking = false;
}

enum passphrase_entry_step passphrase_entry_del(void)
{
    if (picking) {
        if (!word_picker_del()) {
            word_picker_wipe();
            picking = false;
        }
    } else if (mode != MODE_WORD) {
        sel = (sel + ncells - 1) % ncells;
    } else if (len > 0) {
        backspace();
    } else {
        return cancel();
    }
    return PASSPHRASE_ENTRY_MORE;
}

enum passphrase_entry_step passphrase_entry_next(void)
{
    if (picking) {
        word_picker_next();
    } else if (mode == MODE_WORD) {
        set_mode(MODE_LOWER);
    } else {
        sel = (sel + 1) % ncells;
    }
    return PASSPHRASE_ENTRY_MORE;
}

enum passphrase_entry_step passphrase_entry_ok(void)
{
    char c[2] = {cells[sel], '\0'};

    if (picking) {
        pick_ok();
    } else if (mode == MODE_WORD) {
        picking = true;
        word_picker_start("", NULL);
    } else if (c[0] == WHEEL_LEFT) {
        if (cursor > 0) {
            cursor--;
        }
    } else if (c[0] == WHEEL_RIGHT) {
        if (cursor < len) {
            cursor++;
        }
    } else if (c[0] == WHEEL_DEL) {
        backspace();
    } else if (c[0] == WHEEL_CANCEL) {
        return cancel();
    } else if (c[0] == WHEEL_MODE) {
        set_mode(mode + 1);
    } else if (c[0] == WHEEL_DONE) {
        return finish();
    } else {
        insert(c);
    }
    return PASSPHRASE_ENTRY_MORE;
}

void passphrase_entry_start(void)
{
    passphrase_clear();
    set_mode(MODE_LOWER);
}

void passphrase_entry_none(void)
{
    passphrase_clear();
    finished = true;
}
