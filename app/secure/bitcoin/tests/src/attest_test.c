// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Tests the CRACEN identity key, which signs the attestation code.
// It comes from the seed in the KMU, so it stays the same until an ERASEALL,
// and no call can read it out. zephyr/patches/nrf lets this partition sign with it.

#include "shared/test_util.h"
#include "tfm_crypto_defs.h"
#include "tfm_log.h"
#include <stdint.h>

#define ALG PSA_ALG_ECDSA(PSA_ALG_SHA_256)
#define SIG_SIZE 64
// 0x04 and the two coordinates.
#define PUBKEY_SIZE 65

static const uint8_t msg[] = "sigu-attest-1123456";
static const uint8_t other_msg[] = "sigu-attest-1123457";

static void test_pubkey_is_stable(void)
{
    uint8_t a[PUBKEY_SIZE] = {0};
    uint8_t b[PUBKEY_SIZE] = {0};
    size_t len = 0;

    TEST_ASSERT_EQUAL(PSA_SUCCESS,
                      psa_export_public_key(TFM_BUILTIN_KEY_ID_IAK, a, sizeof(a), &len));
    TEST_ASSERT_EQUAL(PUBKEY_SIZE, len);
    TEST_ASSERT_EQUAL(0x04, a[0]);
    TEST_ASSERT_EQUAL(PSA_SUCCESS,
                      psa_export_public_key(TFM_BUILTIN_KEY_ID_IAK, b, sizeof(b), &len));
    TEST_ASSERT_ARRAY_EQUAL(a, b, sizeof(a));

    // Compare this by hand: it must be the same after a restart and different after a recover.
    INFO("Identity key: %02x%02x%02x%02x%02x%02x%02x%02x\n", a[1], a[2], a[3], a[4], a[5], a[6],
         a[7], a[8]);
}

// Verifies with only the public key, like the phone does.
static void test_signature_verifies(void)
{
    psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
    uint8_t pub[PUBKEY_SIZE] = {0};
    uint8_t sig[SIG_SIZE] = {0};
    psa_key_id_t key = PSA_KEY_ID_NULL;
    size_t len = 0;

    TEST_ASSERT_EQUAL(PSA_SUCCESS, psa_sign_message(TFM_BUILTIN_KEY_ID_IAK, ALG, msg, sizeof(msg),
                                                    sig, sizeof(sig), &len));
    TEST_ASSERT_EQUAL(SIG_SIZE, len);
    TEST_ASSERT_EQUAL(PSA_SUCCESS,
                      psa_export_public_key(TFM_BUILTIN_KEY_ID_IAK, pub, sizeof(pub), &len));

    psa_set_key_type(&attr, PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1));
    psa_set_key_bits(&attr, 256);
    psa_set_key_usage_flags(&attr, PSA_KEY_USAGE_VERIFY_MESSAGE);
    psa_set_key_algorithm(&attr, ALG);
    TEST_ASSERT_EQUAL(PSA_SUCCESS, psa_import_key(&attr, pub, sizeof(pub), &key));

    TEST_ASSERT_EQUAL(PSA_SUCCESS,
                      psa_verify_message(key, ALG, msg, sizeof(msg), sig, sizeof(sig)));
    TEST_ASSERT_EQUAL(PSA_ERROR_INVALID_SIGNATURE,
                      psa_verify_message(key, ALG, other_msg, sizeof(other_msg), sig, sizeof(sig)));
    psa_destroy_key(key);
}

// The policy only lets this partition use SIGN_MESSAGE.
static void test_key_stays_in_the_chip(void)
{
    const uint8_t hash[32] = {1};
    uint8_t out[PUBKEY_SIZE];
    size_t len = 0;

    TEST_ASSERT_NOT_EQUAL(PSA_SUCCESS,
                          psa_export_key(TFM_BUILTIN_KEY_ID_IAK, out, sizeof(out), &len));
    TEST_ASSERT_EQUAL(PSA_ERROR_NOT_PERMITTED, psa_sign_hash(TFM_BUILTIN_KEY_ID_IAK, ALG, hash,
                                                             sizeof(hash), out, sizeof(out), &len));
}

void attest_test_run_all(void)
{
    test_pubkey_is_stable();
    test_signature_verifies();
    test_key_stays_in_the_chip();
}
