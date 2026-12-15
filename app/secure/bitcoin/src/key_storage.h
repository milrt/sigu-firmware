// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The wallet record in Protected Storage. What keeps the seed secret:
//
// - PS. PSA_STORAGE_FLAG_NONE asks it for confidentiality and replay protection.
//   PS encrypts every object under a key it derives from the HUK.
//   All device binding comes from there, because this partition cannot reach the HUK.
// - The PIN, which wraps the seed inside that object with AES-256-GCM.
//   It is the only secret input to the wrapping key, so each guess costs one PBKDF2-HMAC-SHA512.
//   Against an attacker who has both the flash and the PS key,
//   the fail count is the real limit, not the KDF.
//
// So the fail count is outside the AEAD: it must change on a wrong PIN, when no key can be derived.
// Only PS authenticates it.
// The pattern secret is outside it too: the anti-phishing pattern needs it before the PIN is in.
// PS rollback protection uses NV counters in the tfm_otp_partition RRAM region, not fuses.
// An attacker who can write that region directly can restore an older count.
// An application RoT cannot reach any OTP counter.

#pragma once

#include <psa/crypto.h>
#include <psa/storage_common.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The pattern MAC: HMAC-SHA512 with the record's pattern secret of "sigu-pattern-1" and the
// first KEY_STORAGE_PATTERN_PREFIX_LEN PIN digits.
#define KEY_STORAGE_PATTERN_PREFIX_LEN 4
#define KEY_STORAGE_PATTERN_MAC_SIZE 64

// BIP39 entropy: 12 to 24 words.
#define BITCOIN_ENTROPY_MIN_SIZE 16
#define BITCOIN_ENTROPY_MAX_SIZE 32

// The plaintext of the record. It is stored as it is, so a change to it is a format change.
typedef struct {
    uint32_t version;
    size_t entropy_size;
    uint8_t entropy[32];
    uint8_t reserved[128];
} magic_internet_key_t;

// Which PS record a call works on,
// so the self-tests use the real store without touching the user's wallet.
// One member only, because the fail count is in the record it guards.
typedef struct {
    psa_storage_uid_t data;
} key_storage_uids_t;

extern const key_storage_uids_t key_storage_uids_production;
extern const key_storage_uids_t key_storage_uids_test;

// Stores `keys` under `pin` in a new record, with a new random pattern secret.
// PSA_ERROR_ALREADY_EXISTS if there is one,
// and the error of key_storage_exists() if it cannot tell, so no store replaces a record.
// With `mac`, it gets the pattern MAC of the first PIN digits before the store, so setup shows
// the pattern without counting a try. PSA_ERROR_INVALID_ARGUMENT if they are not digits.
psa_status_t key_storage_store(const key_storage_uids_t *uids, const magic_internet_key_t *keys,
                               const char *pin, uint8_t mac[KEY_STORAGE_PATTERN_MAC_SIZE]);

// Counts an attempt before it checks `pin`, and a right PIN resets the count.
// After key_storage_pattern() the attempt is already counted, and it is not counted again.
// PSA_ERROR_INVALID_SIGNATURE for a wrong PIN, and the last one removes the record.
// PSA_ERROR_NOT_PERMITTED for a record already at the limit, which it removes too.
psa_status_t key_storage_load(const key_storage_uids_t *uids, const char *pin,
                              magic_internet_key_t *keys);

// The anti-phishing pattern: counts an attempt first, as a load does, then the pattern MAC of
// the first KEY_STORAGE_PATTERN_PREFIX_LEN digits of `prefix`.
// The view starts the PIN attempt, so a thief gets as many views as wrong PINs.
// PSA_ERROR_INVALID_ARGUMENT, with no count, if they are not digits.
psa_status_t key_storage_pattern(const key_storage_uids_t *uids, const char *prefix,
                                 uint8_t mac[KEY_STORAGE_PATTERN_MAC_SIZE]);

// Wrong PINs left before the record is removed. Only a right PIN resets it.
// There is no reset call, on purpose.
psa_status_t key_storage_get_attempts_remaining(const key_storage_uids_t *uids, uint32_t *out);

// `*exists` is false only for no record.
// PSA_ERROR_DATA_INVALID for a record this app cannot read (wrong size or format):
// it may be a real wallet in a newer format.
psa_status_t key_storage_exists(const key_storage_uids_t *uids, bool *exists);

psa_status_t key_storage_wipe(const key_storage_uids_t *uids);

// Removes the record only if it is unreadable.
// PSA_ERROR_BAD_STATE for a readable one,
// so no caller can remove a readable wallet without its PIN.
psa_status_t key_storage_wipe_unreadable(const key_storage_uids_t *uids);
