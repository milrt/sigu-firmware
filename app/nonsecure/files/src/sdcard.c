// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../../camera/src/ur.h"
#include "../../camera/src/ur_encode.h"
#include "bitcoin/bitcoin_client.h"
#include "card_detect.h"
#include "export.h"
#include "install.h"
#include "psbt_scan.h"
#include "bitcoin/psbt.h"
#include "bitcoin/psbt_signer.h"
#include "shared/hash.h"
#include <ctype.h>
#include <errno.h>
#include <ff.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/fs/fs.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/disk_access.h>
#include <zephyr/sys/base64.h>
#include <zephyr/sys/reboot.h>

LOG_MODULE_REGISTER(sdcard);

// The sd_job thread owns the card.
// It checks the card and the firmware state every second,
// and asks the partition for a job every 200 ms.
// Jobs (sign, scan, install or export) run on this thread too,
// so nothing else touches the card meanwhile.

// FatFS finds the disk by its mount point, so this must match disk-name "SD" in the overlay.
#define MOUNT "/SD:"
#define DISK "SD"

#define POLL_MS 200
#define CHECK_POLLS 5
// Show each QR code of a signed PSBT for 400 ms.
// Drawing takes about 90 ms, and the camera needs a few pictures of each code.
#define CODE_POLLS 2

// Gives the panel time to show "restarting..." before the chip resets.
#define RESTART_MS 2000

// Room for "<base>-signed.psbt" with the longest "<base>.psbt" in the list.
#define SIGNED_SIZE (BITCOIN_FILE_NAME_MAX_SIZE + 7)
#define SCAN_NAME_SIZE sizeof("scan-00000000-signed.psbt")
#define PATH_SIZE (sizeof(MOUNT "/") + SIGNED_SIZE)

// The base64 of the largest PSBT, with room for a newline at the end.
#define TEXT_SIZE (4 * ((BITCOIN_PSBT_FILE_MAX + 2) / 3) + 8)

#define STACK_SIZE 8192
#define PRIORITY 10

static FATFS fat_fs;
static struct fs_mount_t mnt = {
    .type = FS_FATFS,
    .fs_data = &fat_fs,
    .mnt_point = MOUNT,
};

static uint32_t card = BITCOIN_CARD_NONE;

// These are static because they are too big for the stack.
// `names` is the NUL-padded list for the partition.
// `text` holds the file we read or the scan, then the file to write.
// After a sign job it keeps the signed PSBT for the QR codes until the next job.
// `raw` holds the decoded PSBT, then the signed one.
// psbt_create_from_bin() copies into psbt_heap, so after it we can reuse both.
static uint8_t text[TEXT_SIZE];
static uint8_t raw[BITCOIN_PSBT_FILE_MAX];
BUILD_ASSERT(sizeof(text) >= UR_BUF_SIZE, "a scan does not fit in text");
static struct fs_dirent entry;
static char names[BITCOIN_FILES_MAX][BITCOIN_FILE_NAME_MAX_SIZE];
static size_t count;

static ur_encoder_t codes; // reads the signed PSBT in `text`, count is 0 without one
static uint32_t next_code;
static bool showing;

static const uint8_t magic[] = {'p', 's', 'b', 't', 0xff};

// We force it, so that the next init starts the card again from CMD0,
// no matter what the reference count is.
static void release_disk(void)
{
    bool force = true;

    disk_access_ioctl(DISK, DISK_IOCTL_CTRL_DEINIT, &force);
}

static bool ends_with(const char *s, size_t len, const char *end)
{
    size_t n = strlen(end);

    if (len < n) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (tolower((unsigned char)s[len - n + i]) != end[i]) {
            return false;
        }
    }
    return true;
}

// FAT names can be upper or lower case. "._x.psbt" is macOS metadata.
// We leave out a name that doesn't fit the slot, because we couldn't open the file with a cut name.
static bool name_ok(const char *name)
{
    size_t len = strlen(name);

    return len < BITCOIN_FILE_NAME_MAX_SIZE && name[0] != '.' && ends_with(name, len, ".psbt") &&
           !ends_with(name, len, "-signed.psbt");
}

// FAT returns the entries in the order they were created. A sorted list is easier to read.
static void sort(void)
{
    char tmp[BITCOIN_FILE_NAME_MAX_SIZE];

    for (size_t i = 1; i < count; i++) {
        size_t j = i;

        memcpy(tmp, names[i], sizeof(tmp));
        while (j > 0 && strcmp(names[j - 1], tmp) > 0) {
            memcpy(names[j], names[j - 1], sizeof(tmp));
            j--;
        }
        memcpy(names[j], tmp, sizeof(tmp));
    }
}

