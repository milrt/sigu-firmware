// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Device attestation: the identity key of the chip signs a code that the verify page shows.
// The page checks the signature and looks up the key in its list of units.
// So only the phone can say if a device is genuine. Panel only, there is no opcode for it.

#pragma once

#include <psa/crypto.h>
#include <stddef.h>
#include <stdint.h>

#define ATTEST_CODE_LEN 6

// Uncompressed: 0x04, x, y. WebCrypto accepts this format directly.
#define ATTEST_PUBKEY_SIZE 65
#define ATTEST_SIG_SIZE 64

// The content of the QR code: version u8 (1), the public key, the signature r || s.
#define ATTEST_SIZE (1 + ATTEST_PUBKEY_SIZE + ATTEST_SIG_SIZE)

// Signs "sigu-attest-1" and the code with ECDSA and SHA-256.
// `code` must be exactly ATTEST_CODE_LEN digits, so that the key never signs anything else.
psa_status_t attest_sign(const char *code, uint8_t out[ATTEST_SIZE]);
