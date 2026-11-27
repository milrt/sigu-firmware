// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Parses the unsigned tx of a PSBT (PSBT_GLOBAL_UNSIGNED_TX) into the records that we send
// to the partition.

#pragma once

#include "psbt_result.h"
#include "shared/tx_records.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t version;
    uint32_t lock_time;
    bitcoin_tx_input_t *inputs; // on psbt_heap
    size_t num_inputs;
    bitcoin_tx_output_t *outputs; // on psbt_heap
    size_t num_outputs;
} psbt_tx_t;

// Parses a tx in the form that BIP174 requires: no witness and empty scriptSigs.
// Refuses a tx without inputs, with an output script over BITCOIN_TX_SCRIPT_MAX_SIZE,
// or with bytes after the locktime. Then there is nothing to free.
psbt_result_t psbt_tx_create_from_bin(psbt_tx_t *tx, const uint8_t *data, size_t data_len);
void psbt_tx_free(psbt_tx_t *tx);
