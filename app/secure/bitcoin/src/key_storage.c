// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "key_storage.h"
#include "shared/hash.h"
#include "shared/mem_util.h"
#include "shared/tx_records.h"
#include <psa/protected_storage.h>
#include <string.h>

#define MAX_FAILS BITCOIN_PIN_TRIES
#define FORMAT_VERSION 1

#define SALT_SIZE 16
#define KEY_SIZE 32
#define IV_SIZE 12
#define TAG_SIZE 16
#define PATTERN_SECRET_SIZE 32
#define PATTERN_DOMAIN "sigu-pattern-1"
#define PATTERN_DOMAIN_LEN (sizeof(PATTERN_DOMAIN) - 1)

// PBKDF2-HMAC-SHA512 iterations for the PIN key.
// One unlock takes about 500 ms on the nRF54L15 (CRACEN). If you change this, measure the time.
#define PIN_KDF_ITERATIONS 10000

// The AAD ties the ciphertext to the format and the UID.
// So nobody can move a blob to the other record, or have it read with a later layout.
// We build it byte by byte, because a struct would also feed its padding to the AEAD.
#define AAD_SIZE 12

typedef struct {
    uint32_t format;
    uint32_t fail_count;
    uint8_t salt[SALT_SIZE];
    uint8_t iv[IV_SIZE];
    uint8_t tag[TAG_SIZE];
    uint8_t ciphertext[sizeof(magic_internet_key_t)];
    uint8_t pattern_secret[PATTERN_SECRET_SIZE];
} key_storage_data_t;

const key_storage_uids_t key_storage_uids_production = {
    .data = 0x10010010UL,
};

// This must never be the same as production.
// The tests store a known blob under a known PIN and wipe it.
// With the production UID, `bitcoin test_secure` would destroy a real wallet.
const key_storage_uids_t key_storage_uids_test = {
    .data = 0x10010020UL,
};

static void make_aad(const key_storage_uids_t *uids, uint8_t aad[AAD_SIZE])
{
    tx_put_le32(&aad[0], FORMAT_VERSION);
    tx_put_le64(&aad[4], (uint64_t)uids->data);
}

// Makes a volatile AES-256-GCM key from the PIN and the salt of the record.
static psa_status_t pin_key(const char *pin, const uint8_t salt[SALT_SIZE], psa_key_usage_t usage,
                            psa_key_id_t *key)
{
    psa_key_attributes_t attributes = PSA_KEY_ATTRIBUTES_INIT;
    uint8_t material[64]; // hash_pbkdf2_hmac_sha512() returns at least one block

    psa_status_t status =
        hash_pbkdf2_hmac_sha512((const uint8_t *)pin, strlen(pin), salt, SALT_SIZE,
                                PIN_KDF_ITERATIONS, material, sizeof(material));
    if (status == PSA_SUCCESS) {
        psa_set_key_type(&attributes, PSA_KEY_TYPE_AES);
        psa_set_key_bits(&attributes, KEY_SIZE * 8);
        psa_set_key_usage_flags(&attributes, usage);
        psa_set_key_algorithm(&attributes, PSA_ALG_GCM);
        psa_set_key_lifetime(&attributes, PSA_KEY_LIFETIME_VOLATILE);
        status = psa_import_key(&attributes, material, KEY_SIZE, key);
    }
    mem_zeroize(material, sizeof(material));
    return status;
}

// GCM puts the tag after the ciphertext, but the record stores them separately.
static psa_status_t seal(const key_storage_uids_t *uids, psa_key_id_t key,
                         const magic_internet_key_t *keys, key_storage_data_t *data)
{
    uint8_t aad[AAD_SIZE];
    uint8_t out[sizeof(data->ciphertext) + TAG_SIZE];
    size_t len = 0;

    make_aad(uids, aad);
    psa_status_t status =
        psa_aead_encrypt(key, PSA_ALG_GCM, data->iv, IV_SIZE, aad, AAD_SIZE, (const uint8_t *)keys,
                         sizeof(*keys), out, sizeof(out), &len);
    if (status == PSA_SUCCESS && len != sizeof(out)) {
        status = PSA_ERROR_GENERIC_ERROR;
    }
    if (status == PSA_SUCCESS) {
        memcpy(data->ciphertext, out, sizeof(data->ciphertext));
        memcpy(data->tag, out + sizeof(data->ciphertext), TAG_SIZE);
    }
    mem_zeroize(out, sizeof(out));
    return status;
}

