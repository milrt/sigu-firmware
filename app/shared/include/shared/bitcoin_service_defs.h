// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The ABI between NS and the partition: the opcodes, their records and the return codes.
// All integers are little endian.

#pragma once

#include <stdint.h>

// Opcodes of the TFM_BITCOIN service. Setup, unlock and close only work on the panel.
// So a mnemonic or a PIN never passes through NS, and NS can't throw away a temporary wallet.
#define TFM_BITCOIN_STATUS 1001          // out0 u32 BITCOIN_STATUS_*, out1 u32 attempts left
#define TFM_BITCOIN_GET_XPUB 1002        // in0 path, out0 xpub
#define TFM_BITCOIN_GET_FINGERPRINT 1003 // out0 the master fingerprint
#define TFM_BITCOIN_TX_BEGIN 1004        // in0 begin record
#define TFM_BITCOIN_TX_OUTPUT 1005       // in0 output record, in1 change path or empty
#define TFM_BITCOIN_TX_INPUT 1006        // in0 input record, in1 path or empty, in2 prev tx or empty,
                                         // in3 u64 amount if in2 is empty
#define TFM_BITCOIN_TX_CONFIRM 1007      // no vecs, the review opens
#define TFM_BITCOIN_TX_POLL 1008         // out0 u32 BITCOIN_TX_*
#define TFM_BITCOIN_TX_SIGN_INPUT 1009   // in0 u32 index, in1 path, out0 DER signature, out1 pubkey
#define TFM_BITCOIN_TX_ABORT 1010        // no vecs
#define TFM_BITCOIN_FILES_SET 1011       // in0 names, in1 card, in2 fw state, in3 installs
#define TFM_BITCOIN_FILES_POLL 1012      // out0 name to sign or empty, out1 u32 BITCOIN_JOB_*
#define TFM_BITCOIN_FILES_RESULT 1013    // in0 u32 end code of the job, in1 the file a scan saved
#define TFM_BITCOIN_CAMERA_VIEW 1014     // in0 a picture or empty, in1 a QR code or empty,
                                         // out0 u32 1 if the panel shows the picture
#define TFM_BITCOIN_SCAN_PROGRESS 1015   // in0 progress record, out0 u32 1 to go on, 0 to stop
#define TFM_BITCOIN_SHOW_CODE 1016       // in0 text of a QR code, out0 u32 1 to go on, 0 to stop

// Opcodes of the TFM_BITCOIN_TEST service. Only a dev build has it.
#define TFM_BITCOIN_TEST_RUN 2001            // no vecs, runs the self-tests
#define TFM_BITCOIN_TEST_TX_APPROVE 2002     // no vecs, does the same as the approve press
#define TFM_BITCOIN_TEST_OPEN_EPHEMERAL 2003 // in0 mnemonic, in1 passphrase

// Sizes. A string size includes the NUL.
#define BITCOIN_PASSPHRASE_MAX_SIZE 128
#define BITCOIN_MNEMONIC_MAX_SIZE 256
#define BITCOIN_PATH_MAX_SIZE 128
#define BITCOIN_XPUB_MAX_SIZE 113
#define BITCOIN_ADDRESS_MAX_SIZE 91
#define BITCOIN_SIGNATURE_MAX_SIZE 72
#define BITCOIN_PUBKEY_SIZE 33
#define BITCOIN_FINGERPRINT_SIZE 4
#define BITCOIN_TXID_SIZE 32

// The wallet state, from TFM_BITCOIN_STATUS.
#define BITCOIN_STATUS_NONE 0
#define BITCOIN_STATUS_LOCKED 1
#define BITCOIN_STATUS_SETUP 2 // a create or recover on the panel that is not confirmed yet
#define BITCOIN_STATUS_OPEN 3
// A stored record that this app can't read, maybe a wallet in a newer format.
// We never overwrite it.
#define BITCOIN_STATUS_UNREADABLE 4

// The attempts left in every state except LOCKED.
// It is not 0, so that a caller who ignores the state can't get it wrong:
// "nothing to unlock" must not look like "one more wrong PIN wipes the wallet".
#define BITCOIN_ATTEMPTS_NA 0xFFFFFFFF

// So many wrong PINs wipe the wallet. The attempts left start here.
#define BITCOIN_PIN_TRIES 10

// Outvecs with a fixed size. The transferred length is sizeof(), there is no padding.
typedef struct {
    uint8_t bytes[BITCOIN_FINGERPRINT_SIZE];
} bitcoin_fingerprint_t;

typedef struct {
    uint8_t bytes[BITCOIN_PUBKEY_SIZE];
} bitcoin_pubkey_t;

