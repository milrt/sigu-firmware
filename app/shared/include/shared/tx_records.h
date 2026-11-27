// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The tx records of the ABI as plain structs, and the code that packs them.
// Don't use Zephyr headers here: the partition builds this file too, and it has no sys_get_le32().

#pragma once

#include "bitcoin_service_defs.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t version;
    uint32_t locktime;
    uint32_t num_inputs;
    uint32_t num_outputs;
    uint32_t sighash_type;
} bitcoin_tx_begin_t;

typedef struct {
    uint64_t amount;
    uint8_t script_len;
    uint8_t script[BITCOIN_TX_SCRIPT_MAX_SIZE];
} bitcoin_tx_output_t;

typedef struct {
    uint8_t txid[BITCOIN_TXID_SIZE];
    uint32_t vout;
    uint32_t sequence;
} bitcoin_tx_input_t;

typedef struct {
    uint8_t kind;
    uint64_t amount;
    char address[BITCOIN_ADDRESS_MAX_SIZE]; // empty, except if kind is OUTPUT
} bitcoin_tx_summary_t;

void bitcoin_tx_begin_pack(const bitcoin_tx_begin_t *in, bitcoin_tx_begin_rec_t *out);
void bitcoin_tx_begin_unpack(const bitcoin_tx_begin_rec_t *in, bitcoin_tx_begin_t *out);

// Returns false if script_len is over BITCOIN_TX_SCRIPT_MAX_SIZE.
// This check matters most when unpacking.
// NS chooses that record, so a bad length must never reach a memcpy.
bool bitcoin_tx_output_pack(const bitcoin_tx_output_t *in, bitcoin_tx_output_rec_t *out);
bool bitcoin_tx_output_unpack(const bitcoin_tx_output_rec_t *in, bitcoin_tx_output_t *out);

void bitcoin_tx_input_pack(const bitcoin_tx_input_t *in, bitcoin_tx_input_rec_t *out);
void bitcoin_tx_input_unpack(const bitcoin_tx_input_rec_t *in, bitcoin_tx_input_t *out);

// Little-endian writes, for the commitment hashes, the tx_id and the key storage AAD.
void tx_put_le32(uint8_t *dst, uint32_t value);
void tx_put_le64(uint8_t *dst, uint64_t value);

// Writes satoshis as a BTC string, e.g. 18922 -> "0.00018922".
// It always has 8 decimals, so amounts under each other line up.
// Returns false if the buffer is too small.
bool tx_format_btc(uint64_t sats, char *out, size_t out_size);
