// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stddef.h>
#include <stdint.h>

// Size of the export file name, "wallet-<fingerprint>.txt".
#define EXPORT_NAME_SIZE sizeof("wallet-00000000.txt")

// Writes the watch-only descriptor of the open wallet to `text` as one line (`len` bytes, no NUL),
// and a file name for it to `name`.
// Returns BITCOIN_FILES_OK, READ_FAILED if the partition gives us no key,
// or WRITE_FAILED if `text` is too small.
uint32_t export_build(char *text, size_t size, size_t *len, char name[EXPORT_NAME_SIZE]);