// Transactions. We only sign SIGHASH_ALL.
// The partition shows at most BITCOIN_TX_MAX_SHOWN_OUTPUTS external outputs,
// and confirm refuses a tx with more.
#define BITCOIN_SIGHASH_ALL 0x01
#define BITCOIN_TX_MAX_INPUTS 16
#define BITCOIN_TX_MAX_SHOWN_OUTPUTS 8
#define BITCOIN_TX_SCRIPT_MAX_SIZE 34

// The answer of TFM_BITCOIN_TX_POLL. We drop a rejected tx, so then the poll fails.
#define BITCOIN_TX_PENDING 0
#define BITCOIN_TX_APPROVED 1

// The tx records. They are not C structs: tx_records.c writes and reads them field by field.

// version u32 | locktime u32 | num_inputs u32 | num_outputs u32 | sighash_type u32
#define BITCOIN_TX_BEGIN_REC_SIZE 20
typedef struct {
    uint8_t bytes[BITCOIN_TX_BEGIN_REC_SIZE];
} bitcoin_tx_begin_rec_t;

// amount u64 | script_len u8 | script[BITCOIN_TX_SCRIPT_MAX_SIZE]
#define BITCOIN_TX_OUTPUT_REC_SIZE (8 + 1 + BITCOIN_TX_SCRIPT_MAX_SIZE)
typedef struct {
    uint8_t bytes[BITCOIN_TX_OUTPUT_REC_SIZE];
} bitcoin_tx_output_rec_t;

// txid[32] | vout u32 | sequence u32. The amount comes from the prev tx in in2.
// Without one, it comes from in3.
#define BITCOIN_TX_INPUT_REC_SIZE (BITCOIN_TXID_SIZE + 4 + 4)
typedef struct {
    uint8_t bytes[BITCOIN_TX_INPUT_REC_SIZE];
} bitcoin_tx_input_rec_t;

// The rows of the review.
// TOTAL is the amount that leaves the wallet, OUTPUT is one external destination,
// FEE is what the miners get. Only the partition uses them.
#define BITCOIN_TX_SUMMARY_KIND_TOTAL 0
#define BITCOIN_TX_SUMMARY_KIND_OUTPUT 1
#define BITCOIN_TX_SUMMARY_KIND_FEE 2

// The card. NS owns it.
// Each time the file list changes, NS sends all of it with TFM_BITCOIN_FILES_SET:
// the PSBTs in the root folder, one NUL-padded slot of BITCOIN_FILE_NAME_MAX_SIZE each.
// The partition only shows the list.
#define BITCOIN_FILES_MAX 32
#define BITCOIN_FILE_NAME_MAX_SIZE 32

// The largest PSBT, after base64 decoding. A file is binary (BIP174) or base64 text.
// A prev tx is part of a PSBT, so it is never larger.
#define BITCOIN_PSBT_FILE_MAX 4096
#define BITCOIN_PREV_TX_MAX_SIZE BITCOIN_PSBT_FILE_MAX

// The viewfinder picture in TFM_BITCOIN_CAMERA_VIEW in0:
// 1 bit per pixel, 1 is dark, row by row, with the left pixel of a row in bit 0.
// The Camera screen shows it, and the Sign screen during a scan.
// It is an NS claim, like everything from the camera.
#define BITCOIN_VIEW_W 80
#define BITCOIN_VIEW_H 80
#define BITCOIN_VIEW_SIZE (BITCOIN_VIEW_W / 8 * BITCOIN_VIEW_H)

// The QR code in TFM_BITCOIN_CAMERA_VIEW in1: the first bytes of a code that NS decoded.
// NS sends a new code once and cuts it to this size.
// The Camera screen shows it under the picture, with a mark if it doesn't fit.
// This is an NS claim too.
#define BITCOIN_CAMERA_CODE_MAX 64

// The card state in TFM_BITCOIN_FILES_SET in1.
#define BITCOIN_CARD_NONE 0
#define BITCOIN_CARD_MOUNTED 1
#define BITCOIN_CARD_ERROR 2 // there is a card, but it didn't start or mount

// The jobs. The user starts one on the panel, and NS takes it with TFM_BITCOIN_FILES_POLL:
// - SIGN: out0 is the file. NS signs it and writes <name>-signed.psbt.
// - SIGN_SCAN: NS scans the PSBT and reports the progress with SCAN_PROGRESS.
//   Then it signs like SIGN and writes scan-<txid>-signed.psbt. FILES_RESULT has the file name.
// - SHOW_QR: comes after a successful sign job.
//   NS sends the QR codes of the signed PSBT with SHOW_CODE, in a loop until the answer is 0.
//   There is no FILES_RESULT.
// - EXPORT: NS writes the watch-only descriptor of the open wallet.
// - INSTALL_BOOT, INSTALL_APP: NS writes the file to slot1 and ends with BITCOIN_INSTALL_STAGED.
//   The partition then hashes slot1 itself and shows it.
// - INSTALL_COMMIT: after the install press, NS asks MCUboot to install slot1,
//   ends with BITCOIN_INSTALL_OK and restarts.
#define BITCOIN_JOB_SIGN 0
#define BITCOIN_JOB_INSTALL_BOOT 1
#define BITCOIN_JOB_INSTALL_APP 2
#define BITCOIN_JOB_EXPORT 3
#define BITCOIN_JOB_INSTALL_COMMIT 4
#define BITCOIN_JOB_SIGN_SCAN 5
#define BITCOIN_JOB_SHOW_QR 6

