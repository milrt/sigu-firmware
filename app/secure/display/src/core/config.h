// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

// The panel config. It is one ITS record, and only this partition writes it.
typedef struct {
    uint32_t theme;
    bool fw_failed_seen;
} config_t;

// Returns false if the record is missing, has the wrong size,
// an unknown version or a bad seen byte. The caller must check that the theme is in range.
bool config_read(config_t *c);

// Writes the whole record. Returns false if a value doesn't fit in its field or if ITS fails.
bool config_write(const config_t *c);

// Removes the record. Also returns true if there was none.
bool config_remove(void);