// On failure `keys` is zeroed, so a wrong PIN leaves no plaintext.
static psa_status_t unseal(const key_storage_uids_t *uids, psa_key_id_t key,
                           const key_storage_data_t *data, magic_internet_key_t *keys)
{
    uint8_t aad[AAD_SIZE];
    uint8_t in[sizeof(data->ciphertext) + TAG_SIZE];
    size_t len = 0;

    make_aad(uids, aad);
    memcpy(in, data->ciphertext, sizeof(data->ciphertext));
    memcpy(in + sizeof(data->ciphertext), data->tag, TAG_SIZE);
    psa_status_t status = psa_aead_decrypt(key, PSA_ALG_GCM, data->iv, IV_SIZE, aad, AAD_SIZE, in,
                                           sizeof(in), (uint8_t *)keys, sizeof(*keys), &len);
    if (status == PSA_SUCCESS && len != sizeof(*keys)) {
        status = PSA_ERROR_DATA_INVALID;
    }
    if (status != PSA_SUCCESS) {
        mem_zeroize(keys, sizeof(*keys));
    }
    mem_zeroize(in, sizeof(in));
    return status;
}

// If a record has the wrong size or format, it is not a wallet that this app can use.
// That returns PSA_ERROR_DATA_INVALID, never "no wallet here".
static psa_status_t load_ps_data(const key_storage_uids_t *uids, key_storage_data_t *data)
{
    // psa_ps_get() only returns as much as we ask for,
    // so we would still get a full struct from a larger record.
    // We can only notice that with get_info().
    struct psa_storage_info_t info;
    psa_status_t status = psa_ps_get_info(uids->data, &info);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (info.size != sizeof(*data)) {
        return PSA_ERROR_DATA_INVALID;
    }

    size_t bytes_read = 0;
    status = psa_ps_get(uids->data, 0, sizeof(*data), data, &bytes_read);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (bytes_read != sizeof(*data) || data->format != FORMAT_VERSION) {
        return PSA_ERROR_DATA_INVALID;
    }
    return PSA_SUCCESS;
}

static psa_status_t store_ps_data(const key_storage_uids_t *uids, const key_storage_data_t *data)
{
    return psa_ps_set(uids->data, sizeof(*data), data, PSA_STORAGE_FLAG_NONE);
}

// Returns PSA_SUCCESS only if PS holds `fail_count` and it is still within the limit.
static psa_status_t counted(const key_storage_uids_t *uids, uint32_t fail_count)
{
    key_storage_data_t again;
    psa_status_t status = load_ps_data(uids, &again);

    if (status == PSA_SUCCESS && (again.fail_count != fail_count || again.fail_count > MAX_FAILS)) {
        status = PSA_ERROR_STORAGE_FAILURE;
    }
    mem_zeroize(&again, sizeof(again));
    return status;
}

// The record and the count of the last pattern view.
// The view has already counted the attempt for the next load.
// That load uses the count only if PS still holds it.
// After a restart we don't know it anymore, so the load counts again, which is safe.
static const key_storage_uids_t *viewed_uids;
static uint32_t viewed_count;

// Counts one attempt in `data` and in PS, and reads the count back.
// If the record is already at the limit, it removes the record and returns PSA_ERROR_NOT_PERMITTED.
static psa_status_t count_attempt(const key_storage_uids_t *uids, key_storage_data_t *data)
{
    // If we lost power during a wipe, the record is still there but at the limit. Wipe it now.
    if (data->fail_count >= MAX_FAILS) {
        psa_ps_remove(uids->data);
        return PSA_ERROR_NOT_PERMITTED;
    }

    // Count first, then check the PIN.
    // If we counted after the check, a power cut between the two would lose the attempt.
    // Then an attacker could guess as often as they want.
    data->fail_count++;
    // Check the limit again, so that skipping one branch above gives no extra guess.
    // It is volatile, or the compiler would remove this check as always false.
    volatile uint32_t count = data->fail_count;
    if (count > MAX_FAILS || count == 0) {
        return PSA_ERROR_NOT_PERMITTED;
    }
    psa_status_t status = store_ps_data(uids, data);
    if (status != PSA_SUCCESS) {
        return status;
    }
    // Read the count back, so that a glitch on the store or on its status gives no free guess.
    // It is volatile, so if the call is skipped, the PSA_SUCCESS of the store can't still be there.
    volatile psa_status_t count_ok = PSA_ERROR_GENERIC_ERROR;
    count_ok = counted(uids, data->fail_count);
    if (count_ok != PSA_SUCCESS) {
        return PSA_ERROR_STORAGE_FAILURE;
    }
    return PSA_SUCCESS;
}