// The progress record in TFM_BITCOIN_SCAN_PROGRESS in0, an NS claim:
// parts received u8 | parts needed u8. Both are 0 before the first code.
// The first report means that the camera runs. The scan ends when all parts are there.
// If the user has left the scan, the answer is 0 and NS sends no FILES_RESULT.
#define BITCOIN_SCAN_PROGRESS_SIZE 2
#define BITCOIN_SCAN_PARTS_MAX 64

// The text of one QR code in TFM_BITCOIN_SHOW_CODE in0, without a NUL.
// It is an upper case UR: the scheme, then only A-Z, 0-9, '-' and '/'.
// The maximum is what fits in a QR code of version 9 at ECC level L.
#define BITCOIN_UR_CODE_SCHEME "UR:CRYPTO-PSBT/"
#define BITCOIN_UR_CODE_MAX 335

// How a sign or export job ended, in TFM_BITCOIN_FILES_RESULT in0.
// NS sends the codes below REJECTED. The partition sets REJECTED when the user cancels the review.
#define BITCOIN_FILES_OK 0
#define BITCOIN_FILES_NO_CARD 1
#define BITCOIN_FILES_READ_FAILED 2
#define BITCOIN_FILES_TOO_BIG 3
#define BITCOIN_FILES_BAD_PSBT 4
#define BITCOIN_FILES_NOT_SIGNED 5
#define BITCOIN_FILES_WRITE_FAILED 6
#define BITCOIN_FILES_NO_CAMERA 7
#define BITCOIN_FILES_REJECTED 8

// The firmware state in TFM_BITCOIN_FILES_SET in2, BITCOIN_FW_STATE_SIZE bytes:
// the b0 version of the running bootloader as u32 (0 if unknown), then a u8 BITCOIN_FW_*.
// NS reads it from MCUboot's trailers.
// A failed install is not in it, because the SP reads that from the install record.
#define BITCOIN_FW_STATE_SIZE 5
#define BITCOIN_FW_OK 0
#define BITCOIN_FW_CONFIRMING 1 // a new app runs as a test until NS confirms it

// The install files on the card, in TFM_BITCOIN_FILES_SET in3.
// There are 0 to BITCOIN_INSTALLS_MAX records, at most one per kind,
// with BITCOIN_INSTALL_RECORD_SIZE bytes each:
// kind u8 | state u8 | major u8 | minor u8 | revision u16 | boot version u32 | app hash[32]
// The hash is the SHA-256 of the whole app file, and zero for a bootloader.
// All of this is an NS claim.
// The partition hashes slot1 itself before the install press, and MCUboot only installs that hash.
// MCUboot and b0 check the signature.
#define BITCOIN_INSTALL_BOOT 1
#define BITCOIN_INSTALL_APP 2
#define BITCOIN_INSTALL_STATE_OK 0
#define BITCOIN_INSTALL_STATE_INVALID 1    // not a signed image for its slot
#define BITCOIN_INSTALL_STATE_INCOMPLETE 2 // a bootloader where the s0 or the s1 file is missing
#define BITCOIN_INSTALL_HASH_SIZE 32
#define BITCOIN_INSTALL_RECORD_SIZE (10 + BITCOIN_INSTALL_HASH_SIZE)
#define BITCOIN_INSTALLS_MAX 2

// How an install or commit job ended, in TFM_BITCOIN_FILES_RESULT in0.
// An install job ends with STAGED and a commit job with OK. Every other code is a failure.
#define BITCOIN_INSTALL_OK 0
#define BITCOIN_INSTALL_NO_CARD 1
#define BITCOIN_INSTALL_READ_FAILED 2
#define BITCOIN_INSTALL_BAD_FILE 3
#define BITCOIN_INSTALL_NOT_NEWER 4 // a bootloader that is not newer than the running one
#define BITCOIN_INSTALL_WRITE_FAILED 5
#define BITCOIN_INSTALL_PENDING 6 // the running app is not confirmed yet
#define BITCOIN_INSTALL_CHANGED 7 // not the file that the panel showed
#define BITCOIN_INSTALL_STAGED 8  // in slot1, but MCUboot is not asked yet
#define BITCOIN_INSTALL_CODES 9   // the number of codes