static void read_dir(void)
{
    struct fs_dir_t dir;

    fs_dir_t_init(&dir);
    if (fs_opendir(&dir, MOUNT) != 0) {
        LOG_ERR("cannot open " MOUNT);
        return;
    }

    while (count < BITCOIN_FILES_MAX && fs_readdir(&dir, &entry) == 0 && entry.name[0] != '\0') {
        if (entry.type == FS_DIR_ENTRY_FILE && name_ok(entry.name)) {
            strcpy(names[count++], entry.name);
        }
    }

    fs_closedir(&dir);
    sort();
}

// What we sent in the last report. The lists only change on a scan.
// The firmware state also changes when health.c confirms a new app.
static uint8_t installs[INSTALL_RECORDS_SIZE];
static size_t n_installs;
static uint8_t sent_fw[BITCOIN_FW_STATE_SIZE];

// Sends the PSBT list, the install files and the current firmware state.
// Doesn't scan the card again.
static void report(void)
{
    psa_status_t status;

    install_fw_state(sent_fw);
    status = bitcoin_client_files_set(names[0], count, card, sent_fw, installs, n_installs);
    if (status != PSA_SUCCESS) {
        LOG_ERR("files_set failed: %d", status);
    }
}

// Sends a new report if the firmware state has changed,
// for example after the new app was confirmed.
static void check_fw(void)
{
    uint8_t fw[BITCOIN_FW_STATE_SIZE];

    install_fw_state(fw);
    if (memcmp(fw, sent_fw, sizeof(fw)) != 0) {
        report();
    }
}

// Scans the card for install files and for PSBTs in the top folder.
// Both lists are empty if the card is not MOUNTED.
static void set_card(uint32_t c)
{
    card = c;
    count = 0;
    memset(names, 0, sizeof(names));
    if (card == BITCOIN_CARD_MOUNTED) {
        read_dir();
    }
    n_installs = install_scan(card == BITCOIN_CARD_MOUNTED, installs);
    report();
}

// If a card doesn't start or mount, it stays ERROR until the user pulls it out.
// So we don't try again every second.
static void check_card(void)
{
    bool present = card_present();

    if (present && card == BITCOIN_CARD_NONE) {
        bool ok = disk_access_ioctl(DISK, DISK_IOCTL_CTRL_INIT, NULL) == 0 && fs_mount(&mnt) == 0;

        set_card(ok ? BITCOIN_CARD_MOUNTED : BITCOIN_CARD_ERROR);
    } else if (!present && card != BITCOIN_CARD_NONE) {
        if (card == BITCOIN_CARD_MOUNTED) {
            fs_unmount(&mnt);
        }
        release_disk();
        set_card(BITCOIN_CARD_NONE);
    }
}

// A file that fills `text` completely counts as too big, because it could be a longer one.
static uint32_t read_psbt(const char *path, size_t *len)
{
    struct fs_file_t f;
    ssize_t n;

    fs_file_t_init(&f);
    if (fs_open(&f, path, FS_O_READ) != 0) {
        return BITCOIN_FILES_READ_FAILED;
    }
    n = fs_read(&f, text, sizeof(text));
    fs_close(&f);

    if (n < 0) {
        return BITCOIN_FILES_READ_FAILED;
    }
    if (n == sizeof(text)) {
        return BITCOIN_FILES_TOO_BIG;
    }
    *len = n;
    return BITCOIN_FILES_OK;
}

static bool has_magic(const uint8_t *data, size_t len)
{
    return len >= sizeof(magic) && memcmp(data, magic, sizeof(magic)) == 0;
}

// The file is a binary PSBT (BIP174), or its base64 as BlueWallet writes it.
// We use a binary file in place, and decode base64 into `raw`.
static uint32_t decode_psbt(size_t len, const uint8_t **data, size_t *data_len, bool *b64)
{
    int rc;

    *b64 = !has_magic(text, len);
    if (!*b64) {
        *data = text;
        *data_len = len;
        return len > BITCOIN_PSBT_FILE_MAX ? BITCOIN_FILES_TOO_BIG : BITCOIN_FILES_OK;
    }

    while (len > 0 && isspace(text[len - 1])) {
        len--;
    }
    rc = base64_decode(raw, sizeof(raw), data_len, text, len);
    if (rc == -ENOMEM) {
        return BITCOIN_FILES_TOO_BIG;
    }
    if (rc != 0 || !has_magic(raw, *data_len)) {
        return BITCOIN_FILES_BAD_PSBT;
    }
    *data = raw;
    return BITCOIN_FILES_OK;
}

// If the card is pulled out, half a file can remain.
// A cut PSBT doesn't parse, so the wallet app will refuse it.
static uint32_t write_file(const char *path, const uint8_t *data, size_t len)
{
    struct fs_file_t f;
    int rc;

    fs_file_t_init(&f);
    if (fs_open(&f, path, FS_O_CREATE | FS_O_WRITE | FS_O_TRUNC) != 0) {
        return BITCOIN_FILES_WRITE_FAILED;
    }
    rc = fs_write(&f, data, len) == (ssize_t)len ? fs_sync(&f) : -EIO;
    if (fs_close(&f) != 0 || rc != 0) {
        return BITCOIN_FILES_WRITE_FAILED;
    }
    return BITCOIN_FILES_OK;
}

