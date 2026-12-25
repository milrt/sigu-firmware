// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The wallet sessions of the partition.
// The IPC handlers in bitcoin_service.c and the screens call these functions.
// "Panel only" means there is no opcode for it, so NS can't reach it.

#pragma once

#include "shared/bitcoin_service_defs.h"
#include "shared/tx_records.h"
#include <psa/crypto.h>
#include <stdbool.h>
#include <stddef.h>

// The MAC for the anti-phishing pattern.
// It is an HMAC-SHA512 over "sigu-pattern-1" and the first BITCOIN_PATTERN_PREFIX_LEN PIN digits.
// The key is the pattern secret of the stored wallet.
#define BITCOIN_PATTERN_PREFIX_LEN 4
#define BITCOIN_PATTERN_MAC_SIZE 64

// Sessions

// Opaque. The instances below are the only ones.
// The service that a message came in on decides which one a call uses.
typedef struct wallet_session wallet_session_t;

// The user's wallet. It needs a key press for approval and uses the production PS UIDs.
wallet_session_t *bitcoin_core_session_production(void);

#ifdef SIGU_SELFTEST
// The wallet of the self-tests. It needs no key press for approval and has its own PS UIDs.
// This is only safe because it never holds a real key:
// only bitcoin_core_open_ephemeral() can fill it, from a mnemonic that the caller gives,
// never from PS. So the test service only signs with a published test vector.
// A release build doesn't have this session.
wallet_session_t *bitcoin_core_session_test(void);
#endif

// Panics if the sessions no longer have these properties. tfm_bitcoin_init() calls it once.
void bitcoin_core_init(void);

// Wallet state

// Returns one of BITCOIN_STATUS_* in `state_out`.
// A PS error is returned as an error and never as a state,
// so that a broken PS doesn't look like "no wallet, set one up".
// If this app can't read the record, the state is UNREADABLE, never NONE.
// `attempts_out` is how many wrong PINs are left if LOCKED, else BITCOIN_ATTEMPTS_NA.
psa_status_t bitcoin_core_status(wallet_session_t *w, uint32_t *state_out, uint32_t *attempts_out);

// Tells if PS holds a wallet, whatever the session state is.
// A temporary wallet has the status OPEN but no record.
// Returns PSA_ERROR_DATA_INVALID if this app can't read the record.
psa_status_t bitcoin_core_stored(wallet_session_t *w, bool *exists);

// Setup, panel only.
// Create writes the new words to `mnemonic_out`, so that the panel can show them in the same call.
// Create and recover start a setup, confirm stores the wallet under `pin`, and abort drops it.
// Confirm always clears the session.
// If `pattern_mac` is set, confirm also returns the pattern MAC of the PIN for the new wallet,
// without counting a try.
psa_status_t bitcoin_core_create(wallet_session_t *w, size_t entropy_size, char *mnemonic_out,
                                 size_t mnemonic_size);
psa_status_t bitcoin_core_recover(wallet_session_t *w, const char *mnemonic);
psa_status_t bitcoin_core_confirm(wallet_session_t *w, const char *pin,
                                  uint8_t pattern_mac[BITCOIN_PATTERN_MAC_SIZE]);
psa_status_t bitcoin_core_abort_setup(wallet_session_t *w);

// Open and close, panel only. A temporary wallet comes from words that the user types on the panel.
// It uses no PS and no PIN, and only the production session can open one.
psa_status_t bitcoin_core_open(wallet_session_t *w, const char *pin, const char *passphrase);
psa_status_t bitcoin_core_open_temporary(wallet_session_t *w, const char *mnemonic,
                                         const char *passphrase);
bool bitcoin_core_is_temporary(wallet_session_t *w);
// True if the open wallet uses a passphrase that is not empty. Only the panel shows this.
bool bitcoin_core_has_passphrase(wallet_session_t *w);
psa_status_t bitcoin_core_close(wallet_session_t *w);

#ifdef SIGU_SELFTEST
// Opens the test session from `mnemonic`, without PS and PIN. Replaces an open wallet.
// The production session refuses this.
psa_status_t bitcoin_core_open_ephemeral(wallet_session_t *w, const char *mnemonic,
                                         const char *passphrase);
#endif

