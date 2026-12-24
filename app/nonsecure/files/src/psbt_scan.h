// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Scans a PSBT with the camera for BITCOIN_JOB_SIGN_SCAN and reports the progress to the panel.
// `buf` needs at least UR_BUF_SIZE bytes, and `psbt` points into it.
// Returns false if the user left the scan. Otherwise `code` is one of BITCOIN_FILES_*,
// and `psbt` is only valid with BITCOIN_FILES_OK.
bool psbt_scan(uint8_t *buf, size_t size, const uint8_t **psbt, size_t *len, uint32_t *code);