static uint32_t save(psbt_t *psbt, const char *name, bool b64)
{
    size_t len = sizeof(raw);
    size_t text_len = 0;
    char path[PATH_SIZE];

    if (psbt_to_bin(psbt, raw, &len) != PSBT_OK) {
        return BITCOIN_FILES_WRITE_FAILED;
    }
    snprintf(path, sizeof(path), MOUNT "/%s", name);
    if (!b64) {
        return write_file(path, raw, len);
    }
    if (base64_encode(text, sizeof(text), &text_len, raw, len) != 0) {
        return BITCOIN_FILES_WRITE_FAILED;
    }
    return write_file(path, text, text_len);
}

// The review screen on the panel shows the transaction and takes the approval.
static uint32_t sign(psbt_t *psbt, const char *signed_name, bool b64)
{
    if (psbt_sign(psbt, &bitcoin_service, NULL) != PSBT_OK) {
        return BITCOIN_FILES_NOT_SIGNED;
    }
    uint32_t code = save(psbt, signed_name, b64);
    size_t len = sizeof(text);

    if (code == BITCOIN_FILES_OK && psbt_signatures_to_bin(psbt, text, &len) == PSBT_OK) {
        ur_encoder_init(&codes, text, len);
    }
    return code;
}

// The signed file uses the encoding of the file it came from.
// The list only has names that end in ".psbt", in any case.
// The source is never opened for writing.
static uint32_t sign_file(const char *name)
{
    char path[PATH_SIZE];
    char signed_name[SIGNED_SIZE];
    psbt_t psbt;
    const uint8_t *data = NULL;
    size_t data_len = 0;
    size_t len = 0;
    bool b64 = false;
    uint32_t code;

    if (card != BITCOIN_CARD_MOUNTED) {
        return BITCOIN_FILES_NO_CARD;
    }
    if (strlen(name) < strlen(".psbt")) {
        return BITCOIN_FILES_READ_FAILED;
    }
    snprintf(path, sizeof(path), MOUNT "/%s", name);

    code = read_psbt(path, &len);
    if (code == BITCOIN_FILES_OK) {
        code = decode_psbt(len, &data, &data_len, &b64);
    }
    if (code != BITCOIN_FILES_OK) {
        return code;
    }
    if (psbt_create_from_bin(&psbt, data, data_len) != PSBT_OK) {
        return BITCOIN_FILES_BAD_PSBT;
    }
    snprintf(signed_name, sizeof(signed_name), "%.*s-signed.psbt",
             (int)(strlen(name) - strlen(".psbt")), name);
    code = sign(&psbt, signed_name, b64);
    psbt_free(&psbt);
    return code;
}

// If the partition refuses the result,
// the panel has already ended the job with a cancel or a reject.
// We scan the card after every job, because it may have changed during the review.
static void end_sign(uint32_t code, const char *saved)
{
    psa_status_t status = bitcoin_client_files_result(code, saved);

    if (status != PSA_SUCCESS) {
        LOG_INF("card job %u ended on the panel first: %d", code, status);
    }
    set_card(card);
}

// A scan has no file name, so we use the first bytes of the txid, in the order wallets show it.
static bool scan_name(psbt_t *psbt, char name[SCAN_NAME_SIZE])
{
    psbt_kv_t *tx = psbt_find_kv(&psbt->global, PSBT_GLOBAL_UNSIGNED_TX);
    uint8_t id[BITCOIN_TXID_SIZE];

    if (!tx ||
        hash_double_sha256(tx->value_data, tx->value_data_len, id, sizeof(id)) != PSA_SUCCESS) {
        return false;
    }
    snprintf(name, SCAN_NAME_SIZE, "scan-%02x%02x%02x%02x-signed.psbt", id[31], id[30], id[29],
             id[28]);
    return true;
}

static uint32_t sign_scan(const uint8_t *data, size_t len, char name[SCAN_NAME_SIZE])
{
    psbt_t psbt;
    uint32_t code = BITCOIN_FILES_BAD_PSBT;

    if (psbt_create_from_bin(&psbt, data, len) != PSBT_OK) {
        return code;
    }
    if (scan_name(&psbt, name)) {
        code = sign(&psbt, name, true);
    }
    psbt_free(&psbt);
    return code;
}

