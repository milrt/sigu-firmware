// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The BIP143 (segwit v0) signature hash. The partition builds it itself.
// If NS sent the digest, nothing that we check or show would be tied to the signature,
// and the approval would mean nothing.
//
// BIP143 also commits to the amount of the input.
// With a wrong amount, the signature is not valid for the real UTXO.
// So either the fee on the panel is right, or nobody can broadcast the tx.
// Legacy inputs don't commit to the amount, so the partition doesn't sign them.

#pragma once

#include "shared/tx_records.h"
#include <psa/crypto.h>
#include <stdint.h>

typedef struct {
    uint32_t version;
    const uint8_t *hash_prevouts; // 32
    const uint8_t *hash_sequence; // 32
    const uint8_t *txid;          // 32 bytes, from the outpoint of this input
    uint32_t vout;
    const uint8_t *script_code;
    size_t script_code_len;
    uint64_t amount;
    uint32_t sequence;
    const uint8_t *hash_outputs; // 32
    uint32_t locktime;
    uint32_t sighash_type;
} sighash_bip143_params_t;

// Returns the sighash of a P2WPKH input with SIGHASH_ALL.
// Any other scriptCode or type returns PSA_ERROR_INVALID_ARGUMENT.
psa_status_t sighash_bip143(const sighash_bip143_params_t *params, uint8_t out32[32]);
