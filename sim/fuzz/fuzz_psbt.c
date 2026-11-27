// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Tests the PSBT parser with bytes from the card.
// If a PSBT parses, writing it must give the same bytes.
// Its unsigned tx goes through psbt_tx_create_from_bin(), like in psbt_sign().
// After each free, psbt_heap must be empty again,
// because a leak would fill the 8 KiB heap of the device.

#include "bitcoin/psbt.h"
#include "bitcoin/psbt_tx.h"
#include "psbt_heap.h"
#include "shared/bitcoin_service_defs.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static void check_heap_empty(void)
{
    if (psbt_heap.used != 0) {
        abort();
    }
}

static void check_tx(psbt_t *psbt)
{
    psbt_kv_t *kv = psbt_find_kv(&psbt->global, PSBT_GLOBAL_UNSIGNED_TX);
    psbt_tx_t tx;

    if (kv && kv->value_data &&
        psbt_tx_create_from_bin(&tx, kv->value_data, kv->value_data_len) == PSBT_OK) {
        psbt_tx_free(&tx);
    }
}

// The parser keeps every pair in order and only takes canonical compactsizes,
// so the writer gives back the same bytes.
// We can't check with a second parse: a big PSBT doesn't fit twice in the 8 KiB heap.
static void check_round_trip(psbt_t *psbt, const uint8_t *data, size_t size)
{
    static uint8_t out[BITCOIN_PSBT_FILE_MAX];
    size_t out_len = sizeof(out);

    if (psbt_to_bin(psbt, out, &out_len) != PSBT_OK || out_len != size ||
        memcmp(out, data, size) != 0) {
        abort();
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    psbt_t psbt;

    // sdcard.c refuses a larger file before it parses it.
    if (size > BITCOIN_PSBT_FILE_MAX) {
        return -1;
    }
    if (psbt_create_from_bin(&psbt, data, size) == PSBT_OK) {
        check_tx(&psbt);
        check_round_trip(&psbt, data, size);
        psbt_free(&psbt);
    }
    check_heap_empty();
    return 0;
}
