// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Builds strings for the screens, because the SP has no snprintf.
// Each call appends to the string in `buf` (`size` bytes, `*len` used) and updates `*len`.
// If the text doesn't fit, it keeps the part that fits, keeps the NUL and returns false.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

bool text_add(char *buf, size_t size, size_t *len, const char *s);

// Adds `v` in decimal.
bool text_add_u32(char *buf, size_t size, size_t *len, uint32_t v);

// Adds the UTC date of unix time `t` as YYYY-MM-DD.
bool text_add_utc_date(char *buf, size_t size, size_t *len, uint32_t t);

// Adds `b` in lowercase hex.
bool text_add_hex(char *buf, size_t size, size_t *len, const uint8_t *b, size_t n);
// Adds `s` with a space after every `group` chars. Lines only wrap at a space, so no group is cut.
bool text_add_grouped(char *buf, size_t size, size_t *len, const char *s, size_t group);