// Wipes, panel only. Destroy removes the stored wallet after the PIN, and a wrong PIN costs a try.
// Once the record is gone, by destroy or by the last wrong PIN, the session closes too.
// Discard only removes a record that we can't read.
// It needs no PIN, because we can't check one then.
// If the record is readable, it returns PSA_ERROR_BAD_STATE.
psa_status_t bitcoin_core_destroy(wallet_session_t *w, const char *pin);

// Returns the pattern MAC of the stored wallet for the first digits of `prefix`, panel only.
// It counts a wrong PIN try first. The next open or destroy doesn't count it again.
psa_status_t bitcoin_core_pattern(wallet_session_t *w, const char *prefix,
                                  uint8_t mac[BITCOIN_PATTERN_MAC_SIZE]);
psa_status_t bitcoin_core_discard_unreadable(wallet_session_t *w);

// Keys

// Only BIP84 paths, because this partition only spends from P2WPKH.
// The coin type in the path sets the version bytes of the xpub and the HRP of the address.
// So a caller can't label a key for another network than the one it was derived for.
psa_status_t bitcoin_core_get_xpub(wallet_session_t *w, const char *derivation_path, char *xpub,
                                   size_t xpub_size);
psa_status_t bitcoin_core_get_address(wallet_session_t *w, const char *derivation_path,
                                      char *address, size_t address_size);
psa_status_t bitcoin_core_get_fingerprint(wallet_session_t *w,
                                          uint8_t fingerprint[BITCOIN_FINGERPRINT_SIZE]);

// Signing. tx_session.h has the state machine and the checks.
// For an input, `prev_tx` is the tx it spends, and the amount comes from it.
// Without it (NULL), we use `claim`.
// sign_input returns PSA_ERROR_NOT_PERMITTED only if we signed this tx before with other claims.
// `path` is optional. It is not kept and does not pick the signing key.
psa_status_t bitcoin_core_tx_begin(wallet_session_t *w, const bitcoin_tx_begin_t *begin);
psa_status_t bitcoin_core_tx_output(wallet_session_t *w, const bitcoin_tx_output_t *out,
                                    const char *path);
psa_status_t bitcoin_core_tx_input(wallet_session_t *w, const bitcoin_tx_input_t *in,
                                   const char *path, const uint8_t *prev_tx, size_t prev_tx_len,
                                   uint64_t claim);
psa_status_t bitcoin_core_tx_confirm(wallet_session_t *w, uint8_t *tx_id32);
psa_status_t bitcoin_core_tx_poll(wallet_session_t *w, uint32_t *result);
psa_status_t bitcoin_core_tx_sign_input(wallet_session_t *w, uint32_t index, const char *path,
                                        uint8_t *signature, size_t *signature_size,
                                        uint8_t *pubkey);
psa_status_t bitcoin_core_tx_abort(wallet_session_t *w);

// The review screen

// What the total page shows next to the summary. The tx_id covers all of it.
typedef struct {
    bool high_fee;        // the fee is more than 5% of what leaves the wallet
    bool locktime_active; // the locktime is not 0 and some input sequence is not final
    uint32_t locktime;    // a block height if below 500000000, else a unix time
    bool relative_lock;   // some input has a BIP68 lock
    bool rbf;             // BIP125: some sequence is below 0xFFFFFFFE
    bool fee_claimed;     // several inputs, and at least one has no prev tx
} bitcoin_tx_details_t;

// Panel only. The screen reads the tx_id together with the rows, and approve passes it back.
// So the press approves exactly the transaction on screen, and any other tx_id is refused.
// The test session refuses this approval.
psa_status_t bitcoin_core_tx_get_summary(wallet_session_t *w, uint32_t line,
                                         bitcoin_tx_summary_t *out);
psa_status_t bitcoin_core_tx_get_details(wallet_session_t *w, bitcoin_tx_details_t *out);
psa_status_t bitcoin_core_tx_get_tx_id(wallet_session_t *w, uint8_t *tx_id32);
psa_status_t bitcoin_core_tx_approve_user(wallet_session_t *w, const uint8_t *tx_id32);

#ifdef SIGU_SELFTEST
// Replaces the approve press for the test service. The production session refuses it.
psa_status_t bitcoin_core_tx_approve_programmatic(wallet_session_t *w);
#endif
