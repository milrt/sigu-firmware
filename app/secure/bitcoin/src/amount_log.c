// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "amount_log.h"
#include "psa/internal_trusted_storage.h"
#include <stdbool.h>
#include <string.h>

// version u8, then the entries, newest first: tx[16] | amounts[32].
// 16 bytes are enough for tx: a collision only refuses a good transaction.
// For the amounts we keep the full hash, or an attacker could search for a collision.
#define LOG_VERSION 1
#define TX_SIZE 16
#define AMOUNTS_SIZE 32
#define ENTRY_SIZE (TX_SIZE + AMOUNTS_SIZE)
#define AMOUNT_LOG_MAX 10
#define LOG_SIZE_MAX (1 + AMOUNT_LOG_MAX * ENTRY_SIZE)

_Static_assert(LOG_SIZE_MAX <= 512, "CONFIG_TFM_ITS_MAX_ASSET_SIZE");

// One extra byte, to notice a record that is too long.
static uint8_t log_buf[LOG_SIZE_MAX + 1];

static psa_status_t log_read(psa_storage_uid_t uid, size_t *len)
{
    psa_status_t status = psa_its_get(uid, 0, sizeof(log_buf), log_buf, len);

    if (status == PSA_ERROR_DOES_NOT_EXIST) {
        log_buf[0] = LOG_VERSION;
        *len = 1;
        return PSA_SUCCESS;
    }
    if (status == PSA_SUCCESS && (*len == 0 || *len > LOG_SIZE_MAX ||
                                  (*len - 1) % ENTRY_SIZE != 0 || log_buf[0] != LOG_VERSION)) {
        return PSA_ERROR_DATA_INVALID;
    }
    return status;
}

psa_status_t amount_log_note(psa_storage_uid_t uid, const uint8_t tx[32], const uint8_t amounts[32])
{
    uint8_t *first = &log_buf[1];
    size_t len = 0;
    psa_status_t status = log_read(uid, &len);

    if (status != PSA_SUCCESS) {
        return status;
    }
    for (size_t at = 1; at < len; at += ENTRY_SIZE) {
        if (memcmp(&log_buf[at], tx, TX_SIZE) == 0) {
            bool same = memcmp(&log_buf[at + TX_SIZE], amounts, AMOUNTS_SIZE) == 0;

            return same ? PSA_SUCCESS : PSA_ERROR_NOT_PERMITTED;
        }
    }

    if (len == LOG_SIZE_MAX) {
        len -= ENTRY_SIZE;
    }
    memmove(first + ENTRY_SIZE, first, len - 1);
    memcpy(first, tx, TX_SIZE);
    memcpy(first + TX_SIZE, amounts, AMOUNTS_SIZE);
    return psa_its_set(uid, len + ENTRY_SIZE, log_buf, PSA_STORAGE_FLAG_NONE);
}
