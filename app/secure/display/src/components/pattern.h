// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "bitcoin/bitcoin_core.h"
#include <stdint.h>

// The anti-phishing pattern: after the first PIN digits, the panel shows a picture and two words.
// They come from the wallet record's pattern secret and those digits. A fake device has no
// secret, so it shows another pattern, and the user stops before typing the rest of the PIN.
// Every prefix gives a pattern that looks normal, so a wrong prefix tells nothing.
// Each view counts as a wrong-PIN try until the PIN is right, so a thief cannot try every prefix.
// Panel only, no opcode. One view at a time.
// The shape's color does not follow the theme, so it looks the same with every theme.

// Takes the pattern for the first BITCOIN_PATTERN_PREFIX_LEN of `digits`. Counts a wrong-PIN try.
void pattern_view_start(const char *digits);

// The pattern of the MAC that setup got from bitcoin_core_confirm().
void pattern_view_set(const uint8_t mac[BITCOIN_PATTERN_MAC_SIZE]);

// Full screen, for setup: the header, the shape, the two words and `hint` under them in muted
// font_16, or why there is no pattern. `hint` may be NULL. The caller sets the softkeys.
void pattern_view_draw(const char *title, const char *hint);

// Small, for the PIN screen: the card at `y`, centered, and the words under it. 106 px high.
void pattern_view_draw_small(int y);

void pattern_view_wipe(void);
