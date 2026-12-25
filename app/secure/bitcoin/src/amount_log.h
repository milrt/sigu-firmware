// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Protects against the segwit fee attack (CVE-2020-14199) when NS sends no previous transactions.
//
// A signature is only valid if the amount of its own input is right.
// It says nothing about the other inputs.
// So NS could get the same transaction signed twice and lie about a different input each time.
// Both reviews show a small fee. But one good signature from each round
// makes a valid transaction with a huge fee.
//
// To stop this, we remember the amounts of each such transaction and never sign it with other ones.
// This is stored in ITS, because NS can restart the chip between the two rounds.
//
// We keep the last AMOUNT_LOG_MAX transactions.
// To push one out, NS needs the user to approve that many others.

#pragma once

#include <psa/crypto.h>
#include <psa/storage_common.h>
#include <stdint.h>

// Call this before signing, and don't sign if it fails. Both hashes are SHA-256.
// Returns PSA_ERROR_NOT_PERMITTED if we signed `tx` before with other amounts.
// It also fails if the record is unreadable.
psa_status_t amount_log_note(psa_storage_uid_t uid, const uint8_t tx[32],
                             const uint8_t amounts[32]);
