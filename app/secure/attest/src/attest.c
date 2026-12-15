// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "attest/attest.h"
#include "tfm_crypto_defs.h"
#include <stdbool.h>
#include <string.h>

#define VERSION 1
#define PREFIX "sigu-attest-1"
#define PREFIX_LEN (sizeof(PREFIX) - 1)
#define ALG PSA_ALG_ECDSA(PSA_ALG_SHA_256)

static bool code_ok(const char *code)
{
    for (size_t i = 0; i < ATTEST_CODE_LEN; i++) {
        if (code[i] < '0' || code[i] > '9') {
            return false;
        }
    }
    return code[ATTEST_CODE_LEN] == '\0';
}

psa_status_t attest_sign(const char *code, uint8_t out[ATTEST_SIZE])
{
    uint8_t msg[PREFIX_LEN + ATTEST_CODE_LEN];
    uint8_t *pubkey = out + 1;
    uint8_t *sig = pubkey + ATTEST_PUBKEY_SIZE;
    psa_status_t status;
    size_t len = 0;

    if (!code_ok(code)) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    out[0] = VERSION;
    status = psa_export_public_key(TFM_BUILTIN_KEY_ID_IAK, pubkey, ATTEST_PUBKEY_SIZE, &len);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (len != ATTEST_PUBKEY_SIZE || pubkey[0] != 0x04) {
        return PSA_ERROR_GENERIC_ERROR;
    }

    memcpy(msg, PREFIX, PREFIX_LEN);
    memcpy(msg + PREFIX_LEN, code, ATTEST_CODE_LEN);
    status =
        psa_sign_message(TFM_BUILTIN_KEY_ID_IAK, ALG, msg, sizeof(msg), sig, ATTEST_SIG_SIZE, &len);
    if (status != PSA_SUCCESS) {
        return status;
    }
    return len == ATTEST_SIG_SIZE ? PSA_SUCCESS : PSA_ERROR_GENERIC_ERROR;
}
