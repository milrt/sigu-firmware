// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The output scripts that the partition builds, recognizes and shows.

#pragma once

#include "shared/bitcoin_service_defs.h"
#include <psa/crypto.h>
#include <stdbool.h>
#include <stdint.h>

#define SCRIPT_P2WPKH_SIZE 22
#define SCRIPT_P2WSH_SIZE 34
#define SCRIPT_P2TR_SIZE 34
#define SCRIPT_P2PKH_SIZE 25
#define SCRIPT_P2SH_SIZE 23
#define SCRIPT_CODE_P2WPKH_SIZE 25

typedef enum {
    SCRIPT_KIND_UNKNOWN = 0,
    SCRIPT_KIND_P2WPKH,
    SCRIPT_KIND_P2WSH,
    SCRIPT_KIND_P2TR,
    SCRIPT_KIND_P2PKH,
    SCRIPT_KIND_P2SH,
} script_kind_t;

// Builds the P2WPKH scriptPubKey of a compressed pubkey: OP_0 <hash160(pubkey)>.
// We build it from a key that we derived ourselves, and compare the bytes.
// So we check a change output and don't just believe it.
psa_status_t script_p2wpkh_from_pubkey(const uint8_t pubkey[BITCOIN_PUBKEY_SIZE],
                                       uint8_t out[SCRIPT_P2WPKH_SIZE]);

// Builds the BIP143 scriptCode of a P2WPKH input:
// OP_DUP OP_HASH160 <hash160(pubkey)> OP_EQUALVERIFY OP_CHECKSIG.
psa_status_t script_code_p2wpkh_from_pubkey(const uint8_t pubkey[BITCOIN_PUBKEY_SIZE],
                                            uint8_t out[SCRIPT_CODE_P2WPKH_SIZE]);

script_kind_t script_classify(const uint8_t *script, size_t script_len);

// Returns the address of a scriptPubKey: base58 for P2PKH and P2SH, bech32 or bech32m for segwit.
// `coin_type` is the BIP44 value from a path that the partition parsed (0 is mainnet,
// everything else testnet). So NS can never set the network.
// Any other script returns PSA_ERROR_NOT_SUPPORTED, because the user couldn't check it.
// `out_size` must be at least BITCOIN_ADDRESS_MAX_SIZE.
psa_status_t script_to_address(const uint8_t *script, size_t script_len, uint32_t coin_type,
                               char *out, size_t out_size);
