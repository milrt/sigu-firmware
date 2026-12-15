// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The host has no CRACEN identity key.
// This one is random and new on every start,
// with the same policy that zephyr/patches/nrf gives the partition on the device.
// It can never be in verify/units.js, so a sim can't pretend to be a device.

#include "tfm_crypto_defs.h"

psa_key_id_t sim_identity_key(void)
{
    static psa_key_id_t key = PSA_KEY_ID_NULL;
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;

    if (key != PSA_KEY_ID_NULL) {
        return key;
    }
    psa_set_key_type(&attr, PSA_KEY_TYPE_ECC_KEY_PAIR(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attr, 256);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_SIGN_MESSAGE);
    psa_set_key_algorithm(&attr, PSA_ALG_ECDSA(PSA_ALG_SHA_256));
    if (psa_generate_key(&attr, &key) != PSA_SUCCESS) {
        key = PSA_KEY_ID_NULL;
    }
    return key;
}
