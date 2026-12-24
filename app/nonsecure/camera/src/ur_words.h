// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>

// Minimal Bytewords (BCR-2020-012): the first and last letter of each word, two per byte value.
extern const char ur_words[2 * 256 + 1];

// CRC-32. Start with `crc` 0. To continue, pass the last result.
uint32_t ur_crc32(uint32_t crc, const uint8_t *p, size_t n);
