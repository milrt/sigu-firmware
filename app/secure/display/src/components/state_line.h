// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/panel.h"
#include <stdint.h>

// Where a screen that ends a job puts its result, top left under the header.
#define STATE_Y 38
// The thing the job is about (a file name, an NS claim), under the state line.
#define STATE_SUBJECT_Y (STATE_Y + 30)
// The reason or the next step, under the subject.
#define STATE_DETAIL_Y (STATE_Y + 62)
// What to keep doing while a job runs, over the soft keys.
#define STATE_HOLD_Y 172

typedef enum {
    STATE_GOOD,  // done: signed, saved, ready
    STATE_ALERT, // failed: the word is red too
    STATE_BUSY,  // a step that runs
    STATE_PLAIN, // nothing to do, or a plain fact
} state_kind_t;

// A 10 px square in the kind's color, then `word` in font_20, at `y`. Two ops.
void state_line_draw(state_kind_t kind, const char *word, int y);

// `text` in font_mono_16, muted, at STATE_SUBJECT_Y, wrapped and never cut. One op a line.
// Returns the y for the detail: STATE_DETAIL_Y, or lower under a long subject.
int state_line_subject(const char *text);

// `text` in font_20 ink from `y`, wrapped. Returns the y under the last line.
int state_line_detail(const char *text, int y);

// `text` in font_16, muted, from STATE_HOLD_Y up, so its last line sits over the soft keys.
void state_line_hold(const char *text);
