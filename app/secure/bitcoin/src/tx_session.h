// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The signing session of one transaction.
//
// NS sends amounts, scripts, outpoints and paths.
// The partition itself derives every key, rebuilds every script,
// and computes the commitment hashes, the BIP143 preimages and the summary.
//
// An input amount comes from the prev tx. We hash that tx, and its txid must match the outpoint.
// Some wallets (BlueWallet) don't send the prev tx, and we only have the amount NS claims.
// amount_log.h explains why that is a problem with several inputs, and what we do about it.
//
// The review screen only uses tx_session_get_summary() and tx_session_get_details(),
// so it shows the numbers that the signature commits to.
// The approve press proves that a human pressed a key that only the partition can read.
// It doesn't prove that they read the screen.
//
// We hash the outputs into hash_outputs as they arrive,
// and only keep the external ones for the review.
// We keep all inputs, because we build each BIP143 preimage after the approval.
//
//   IDLE --begin--> COLLECT_OUTPUTS --last output--> COLLECT_INPUTS --last input--> READY
//   READY --confirm--> AWAITING_USER --approve--> APPROVED --sign_input, once per input
//
// Abort resets the session to IDLE.
// A begin, output, input, confirm, poll or sign in the wrong order fails and resets it too.
// So a caller can't search for a state that skips the approval.

#pragma once

#include "bip32.h"
#include "bitcoin/bitcoin_core.h"
#include "shared/hash.h"
#include "shared/tx_records.h"
#include <psa/crypto.h>
#include <stdbool.h>

typedef enum {
    TX_STATE_IDLE = 0,
    TX_STATE_COLLECT_OUTPUTS,
    TX_STATE_COLLECT_INPUTS,
    TX_STATE_READY,
    TX_STATE_AWAITING_USER,
    TX_STATE_APPROVED,
} tx_state_t;

// Where an approval may come from.
// The static initializer of the session sets this, and it never changes.
// BUTTON is 0, so a zeroed value still needs a key press.
typedef enum {
    APPROVAL_BUTTON = 0,
    APPROVAL_PROGRAMMATIC,
} approval_source_t;

// What we keep of an input until it is signed.
typedef struct {
    bitcoin_tx_input_t in;
    uint64_t amount;
} tx_input_row_t;

typedef struct {
    tx_state_t state;

    // These come from begin.
    uint32_t version;
    uint32_t locktime;
    uint32_t sighash_type;
    uint32_t num_inputs;
    uint32_t num_outputs;

    uint32_t inputs_seen;
    uint32_t outputs_seen;
    uint64_t total_in;
    uint64_t total_out;
    uint64_t change_total;

    tx_input_row_t inputs[BITCOIN_TX_MAX_INPUTS];
    // The first BITCOIN_TX_MAX_SHOWN_OUTPUTS external outputs.
    // If a tx has more, confirm refuses it.
    bitcoin_tx_output_t shown[BITCOIN_TX_MAX_SHOWN_OUTPUTS];
    uint32_t external_count;

    hash_sha256_stream_t outputs_stream;
    uint8_t hash_prevouts[32];
    uint8_t hash_sequence[32];
    uint8_t hash_outputs[32];

    bool claimed;             // at least one input came without its prev tx
    uint8_t hash_amounts[32]; // of all inputs

    // Ties the approval to this transaction.
    // We compute it again on every sign_input, so an approved session can't change.
    uint8_t tx_id[32];

    // One bit per input, so that one approval gives at most one signature per input.
    _Static_assert(BITCOIN_TX_MAX_INPUTS <= 16, "signed_mask is uint16_t");
    uint16_t signed_mask;

    // Comes from the first path that has one, and all later paths must have the same.
    // It sets the address HRP and the network whose keys may sign.
    uint32_t coin_type;
    bool coin_type_set;

    // Comes from the first change output.
    // All later change, input and sign paths must use the same account,
    // so that the wallet finds its change.
    uint32_t account;
    bool account_set;
} tx_session_t;

void tx_session_reset(tx_session_t *s);

