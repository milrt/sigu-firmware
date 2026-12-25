// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The NS side of the ABI in shared/bitcoin_service_defs.h. One function per opcode.
// Each call connects, calls and closes.

#pragma once

#include "shared/bitcoin_service_defs.h"
#include "shared/tx_records.h"
#include <psa/crypto.h>
#include <stddef.h>

// The service that a call goes to.
// It alone picks the wallet session in the partition, nothing in the payload can.
typedef struct {
    uint32_t sid;
    uint32_t version;
} bitcoin_service_t;

extern const bitcoin_service_t bitcoin_service; // the user's wallet

#ifdef CONFIG_SIGU_SELFTEST
extern const bitcoin_service_t bitcoin_service_test; // the test wallet
#endif

// Only for the production service, because it reads PS. Returns one of BITCOIN_STATUS_*.
// If the state is LOCKED, it also returns how many wrong PINs are left, else BITCOIN_ATTEMPTS_NA.
psa_status_t bitcoin_client_status(uint32_t *state_out, uint32_t *attempts_out);

// Keys, on either service. Returns the xpub at `derivation_path`, NUL terminated.
// `xpub_size` is the buffer size on input and the written size on output.
psa_status_t bitcoin_client_get_xpub(const bitcoin_service_t *svc, const char *derivation_path,
                                     char *xpub_out, size_t *xpub_size);
psa_status_t bitcoin_client_get_fingerprint(const bitcoin_service_t *svc,
                                            bitcoin_fingerprint_t *fingerprint);

// Signing, on either service. The partition builds the sighash itself.
// So for a signature it needs the whole transaction and the approve press on the panel.
// The order is fixed: begin, the outputs, the inputs, confirm, poll until approved,
// then one sign_input per input. Any other order fails and drops the transaction.
psa_status_t bitcoin_client_tx_begin(const bitcoin_service_t *svc, const bitcoin_tx_begin_t *begin);

// `change_path` is NULL or "" if the output is not ours.
// With a path, the partition derives the scriptPubKey again before it accepts the output as change.
psa_status_t bitcoin_client_tx_output(const bitcoin_service_t *svc, const bitcoin_tx_output_t *out,
                                      const char *change_path);

// `prev_tx` is the tx that this input spends (PSBT_IN_NON_WITNESS_UTXO).
// The partition checks its txid and reads the amount from it.
// `path` is NULL if the input is not ours.
// It sets the network and must match the change account, but it doesn't pick the signing key.
psa_status_t bitcoin_client_tx_input(const bitcoin_service_t *svc, const bitcoin_tx_input_t *in,
                                     const char *path, const uint8_t *prev_tx, size_t prev_tx_len,
                                     uint64_t amount);

psa_status_t bitcoin_client_tx_confirm(const bitcoin_service_t *svc);

// Doesn't block. `result` is one of BITCOIN_TX_*, so keep calling this while the user reads.
psa_status_t bitcoin_client_tx_poll(const bitcoin_service_t *svc, uint32_t *result);

psa_status_t bitcoin_client_tx_sign_input(const bitcoin_service_t *svc, uint32_t index,
                                          const char *derivation_path, uint8_t *signature_der,
                                          size_t *signature_size, bitcoin_pubkey_t *pubkey_out);
psa_status_t bitcoin_client_tx_abort(const bitcoin_service_t *svc);

// The card. Only for the production service, because these change the panel.

// Replaces the file list and the card state.
// `names` has `n` slots of BITCOIN_FILE_NAME_MAX_SIZE bytes.
// `fw` is the firmware state, and `installs` has `n_installs` install records.
// If the partition refuses the list, its list is empty afterwards.
psa_status_t bitcoin_client_files_set(const char *names, size_t n, uint32_t card,
                                      const uint8_t fw[BITCOIN_FW_STATE_SIZE],
                                      const uint8_t *installs, size_t n_installs);

// Takes the job that the user started on the panel. `kind` is one of BITCOIN_JOB_*.
// `name` is the file of a sign job, and empty for other jobs.
psa_status_t bitcoin_client_files_poll(char name[BITCOIN_FILE_NAME_MAX_SIZE], uint32_t *kind);

// Ends the job from the last poll with a BITCOIN_FILES_* or BITCOIN_INSTALL_* code.
// `name` is the file that a scan job saved, or NULL.
psa_status_t bitcoin_client_files_result(uint32_t code, const char *name);

// Sends a viewfinder picture of BITCOIN_VIEW_SIZE bytes (or NULL) and a QR code of `code_n` bytes,
// at most BITCOIN_CAMERA_CODE_MAX (or 0).
// `open` is set to 1 while the panel shows the picture, else to 0.
psa_status_t bitcoin_client_camera_view(const uint8_t *view, const uint8_t *code, size_t code_n,
                                        uint32_t *open);

// Tells the panel how far a scan job is: `have` of `count` parts.
// `go_on` is 0 when the user has left the scan.
psa_status_t bitcoin_client_scan_progress(uint8_t have, uint8_t count, uint32_t *go_on);

// Shows a QR code of a BITCOIN_JOB_SHOW_QR: `len` characters, see BITCOIN_UR_CODE_MAX.
// `go_on` is 0 when the user has left the codes.
psa_status_t bitcoin_client_show_code(const char *text, size_t len, uint32_t *go_on);

#ifdef CONFIG_SIGU_SELFTEST
// The test service.
// These functions have no `svc` argument, so nobody can call them on the user's wallet.
psa_status_t bitcoin_client_test_run_all(void);

// Opens the test wallet from `mnemonic` and replaces an open one. Needs no PIN and stores nothing.
psa_status_t bitcoin_client_test_open_ephemeral(const char *mnemonic, const char *passphrase);

// Replaces the approve press on the review screen. Call it from `on_wait` while psbt_sign() waits.
psa_status_t bitcoin_client_test_approve(void);
#endif
