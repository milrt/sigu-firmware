// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "drivers/panel.h"
#include <stdint.h>

// Where a screen shows the result of a job, top left under the header.
#define STATE_Y 38
// What the job is about, under the state line. This is a file name, so an NS claim.
#define STATE_SUBJECT_Y (STATE_Y + 30)
// The reason or the next step, under the subject.
#define STATE_DETAIL_Y (STATE_Y + 62)
// What the user must keep doing while a job runs, above the soft keys.
#define STATE_HOLD_Y 172

typedef enum {
    STATE_GOOD,  // done: signed, saved, ready
    STATE_ALERT, // failed: the word is red too
    STATE_BUSY,  // a step is running
    STATE_PLAIN, // nothing to do, or just information
} state_kind_t;

// Draws a 10 px square in the color of the kind, then `word` in font_20, at `y`. Uses two ops.
void state_line_draw(state_kind_t kind, const char *word, int y);

// Draws `text` in muted font_mono_16 at STATE_SUBJECT_Y. It wraps and is never cut.
// Uses one op per line. Returns the y for the detail:
// STATE_DETAIL_Y, or lower if the subject is long.
int state_line_subject(const char *text);

// Draws `text` in font_20 from `y` on, wrapped. Returns the y under the last line.
int state_line_detail(const char *text, int y);

// Draws `text` in muted font_16.
// It grows upwards from STATE_HOLD_Y, so the last line is always right above the soft keys.
void state_line_hold(const char *text);