psa_status_t tx_session_begin(tx_session_t *s, const bitcoin_tx_begin_t *begin);

// `path` is NULL or empty if the output is not ours.
// An output only counts as change at m/84'/c'/a'/1/i,
// with i below a limit and a the account of the tx,
// and only if the P2WPKH script of that key matches byte for byte.
// Everything else counts as an external payment.
// That is the safe choice: a wallet doesn't scan other paths, so change there would be lost.
psa_status_t tx_session_add_output(tx_session_t *s, const bitcoin_tx_output_t *out,
                                   const char *path, const bip32_extended_privkey_t *master);

// `prev_tx` is the tx that `in` spends, in network serialization, with or without the witness.
// Its txid must equal in->txid, and the amount comes from its output in->vout.
// Without it (NULL), we use `claim`. Inputs that are not ours need an amount too, for the fee.
// A false claim there is harmless: the extra fee would be someone else's money.
//
// `path` is optional. We don't keep it, and it doesn't sign anything.
// It gives us the coin type, and it must have the same account as the change.
// Confirm refuses a tx if no path, input or change, gives a coin type.
psa_status_t tx_session_add_input(tx_session_t *s, const bitcoin_tx_input_t *in, const char *path,
                                  const uint8_t *prev_tx, size_t prev_tx_len, uint64_t claim);

// Computes the tx_id and opens the review.
// Refuses a tx without a coin type, with more external outputs than `shown` can hold,
// or with an output that has no address (only P2PKH, P2SH, P2WPKH, P2WSH and P2TR have one).
// The user can't approve what the panel can't show.
psa_status_t tx_session_confirm(tx_session_t *s, uint8_t *tx_id_out);

// Returns BITCOIN_TX_PENDING or BITCOIN_TX_APPROVED. A rejected tx was reset, so the poll fails.
psa_status_t tx_session_poll(tx_session_t *s, uint32_t *result);

// The review.
// These calls only work in AWAITING_USER and APPROVED,
// so a summary always belongs to the tx_id that was read with it.
//
// Returns row `line` of the summary: the total, one row per external output, then the fee.
// Past the last row it returns PSA_ERROR_DOES_NOT_EXIST.
// The address comes from the stored script, so the screen never builds one itself.
psa_status_t tx_session_get_summary(const tx_session_t *s, uint32_t line,
                                    bitcoin_tx_summary_t *out);
psa_status_t tx_session_get_details(const tx_session_t *s, bitcoin_tx_details_t *out);
psa_status_t tx_session_get_tx_id(const tx_session_t *s, uint8_t *tx_id_out);

// The approve press.
// It only approves if `tx_id` is the tx that waits for the user,
// so the press approves the tx on the screen.
// Only bitcoin_core_tx_approve_user() calls this, after it has checked the wallet session.
psa_status_t tx_session_approve_user(tx_session_t *s, const uint8_t *tx_id);

#ifdef SIGU_SELFTEST
// The approval of the test service.
// Only bitcoin_core_tx_approve_programmatic() calls this, after it has checked the wallet session.
psa_status_t tx_session_approve_programmatic(tx_session_t *s);
#endif

// Returns the BIP143 sighash of input `index`, made from the stored row and the commitment hashes,
// and the compressed pubkey for the PSBT partial signature.
psa_status_t tx_session_input_sighash(tx_session_t *s, uint32_t index, const char *path,
                                      const bip32_extended_privkey_t *master, uint8_t *sighash_out,
                                      uint8_t *pubkey_out);

// The hashes for amount_log_note().
// `tx` covers everything a signature commits to, except the amounts.
// `needed` is false if every amount is proven or there is only one input.
psa_status_t tx_session_claimed_amounts(const tx_session_t *s, bool *needed, uint8_t tx[32],
                                        uint8_t amounts[32]);

// Marks `index` as signed.
// This is separate from the sighash, so that an index is only used up once we have the signature.
psa_status_t tx_session_mark_signed(tx_session_t *s, uint32_t index);