// Returns the count that a pattern view left for this load, or 0. It can only be taken once.
static uint32_t take_view(const key_storage_uids_t *uids)
{
    uint32_t count = viewed_uids == uids ? viewed_count : 0;

    viewed_uids = NULL;
    viewed_count = 0;
    return count;
}

// Checks that the first KEY_STORAGE_PATTERN_PREFIX_LEN chars are digits.
// It also stops at a NUL, because that is not a digit.
static bool prefix_ok(const char *digits)
{
    for (size_t i = 0; i < KEY_STORAGE_PATTERN_PREFIX_LEN; i++) {
        if (digits[i] < '0' || digits[i] > '9') {
            return false;
        }
    }
    return true;
}

static psa_status_t pattern_mac(const uint8_t secret[PATTERN_SECRET_SIZE], const char *digits,
                                uint8_t mac[KEY_STORAGE_PATTERN_MAC_SIZE])
{
    uint8_t msg[PATTERN_DOMAIN_LEN + KEY_STORAGE_PATTERN_PREFIX_LEN];
    psa_status_t status;

    if (!prefix_ok(digits)) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    memcpy(msg, PATTERN_DOMAIN, PATTERN_DOMAIN_LEN);
    memcpy(msg + PATTERN_DOMAIN_LEN, digits, KEY_STORAGE_PATTERN_PREFIX_LEN);
    status = hash_hmac_sha512(secret, PATTERN_SECRET_SIZE, msg, sizeof(msg), mac,
                              KEY_STORAGE_PATTERN_MAC_SIZE);
    mem_zeroize(msg, sizeof(msg));
    return status;
}

// Only key_storage_store() writes these values.
// But this is the first place where we would notice a corrupt or foreign record,
// and bip39 uses entropy_size as a length.
static bool keys_are_sane(const magic_internet_key_t *keys)
{
    return keys->version == 1 && keys->entropy_size >= BITCOIN_ENTROPY_MIN_SIZE &&
           keys->entropy_size <= BITCOIN_ENTROPY_MAX_SIZE && (keys->entropy_size % 4) == 0;
}

psa_status_t key_storage_store(const key_storage_uids_t *uids, const magic_internet_key_t *keys,
                               const char *pin, uint8_t mac[KEY_STORAGE_PATTERN_MAC_SIZE])
{
    if (!uids || !keys || !pin || pin[0] == '\0') {
        return PSA_ERROR_INVALID_ARGUMENT;
    }

    bool exists = false;
    psa_status_t status = key_storage_exists(uids, &exists);
    if (status != PSA_SUCCESS) {
        return status;
    }
    if (exists) {
        return PSA_ERROR_ALREADY_EXISTS;
    }

    key_storage_data_t data = {.format = FORMAT_VERSION, .fail_count = 0};
    psa_key_id_t key;

    status = psa_generate_random(data.salt, SALT_SIZE);
    if (status == PSA_SUCCESS) {
        status = psa_generate_random(data.iv, IV_SIZE);
    }
    if (status == PSA_SUCCESS) {
        status = psa_generate_random(data.pattern_secret, PATTERN_SECRET_SIZE);
    }
    // Do this before the store.
    // If the MAC failed after it, there would be a wallet, but setup would say it was not saved.
    if (status == PSA_SUCCESS && mac) {
        status = pattern_mac(data.pattern_secret, pin, mac);
    }
    if (status == PSA_SUCCESS) {
        status = pin_key(pin, data.salt, PSA_KEY_USAGE_ENCRYPT, &key);
    }
    if (status == PSA_SUCCESS) {
        status = seal(uids, key, keys, &data);
        psa_destroy_key(key);
    }
    // Store everything in one write, so that the wallet and its fail count always match.
    if (status == PSA_SUCCESS) {
        status = store_ps_data(uids, &data);
    }
    if (status != PSA_SUCCESS && mac) {
        mem_zeroize(mac, KEY_STORAGE_PATTERN_MAC_SIZE);
    }
    mem_zeroize(&data, sizeof(data));
    return status;
}

