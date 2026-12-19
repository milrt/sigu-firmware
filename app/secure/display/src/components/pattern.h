// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "bitcoin/bitcoin_core.h"
#include <stdint.h>

// The anti-phishing pattern. After the first PIN digits, the panel shows a picture and two words.
// They are made from these digits and the pattern secret in the wallet record.
// A fake device doesn't have the secret, so it shows another pattern,
// and the user stops before typing the rest of the PIN.
// Every prefix gives a pattern that looks normal, so a wrong prefix tells an attacker nothing.
// Each view counts as a wrong PIN until the PIN is right, so a thief can't try every prefix.
// Panel only, there is no opcode for it. Only one view at a time.
// The color of the shape doesn't follow the theme, so it always looks the same.

// Gets the pattern for the first BITCOIN_PATTERN_PREFIX_LEN of `digits`.
// This counts a wrong PIN try.
void pattern_view_start(const char *digits);

// Sets the pattern from the MAC that setup got from bitcoin_core_confirm().
void pattern_view_set(const uint8_t mac[BITCOIN_PATTERN_MAC_SIZE]);

// Full screen, for setup.
// Shows the header, the shape, the two words, and `hint` under them in muted font_16.
// If there is no pattern, it shows why. `hint` may be NULL. The caller sets the soft keys.
void pattern_view_draw(const char *title, const char *hint);

// Small, for the PIN screen: the card centered at `y`, with the words under it. 106 px high.
void pattern_view_draw_small(int y);

void pattern_view_wipe(void);
