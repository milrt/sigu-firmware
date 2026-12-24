// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Encodes a PSBT as a UR of type crypto-psbt, for one or more QR codes. ur.h explains the format.
// We leave out the mixed parts. They only help with many codes, and a signed PSBT needs just a few.
// No Zephyr and no heap, so it also runs in the host tests.

#pragma once

#include "shared/bitcoin_service_defs.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    const uint8_t *psbt; // from the caller
    uint8_t head[3];     // CBOR head, the message is head + psbt
    uint32_t head_len;
    uint32_t len; // of the message
    uint32_t checksum;
    uint32_t count;    // number of codes, 0 if there is no PSBT
    uint32_t fragment; // message bytes per code
} ur_encoder_t;

// False for an empty PSBT or one over BITCOIN_PSBT_FILE_MAX.
bool ur_encoder_init(ur_encoder_t *e, const uint8_t *psbt, size_t len);

// Writes the text of code `i` (0 to count - 1) and returns its length.
// It is upper case, because a QR code can hold more of that.
size_t ur_encode(const ur_encoder_t *e, uint32_t i, char text[BITCOIN_UR_CODE_MAX + 1]);