// Signs a PSBT from the camera.
// We need the card only at the end, to save the signed PSBT.
// Still check it first, so the user doesn't review a transaction that can't be saved.
// The scan runs at the lowest priority, or the decoder thread would miss camera lines.
static void run_scan(void)
{
    char name[SCAN_NAME_SIZE];
    const uint8_t *data = NULL;
    size_t len = 0;
    uint32_t code = BITCOIN_FILES_NO_CARD;

    if (card == BITCOIN_CARD_MOUNTED) {
        k_thread_priority_set(k_current_get(), K_LOWEST_APPLICATION_THREAD_PRIO);
        bool ended = psbt_scan(text, sizeof(text), &data, &len, &code);
        k_thread_priority_set(k_current_get(), PRIORITY);
        if (!ended) {
            LOG_INF("scan ended on the panel");
            return;
        }
    }
    if (code == BITCOIN_FILES_OK) {
        code = sign_scan(data, len, name);
    }
    end_sign(code, code == BITCOIN_FILES_OK ? name : NULL);
}

// An install job writes slot1, and the panel shows it. A commit job doesn't need a card:
// MCUboot installs on the next boot, so we restart once the panel knows.
static void run_install(uint32_t kind)
{
    uint32_t code;
    psa_status_t status;

    if (kind == BITCOIN_JOB_INSTALL_COMMIT) {
        code = install_commit();
    } else {
        code = card == BITCOIN_CARD_MOUNTED ? install_run(kind) : BITCOIN_INSTALL_NO_CARD;
    }
    status = bitcoin_client_files_result(code, NULL);

    if (status != PSA_SUCCESS) {
        LOG_ERR("install result %u refused: %d", code, status);
    }
    if (code == BITCOIN_INSTALL_OK) {
        k_msleep(RESTART_MS);
        LOG_INF("restarting to install");
        sys_reboot(SYS_REBOOT_COLD);
    }
    set_card(card);
}

// The panel shows the fingerprint and the first address from the partition,
// so the user can check the file.
// The list on the panel only has PSBTs, so we don't need to scan again.
static void run_export(void)
{
    char name[EXPORT_NAME_SIZE];
    char path[PATH_SIZE];
    size_t len = 0;
    uint32_t code = BITCOIN_FILES_NO_CARD;
    psa_status_t status;

    if (card == BITCOIN_CARD_MOUNTED) {
        code = export_build((char *)text, sizeof(text), &len, name);
    }
    if (code == BITCOIN_FILES_OK) {
        snprintf(path, sizeof(path), MOUNT "/%s", name);
        code = write_file(path, text, len);
    }
    if (code == BITCOIN_FILES_OK) {
        LOG_INF("wallet saved to %s", path);
    } else {
        LOG_ERR("wallet export failed: %u", code);
    }
    status = bitcoin_client_files_result(code, NULL);
    if (status != PSA_SUCCESS) {
        LOG_INF("export ended on the panel first: %d", status);
    }
}

// Shows the next QR code of the signed PSBT. Loops until the user leaves the screen.
static void show_code(void)
{
    char code[BITCOIN_UR_CODE_MAX + 1];
    size_t len = ur_encode(&codes, next_code, code);
    uint32_t go_on;

    showing = bitcoin_client_show_code(code, len, &go_on) == PSA_SUCCESS && go_on;
    next_code = (next_code + 1) % codes.count;
}

// SHOW_QR only sets a flag. The thread sends the codes between its polls and still checks the card.
static void run_job(uint32_t kind, const char *name)
{
    if (kind == BITCOIN_JOB_SHOW_QR) {
        next_code = 0;
        showing = codes.count > 0;
        return;
    }
    if (kind == BITCOIN_JOB_SIGN && name[0] == '\0') {
        return; // no job
    }
    codes.count = 0; // the job overwrites `text`
    showing = false;
    if (kind == BITCOIN_JOB_SIGN) {
        end_sign(sign_file(name), NULL);
    } else if (kind == BITCOIN_JOB_SIGN_SCAN) {
        run_scan();
    } else if (kind == BITCOIN_JOB_EXPORT) {
        run_export();
    } else {
        run_install(kind);
    }
}

static void sd_thread(void *a, void *b, void *c)
{
    uint32_t polls = 0;
    uint32_t kind = BITCOIN_JOB_SIGN;
    char name[BITCOIN_FILE_NAME_MAX_SIZE];

    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);

    // The panel also shows the firmware state if there is no card.
    set_card(BITCOIN_CARD_NONE);
    for (;;) {
        if (polls++ % CHECK_POLLS == 0) {
            check_card();
            check_fw();
        }
        if (bitcoin_client_files_poll(name, &kind) == PSA_SUCCESS) {
            run_job(kind, name);
        }
        if (showing && polls % CODE_POLLS == 0) {
            show_code();
        }
        k_msleep(POLL_MS);
    }
}

K_THREAD_DEFINE(sd_job, STACK_SIZE, sd_thread, NULL, NULL, NULL, PRIORITY, 0, 0);
