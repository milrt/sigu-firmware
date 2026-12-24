// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Decodes a PSBT from a UR of type crypto-psbt (BCR-2020-005), in one QR code or an animated one.
// No Zephyr and no heap, so it also runs in the host tests.
//
// The message is split into n fragments. Parts 1 to n have one fragment each.
// The parts after that are mixed: each is the XOR of some fragments.
// BlueWallet loops over the first n, Sparrow continues with mixed parts.
// Any n linearly independent parts are enough.

#pragma once

#include "shared/bitcoin_service_defs.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define UR_FRAGMENTS_MAX BITCOIN_SCAN_PARTS_MAX

// Room for the largest PSBT, its CBOR header and the padding of the last fragment.
#define UR_BUF_SIZE (BITCOIN_PSBT_FILE_MAX + 512)

typedef enum {
    UR_IGNORED,  // not a part of a PSBT, or damaged
    UR_TOO_BIG,  // a PSBT over BITCOIN_PSBT_FILE_MAX, or in too many parts
    UR_PART,     // a good part, but we need more
    UR_COMPLETE, // call ur_psbt()
} ur_result_t;

typedef struct {
    uint8_t *buf; // from the caller, holds the fragments in order
    size_t size;
    uint32_t checksum; // of the message
    uint32_t len;      // of the message
    uint32_t count;    // number of fragments, 0 before the first part
    uint32_t fragment; // size of one fragment
    uint64_t have;     // bit i: row i is filled
    // Bit k of rows[i]: fragment k is part of the XOR. The lowest bit is always i.
    // The data of row i is in buf, where fragment i will end up.
    uint64_t rows[UR_FRAGMENTS_MAX];
} ur_t;

// `buf` collects the message. UR_BUF_SIZE is enough for every PSBT.
void ur_init(ur_t *ur, uint8_t *buf, size_t size);

// Takes the text of one QR code, upper or lower case. Overwrites `text`.
// If the part belongs to another PSBT, we start over with that one.
ur_result_t ur_code(ur_t *ur, uint8_t *text, size_t len);

// How many parts we have and how many we need. Both are 0 before the first part.
void ur_progress(const ur_t *ur, uint32_t *have, uint32_t *count);

// The PSBT after UR_COMPLETE. It points into the buffer.
// False if the message is not a single CBOR byte string.
bool ur_psbt(const ur_t *ur, const uint8_t **psbt, size_t *len);
