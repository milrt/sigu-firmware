// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The wallet record in Protected Storage. Two things keep the seed secret:
//
// - PS. With PSA_STORAGE_FLAG_NONE it gives us confidentiality and replay protection.
//   It encrypts every object with a key that it derives from the HUK.
//   Only this ties the record to the device, because this partition can't access the HUK.
// - The PIN. It encrypts the seed inside that object with AES-256-GCM.
//   It is the only secret input for that key, so each guess costs one PBKDF2-HMAC-SHA512.
//   If an attacker has both the flash and the PS key, the real limit is the fail count,
//   not the KDF.
//
// The fail count is not protected by the AEAD, because we must change it on a wrong PIN,
// and then we can't derive the key. Only PS authenticates it.
// The pattern secret is outside too,
// because we need it for the anti-phishing pattern before the PIN is complete.
// For its rollback protection, PS uses NV counters in the tfm_otp_partition region of RRAM,
// not fuses. An attacker who can write that region directly can restore an older count.
// An application RoT can't use any OTP counter.

#pragma once

#include <psa/crypto.h>
#include <psa/storage_common.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The pattern MAC: an HMAC-SHA512 over "sigu-pattern-1"
// and the first KEY_STORAGE_PATTERN_PREFIX_LEN PIN digits.
// The key is the pattern secret of the record.
#define KEY_STORAGE_PATTERN_PREFIX_LEN 4
#define KEY_STORAGE_PATTERN_MAC_SIZE 64

// BIP39 entropy for 12 to 24 words.
#define BITCOIN_ENTROPY_MIN_SIZE 16
#define BITCOIN_ENTROPY_MAX_SIZE 32

// The plaintext of the record.
// We store the struct directly, so if you change it, the format changes.
typedef struct {
    uint32_t version;
    size_t entropy_size;
    uint8_t entropy[32];
    uint8_t reserved[128];
} magic_internet_key_t;

// The PS record that a call works on.
// So the self-tests can use the real store without touching the user's wallet.
// It has only one member, because the fail count is inside the record that it protects.
typedef struct {
    psa_storage_uid_t data;
} key_storage_uids_t;

extern const key_storage_uids_t key_storage_uids_production;
extern const key_storage_uids_t key_storage_uids_test;

// Stores `keys` under `pin` in a new record, with a new random pattern secret.
// It never replaces a record: if there is one, it returns PSA_ERROR_ALREADY_EXISTS,
// and if it can't tell, the error of key_storage_exists().
// If `mac` is set, it gets the pattern MAC of the first PIN digits before the store.
// So setup can show the pattern without counting a try.
// If these are not digits, it returns PSA_ERROR_INVALID_ARGUMENT.
psa_status_t key_storage_store(const key_storage_uids_t *uids, const magic_internet_key_t *keys,
                               const char *pin, uint8_t mac[KEY_STORAGE_PATTERN_MAC_SIZE]);

// Counts an attempt before it checks `pin`. A right PIN resets the count.
// After key_storage_pattern() the attempt is already counted, so it isn't counted again.
// A wrong PIN returns PSA_ERROR_INVALID_SIGNATURE, and the last one removes the record.
// If the record is already at the limit,
// it returns PSA_ERROR_NOT_PERMITTED and removes the record too.
psa_status_t key_storage_load(const key_storage_uids_t *uids, const char *pin,
                              magic_internet_key_t *keys);

// For the anti-phishing pattern. First it counts an attempt, like a load does.
// Then it returns the pattern MAC of the first KEY_STORAGE_PATTERN_PREFIX_LEN digits of `prefix`.
// A view is the start of a PIN attempt, so a thief can't see more patterns than they can try PINs.
// If these are not digits, it returns PSA_ERROR_INVALID_ARGUMENT and doesn't count.
psa_status_t key_storage_pattern(const key_storage_uids_t *uids, const char *prefix,
                                 uint8_t mac[KEY_STORAGE_PATTERN_MAC_SIZE]);

// How many wrong PINs are left before the record is removed. Only a right PIN resets this.
// There is no reset call, on purpose.
psa_status_t key_storage_get_attempts_remaining(const key_storage_uids_t *uids, uint32_t *out);

// `*exists` is false only if there is no record.
// If this app can't read the record (wrong size or format), it returns PSA_ERROR_DATA_INVALID,
// because it may be a real wallet in a newer format.
psa_status_t key_storage_exists(const key_storage_uids_t *uids, bool *exists);

psa_status_t key_storage_wipe(const key_storage_uids_t *uids);

// Removes the record only if this app can't read it.
// If it is readable, it returns PSA_ERROR_BAD_STATE.
// So no caller can remove a readable wallet without its PIN.
psa_status_t key_storage_wipe_unreadable(const key_storage_uids_t *uids);