psa_status_t key_storage_load(const key_storage_uids_t *uids, const char *pin,
                              magic_internet_key_t *keys)
{
    if (!uids || !pin || !keys || pin[0] == '\0') {
        return PSA_ERROR_INVALID_ARGUMENT;
    }

    key_storage_data_t data;
    psa_key_id_t key;
    volatile uint32_t viewed = take_view(uids);
    psa_status_t status = load_ps_data(uids, &data);
    if (status != PSA_SUCCESS) {
        goto cleanup;
    }

    if (viewed != 0 && data.fail_count == viewed) {
        // A pattern view has already counted this attempt, and PS still holds that count.
        // We do both checks again, so that skipping one branch gives no uncounted guess.
        volatile psa_status_t count_ok = PSA_ERROR_GENERIC_ERROR;
        if (viewed == 0 || data.fail_count != viewed) {
            status = PSA_ERROR_NOT_PERMITTED;
            goto cleanup;
        }
        count_ok = counted(uids, data.fail_count);
        if (count_ok != PSA_SUCCESS) {
            status = PSA_ERROR_STORAGE_FAILURE;
            goto cleanup;
        }
    } else {
        status = count_attempt(uids, &data);
        if (status != PSA_SUCCESS) {
            goto cleanup;
        }
    }

    status = pin_key(pin, data.salt, PSA_KEY_USAGE_DECRYPT, &key);
    if (status != PSA_SUCCESS) {
        goto cleanup;
    }
    status = unseal(uids, key, &data, keys);
    psa_destroy_key(key);

    if (status == PSA_SUCCESS) {
        if (!keys_are_sane(keys)) {
            mem_zeroize(keys, sizeof(*keys));
            status = PSA_ERROR_DATA_INVALID;
            goto cleanup;
        }
        // We don't check this on purpose.
        // If it fails, the attempt just stays counted, which is safe. The PIN was right.
        data.fail_count = 0;
        (void)store_ps_data(uids, &data);
    } else if (status == PSA_ERROR_INVALID_SIGNATURE && data.fail_count >= MAX_FAILS) {
        psa_ps_remove(uids->data);
    }

cleanup:
    mem_zeroize(&data, sizeof(data));
    return status;
}

psa_status_t key_storage_pattern(const key_storage_uids_t *uids, const char *prefix,
                                 uint8_t mac[KEY_STORAGE_PATTERN_MAC_SIZE])
{
    if (!uids || !prefix || !mac || !prefix_ok(prefix)) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }

    key_storage_data_t data;
    psa_status_t status = load_ps_data(uids, &data);
    if (status == PSA_SUCCESS) {
        status = count_attempt(uids, &data);
    }
    if (status == PSA_SUCCESS) {
        status = pattern_mac(data.pattern_secret, prefix, mac);
    }
    if (status == PSA_SUCCESS) {
        viewed_uids = uids;
        viewed_count = data.fail_count;
    }
    mem_zeroize(&data, sizeof(data));
    return status;
}

psa_status_t key_storage_get_attempts_remaining(const key_storage_uids_t *uids, uint32_t *out)
{
    if (!uids || !out) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }

    key_storage_data_t data;
    psa_status_t status = load_ps_data(uids, &data);
    if (status == PSA_SUCCESS) {
        // A count past the limit means that a wipe was interrupted.
        // There are no tries left then, not a negative number.
        *out = data.fail_count < MAX_FAILS ? MAX_FAILS - data.fail_count : 0;
    }
    mem_zeroize(&data, sizeof(data));
    return status;
}

psa_status_t key_storage_exists(const key_storage_uids_t *uids, bool *exists)
{
    if (!uids || !exists) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }

    key_storage_data_t data;
    psa_status_t status = load_ps_data(uids, &data);
    mem_zeroize(&data, sizeof(data));

    if (status == PSA_ERROR_DOES_NOT_EXIST) {
        *exists = false;
        return PSA_SUCCESS;
    }
    if (status == PSA_SUCCESS) {
        *exists = true;
    }
    return status;
}

psa_status_t key_storage_wipe(const key_storage_uids_t *uids)
{
    if (!uids) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }
    return psa_ps_remove(uids->data);
}

psa_status_t key_storage_wipe_unreadable(const key_storage_uids_t *uids)
{
    if (!uids) {
        return PSA_ERROR_INVALID_ARGUMENT;
    }

    // Check the format here, so that no caller can skip it.
    key_storage_data_t data;
    psa_status_t status = load_ps_data(uids, &data);
    mem_zeroize(&data, sizeof(data));

    if (status == PSA_SUCCESS) {
        return PSA_ERROR_BAD_STATE;
    }
    if (status != PSA_ERROR_DATA_INVALID) {
        return status;
    }
    return psa_ps_remove(uids->data);
}
