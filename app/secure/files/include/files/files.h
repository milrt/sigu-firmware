// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The card as NS reported it, only in RAM:
// the PSBT list, the install files, the firmware state and the one card job.
// NS owns the card, so these are claims that we show, not facts that we checked.
// The IPC handler fills a whole list before the next tick runs, so a screen never sees half a list.

#pragma once

#include "shared/bitcoin_service_defs.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Clears the PSBT list and the install files, and starts a new generation. The boot version stays.
void files_clear(void);

// Adds a copy of `name`, cut to BITCOIN_FILE_NAME_MAX_SIZE - 1 bytes.
// Every byte that is not printable ASCII becomes a '?'. Returns false if the list is full.
bool files_add(const char *name);

uint32_t files_count(void);

// Returns NULL if `i` is past the end.
const char *files_name(uint32_t i);

// Changes with every files_clear(). A screen redraws when it sees a new value.
uint32_t files_generation(void);

// The card as NS reported it, one of BITCOIN_CARD_*.
void files_set_card(uint32_t card);
uint32_t files_card(void);

// An install file that NS found on the card. These are NS claims, we only show them.
typedef struct {
    uint8_t kind;  // BITCOIN_INSTALL_BOOT or _APP
    uint8_t state; // BITCOIN_INSTALL_STATE_*
    uint8_t major;
    uint8_t minor;
    uint16_t revision;
    uint32_t boot_version;
    uint8_t hash[BITCOIN_INSTALL_HASH_SIZE];
} files_install_t;

// Sets the install records (`len` bytes, see bitcoin_service_defs.h).
// If a record is bad, it returns false and the list is empty.
bool files_set_installs(const uint8_t *records, size_t len);

// The firmware state that NS read: the b0 version of the running bootloader (0 if unknown),
// and a BITCOIN_FW_* status.
void files_set_fw(uint32_t boot_version, uint32_t status);
uint32_t files_boot_version(void);
uint32_t files_fw_status(void);
uint32_t files_install_count(void);
// Returns NULL if `i` is past the end.
const files_install_t *files_install(uint32_t i);

// The one card job: a sign, an install, an install commit or an export.
// Only one side can make each change:
//   IDLE or DONE -> REQUESTED   the file list, the firmware screen or the export screen
//   REQUESTED -> BUSY           NS, with FILES_POLL
//   BUSY -> DONE                NS with FILES_RESULT, or a reject on the review with REJECTED
//   any -> IDLE                 the sign job, firmware or export screen, when it closes
typedef enum {
    FILES_JOB_IDLE,
    FILES_JOB_REQUESTED,
    FILES_JOB_BUSY,
    FILES_JOB_DONE,
} files_job_state_t;

// The scan progress from the last NS report.
typedef struct {
    bool on; // got a report, so the camera runs
    uint8_t have;
    uint8_t count; // at least `have`, 0 before the first code
} files_scan_t;

files_job_state_t files_job_state(void);
// The file name of a sign job. For a scan it is empty until NS has saved the signed PSBT.
const char *files_job_name(void);

// One of BITCOIN_JOB_*.
uint32_t files_job_kind(void);
// A sign job, from a file or from a scan.
bool files_job_is_sign(void);
// True for an install job or an install commit job.
bool files_job_is_install(void);

// How a DONE job ended: one of BITCOIN_FILES_* or BITCOIN_INSTALL_*, depending on the kind.
uint32_t files_job_code(void);

// The request functions return false while a job is REQUESTED or BUSY.
bool files_job_request_sign(const char *name);
bool files_job_request_sign_scan(void);
// `kind` is BITCOIN_JOB_INSTALL_BOOT or _APP.
// NS writes the file to slot1 and ends the job with STAGED.
bool files_job_request_install(uint32_t kind);
// Asks NS to let MCUboot install the staged image.
// The partition has already written the install record.
bool files_job_request_commit(void);
bool files_job_request_export(void);

// Takes a REQUESTED job, which is BUSY after that. Returns its name, and its kind in `kind`.
// Also returns BITCOIN_JOB_SHOW_QR once after each files_job_show_qr(). Only a sign job has a name.
// Returns NULL if there is no job.
const char *files_job_take(uint32_t *kind);

// True from the start of a scan until NS has all parts.
bool files_job_scanning(void);
// False if the scan is over, for example because the user left it.
bool files_job_set_scan(uint8_t have, uint8_t count);
const files_scan_t *files_job_scan(void);

// False unless BUSY, or for a code NS may not send. Only a scan takes `name`, the file NS saved.
bool files_job_finish(uint32_t code, const char *name);

// The SP signed an input of the production session while a sign job was BUSY.
// The panel only says "signed" after this, because BITCOIN_FILES_OK is an NS claim.
void files_job_note_signed(void);
bool files_job_signed(void);

// We refused to sign, because we signed this tx before with other input amounts.
// The panel then says so, no matter what NS reports, and shows no QR codes.
void files_job_note_amounts_changed(void);
bool files_job_amounts_changed(void);

// True if the panel can show the signed PSBT as QR codes:
// the sign job is DONE, NS reported OK, and we really signed. The job stays DONE meanwhile.
bool files_job_has_qr(void);
// Asks NS for the codes with the next FILES_POLL. False if files_job_has_qr() is false.
bool files_job_show_qr(void);
void files_job_hide_qr(void);
// True from that poll until files_job_hide_qr().
bool files_job_qr_on(void);

// Ends a BUSY sign job with BITCOIN_FILES_REJECTED, so we refuse a late FILES_RESULT.
void files_job_reject(void);

// Goes back to IDLE, so we refuse a late FILES_RESULT.
void files_job_close(void);
