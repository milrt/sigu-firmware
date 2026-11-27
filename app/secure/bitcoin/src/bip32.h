// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// BIP32 in the partition: the master key from a seed, private derivation along a path,
// and the xpub. The partition can't encode an xprv and doesn't decode extended keys.
//
// All paths go through one parser. It accepts "m", or "m" and up to BIP32_MAX_DEPTH components.
// Each one is "/", decimal digits below 2^31, and an optional ', h or H for hardened.
// Anything else returns PSA_ERROR_INVALID_ARGUMENT.
// So if we can read a network or an account from a path, we can also derive a key from it.

#pragma once

#include <psa/crypto.h>
#include <stddef.h>
#include <stdint.h>

#define BIP32_MAX_SERIALIZED_SIZE 113 // a base58 xpub with its NUL fits in here
#define BIP32_FINGERPRINT_SIZE 4
#define BIP32_MAX_PATH_LENGTH 256
#define BIP32_MAX_DEPTH 10
#define BIP32_HARDENED 0x80000000

// We use BIP32's own version bytes and not SLIP-132.
// The partition only signs P2WPKH, and the descriptor around the xpub gives the script type.
#define BIP32_MAINNET_PUB_VERSION 0x0488B21E
#define BIP32_TESTNET_PUB_VERSION 0x043587CF

typedef struct {
    uint8_t private_key[32];
    uint8_t chain_code[32];
    uint8_t depth;
    uint32_t child_number;
    uint8_t parent_fingerprint[BIP32_FINGERPRINT_SIZE];
} bip32_extended_privkey_t;

typedef struct {
    uint8_t pubkey[33];
    uint8_t chain_code[32];
    uint8_t depth;
    uint32_t child_number;
    uint8_t parent_fingerprint[BIP32_FINGERPRINT_SIZE];
} bip32_extended_pubkey_t;

typedef struct {
    uint32_t coin_type;
    uint32_t account;
    uint32_t chain;
    uint32_t index;
} bip32_bip84_path_t;

// Makes the master key from a seed of 16 to 64 bytes.
psa_status_t bip32_seed_to_master_privkey(const uint8_t *seed, size_t seed_size,
                                          bip32_extended_privkey_t *master_key);

// Derives `path_str` from `parent_key`. "m" gives a copy of it.
// `derived_key` may be the same struct as `parent_key`. On failure `derived_key` is zeroed.
// But if it is `parent_key`, it doesn't change.
psa_status_t bip32_extended_privkey_derive_from_path(const bip32_extended_privkey_t *parent_key,
                                                     const char *path_str,
                                                     bip32_extended_privkey_t *derived_key);

// Returns the public half of `privkey`, with the same chain code, depth,
// child number and parent fingerprint.
psa_status_t bip32_extended_pubkey_from_privkey(const bip32_extended_privkey_t *privkey,
                                                bip32_extended_pubkey_t *out_pubkey);

// Writes `key` as a base58check xpub with `version`.
// `*output_size` is the buffer size on input (at least BIP32_MAX_SERIALIZED_SIZE),
// and the string size with its NUL on output.
psa_status_t bip32_extended_pubkey_serialize(const bip32_extended_pubkey_t *key, uint32_t version,
                                             char *output, size_t *output_size);

// Returns the fingerprint of `key` itself: the first 4 bytes of hash160(pubkey).
psa_status_t bip32_extended_pubkey_get_fingerprint(const bip32_extended_pubkey_t *key,
                                                   uint8_t *fingerprint);

// Returns the BIP44 coin type: the second component without the hardened bit.
// If the path is too short, it returns PSA_ERROR_DOES_NOT_EXIST.
// If the component is not hardened, it returns PSA_ERROR_NOT_SUPPORTED.
// It doesn't check the purpose.
psa_status_t bip32_path_coin_type(const char *path_str, uint32_t *out);

// Returns the BIP44 purpose: the first component with its hardened bit, so 84 never counts as 84'.
// For "m" it returns PSA_ERROR_DOES_NOT_EXIST.
psa_status_t bip32_path_purpose(const char *path_str, uint32_t *out);

// Parses m/84'/c'/a'/chain/index. c and a must be hardened, chain and index must not.
// The values come without the hardened bit. Any other path returns PSA_ERROR_NOT_SUPPORTED.
psa_status_t bip32_path_bip84(const char *path_str, bip32_bip84_path_t *out);
