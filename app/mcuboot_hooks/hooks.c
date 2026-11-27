// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// MCUboot installs only what the user confirmed on the panel.
// NS writes slot1 and both trailers, so NS alone could ask for an install, a swap back or a resume.
// We run boot_go() ourselves, but first we check the trailers against the install record.
// NS can't write that record (see shared/install_auth.h for the rules):
//   - A request (test or permanent) needs AUTHORIZED and the same SHA-256 of slot1.
//     Otherwise we break the slot1 magic, so MCUboot sees no request.
//     If an AUTHORIZED was not used, it goes back to IDLE.
//   - Before the swap we store SWAPPING and the hash of the app in slot0, for a swap back.
//   - A resume needs SWAPPING. A swap back needs TESTING and that hash in slot1.
//     Otherwise we close the trailer of slot0 (copy_done and image_ok), so MCUboot boots slot0.
//   - An app below the security floor (min_security) never installs.
//     The floor rises to the counter of the new app once we keep it,
//     and only if slot0 holds that app,
//     because then MCUboot has checked its signature. Bootloaders use the counter of b0 instead.
// After boot_go() and before the app runs, SWAPPING becomes TESTING or IDLE.
// So NS never runs while a resume is allowed. If a write fails, we don't boot.
// boot_perform_update_hook() refuses every swap that boot_go_hook() did not allow,
// and checks again on its own: it reads the record again, which must be SWAPPING.
// If the swap starts on this boot, it also hashes slot1 again.
// On a resume slot1 is half moved, so it can only check the state.
// To resist glitches, each decision is a value far from 0 and far from its opposite (YES, NO),
// and we test it twice. So one skipped branch can't open a swap.
// Before boot_go() we also read the record and the trailer of slot0 again,
// and boot only if slot0 is closed or our own swap runs.

#include "shared/fw_image.h"
#include "shared/install_auth.h"
#include <psa/crypto.h>
#include <string.h>
#include <zephyr/devicetree.h>
#include <zephyr/storage/flash_map.h>
#include "bootutil/boot_hooks.h"
#include "bootutil/boot_public_hooks.h"
#include "bootutil/bootutil.h"
#include "bootutil/bootutil_log.h"
#include "bootutil/bootutil_public.h"
#include "bootutil/fault_injection_hardening.h"
#include "bootutil/image.h"
#include "flash_map_backend/flash_map_backend.h"
#include "sysflash/sysflash.h"

BOOT_LOG_MODULE_DECLARE(mcuboot);

#define AUTH_ID PARTITION_ID(sigu_install_partition)
#define S0_ADDR DT_REG_ADDR(DT_NODELABEL(s0_partition))
#define S1_ADDR DT_REG_ADDR(DT_NODELABEL(s1_partition))
#define CHUNK 256

// From bootutil_public.c. Only the private bootutil_priv.h declares it.
int boot_write_copy_done(const struct flash_area *fap);
int boot_write_image_ok(const struct flash_area *fap);

// A single bit flip or a zeroed register gives neither of these.
#define YES 0x3CA55AC3u
#define NO 0xC35AA53Cu

static volatile uint32_t swap_allowed = NO;
// YES if the record was already SWAPPING at the start of this boot. Then slot1 may be half moved.
static volatile uint32_t resuming = NO;

static bool auth_read(install_auth_t *auth)
{
    const struct flash_area *fa;
    uint8_t area[INSTALL_AUTH_AREA_SIZE];
    int rc;

    if (flash_area_open(AUTH_ID, &fa) != 0) {
        return false;
    }
    rc = flash_area_read(fa, 0, area, sizeof(area));
    flash_area_close(fa);
    if (rc != 0) {
        return false;
    }
    install_auth_parse(area, auth);
    return true;
}

// Writes `auth` as the next copy if it differs from `before`.
// If we lose power in the middle, the copy before it is still there.
static bool auth_store(const install_auth_t *before, install_auth_t *auth)
{
    const struct flash_area *fa;
    uint8_t rec[INSTALL_AUTH_COPY_SIZE];
    uint32_t off;
    int rc;

    if (memcmp(before, auth, sizeof(*auth)) == 0) {
        return true;
    }
    BOOT_LOG_INF("sigu: record %d -> %d, min_security %u, pending %u", (int)before->state,
                 (int)auth->state, (unsigned int)auth->min_security, (unsigned int)auth->pending);
    off = install_auth_encode(auth, rec);
    if (flash_area_open(AUTH_ID, &fa) != 0) {
        return false;
    }
    rc = flash_area_write(fa, off, rec, sizeof(rec));
    flash_area_close(fa);
    if (rc != 0) {
        BOOT_LOG_ERR("sigu: cannot write the install record");
    }
    return rc == 0;
}

static install_auth_swap_t swap_type(void)
{
    switch (boot_swap_type_multi(0)) {
    case BOOT_SWAP_TYPE_TEST:
        return INSTALL_AUTH_SWAP_TEST;
    case BOOT_SWAP_TYPE_PERM:
        return INSTALL_AUTH_SWAP_PERM;
    case BOOT_SWAP_TYPE_REVERT:
        return INSTALL_AUTH_SWAP_REVERT;
    default:
        return INSTALL_AUTH_SWAP_NONE;
    }
}

static bool slot0_state(install_auth_slot0_t *slot0)
{
    struct boot_swap_state st;

    if (boot_read_swap_state_by_id(FLASH_AREA_IMAGE_PRIMARY(0), &st) != 0) {
        return false;
    }
    slot0->magic = st.magic == BOOT_MAGIC_GOOD;
    slot0->copy_done = st.copy_done == BOOT_FLAG_SET;
    slot0->image_ok = st.image_ok == BOOT_FLAG_SET;
    return true;
}

// copy_done stops a resume (swap_status_source()), and image_ok stops a swap back.
// We read the flags back, because for a resume this write is the only protection.
static bool close_slot0(void)
{
    const struct flash_area *fa;
    struct boot_swap_state st;
    bool ok = false;

    BOOT_LOG_WRN("sigu: slot0 trailer not from an install, closing it");
    if (flash_area_open(FLASH_AREA_IMAGE_PRIMARY(0), &fa) != 0) {
        return false;
    }
    if (boot_read_swap_state(fa, &st) == 0) {
        if (st.copy_done != BOOT_FLAG_SET) {
            (void)boot_write_copy_done(fa);
        }
        if (st.image_ok != BOOT_FLAG_SET) {
            (void)boot_write_image_ok(fa);
        }
        ok = boot_read_swap_state(fa, &st) == 0 && st.copy_done == BOOT_FLAG_SET &&
             st.image_ok == BOOT_FLAG_SET;
    }
    flash_area_close(fa);
    if (!ok) {
        BOOT_LOG_ERR("sigu: cannot close the slot0 trailer");
    }
    return ok;
}

// Breaks the magic, so that MCUboot sees no request.
// If this write fails, boot_perform_update_hook() still refuses the swap.
static void drop_request(void)
{
    const struct flash_area *fa;
    uint8_t zero[BOOT_MAGIC_ALIGN_SIZE] = {0};

    if (flash_area_open(FLASH_AREA_IMAGE_SECONDARY(0), &fa) != 0) {
        return;
    }
    (void)flash_area_write(fa, flash_area_get_size(fa) - sizeof(zero), zero, sizeof(zero));
    flash_area_close(fa);
}

static bool area_read(void *ctx, uint32_t off, void *buf, size_t len)
{
    const struct flash_area *fa = ctx;

    return off <= flash_area_get_size(fa) && len <= flash_area_get_size(fa) - off &&
           flash_area_read(fa, off, buf, len) == 0;
}

// Reads the security counter of the image in a slot and hashes the whole signed image,
// the same way as firmware.c does for the panel.
static void image_read(uint8_t area_id, install_auth_image_t *out)
{
    const struct flash_area *fa;
    uint8_t buf[CHUNK];
    uint8_t info[FW_IMAGE_TLV_INFO_SIZE];
    psa_hash_operation_t op = PSA_HASH_OPERATION_INIT;
    fw_image_t img;
    uint32_t total;
    size_t len;
    bool ok;

    memset(out, 0, sizeof(*out));
    if (psa_crypto_init() != PSA_SUCCESS || flash_area_open(area_id, &fa) != 0) {
        return;
    }
    ok = area_read((void *)fa, 0, buf, FW_IMAGE_HEADER_SIZE) && fw_image_parse(buf, &img) &&
         area_read((void *)fa, fw_image_tlv_offset(&img), info, sizeof(info)) &&
         fw_image_total(&img, info, &total) && total <= flash_area_get_size(fa) &&
         fw_image_security(&img, area_read, (void *)fa, &out->security) &&
         psa_hash_setup(&op, PSA_ALG_SHA_256) == PSA_SUCCESS;
    for (uint32_t off = 0; ok && off < total; off += CHUNK) {
        size_t n = total - off < CHUNK ? total - off : CHUNK;

        ok = area_read((void *)fa, off, buf, n) && psa_hash_update(&op, buf, n) == PSA_SUCCESS;
    }
    flash_area_close(fa);
    if (!ok) {
        psa_hash_abort(&op);
        return;
    }
    out->ok = psa_hash_finish(&op, out->hash, sizeof(out->hash), &len) == PSA_SUCCESS &&
              len == sizeof(out->hash);
    out->is_boot = img.load_addr == S0_ADDR || img.load_addr == S1_ADDR;
}

// Why we dropped a request, for the log.
static const char *drop_reason(const install_auth_t *auth, const install_auth_image_t *slot1)
{
    if (!slot1->ok) {
        return "slot1 unreadable";
    }
    if (auth->state != INSTALL_AUTH_AUTHORIZED) {
        return "no OK on the panel";
    }
    if (memcmp(slot1->hash, auth->hash, INSTALL_AUTH_HASH_SIZE) != 0) {
        return "slot1 is not the image the panel showed";
    }
    return "below min_security";
}

// Keeps `pending` only if slot0 holds the authorized image.
// Hashing slot0 takes about as long as MCUboot's own check,
// but we only do it on the boots of an install.
static void check_kept(install_auth_t *auth)
{
    install_auth_image_t now;

    if (auth->pending != 0) {
        image_read(FLASH_AREA_IMAGE_PRIMARY(0), &now);
        install_auth_check_kept(auth, &now);
    }
}

// Returns NO if we must not boot.
static uint32_t check(void)
{
    install_auth_t before;
    install_auth_t auth;
    install_auth_slot0_t slot0;
    install_auth_swap_t swap;
    install_auth_image_t slot1;
    install_auth_image_t now;

    swap_allowed = NO;
    resuming = NO;
    if (!auth_read(&auth) || !slot0_state(&slot0)) {
        BOOT_LOG_ERR("sigu: cannot read the install record or the slot0 trailer");
        return NO;
    }
    before = auth;
    // In the middle of our swap slot0 is half moved, so its hash can't match yet.
    // settle() checks it after the swap.
    if (auth.state != INSTALL_AUTH_SWAPPING) {
        check_kept(&auth);
    }
    if (install_auth_at_boot(&auth, &slot0) && !close_slot0()) {
        return NO;
    }
    if (!auth_store(&before, &auth)) {
        return NO;
    }
    // There was a reset in the middle of our swap, so let MCUboot finish it.
    // SWAPPING only exists while our own swap runs, and settle() clears it before NS runs.
    // Don't change anything, slot1 is half moved.
    if (auth.state == INSTALL_AUTH_SWAPPING) {
        resuming = YES;
        swap_allowed = YES;
        return YES;
    }
    before = auth;
    swap = swap_type();
    if (swap == INSTALL_AUTH_SWAP_NONE) {
        // An authorization is only valid for the next boot.
        auth.state = auth.state == INSTALL_AUTH_AUTHORIZED ? INSTALL_AUTH_IDLE : auth.state;
        return auth_store(&before, &auth) ? YES : NO;
    }
    image_read(FLASH_AREA_IMAGE_SECONDARY(0), &slot1);
    if (!install_auth_may_swap(&auth, swap, &slot1)) {
        if (swap == INSTALL_AUTH_SWAP_REVERT) {
            BOOT_LOG_WRN("sigu: swap back not to the app before the install, dropped");
            if (!close_slot0()) {
                return NO;
            }
        } else {
            BOOT_LOG_WRN("sigu: install dropped: %s (security %u)", drop_reason(&auth, &slot1),
                         (unsigned int)slot1.security);
            drop_request();
        }
        auth.state = auth.state == INSTALL_AUTH_AUTHORIZED ? INSTALL_AUTH_IDLE : auth.state;
        return auth_store(&before, &auth) ? YES : NO;
    }
    if (swap != INSTALL_AUTH_SWAP_REVERT) {
        // Without a valid app in slot0 the hash is zero, so there is nothing to swap back to.
        image_read(FLASH_AREA_IMAGE_PRIMARY(0), &now);
        memcpy(auth.revert, now.hash, sizeof(auth.revert));
    }
    // Store SWAPPING before the swap starts, so that a reset in the middle can resume it.
    install_auth_start(&auth, swap, &slot1);
    // Check the same rule again, so that a skipped branch above can't store SWAPPING.
    if (!install_auth_may_run(&auth, swap, &slot1)) {
        BOOT_LOG_ERR("sigu: swap failed the second check");
        return NO;
    }
    if (!auth_store(&before, &auth)) {
        return NO;
    }
    BOOT_LOG_INF("sigu: swap type %d authorized", (int)swap);
    swap_allowed = YES;
    return YES;
}

// Runs after check() and before boot_go(), and reads everything from flash again.
// The trailer of slot0 must be closed,
// unless our swap runs or a test app waits for its confirmation.
// In other words, check() would have nothing to close now.
static uint32_t verify_closed(void)
{
    install_auth_t auth;
    install_auth_slot0_t slot0;

    if (!auth_read(&auth) || !slot0_state(&slot0)) {
        return NO;
    }
    if (install_auth_at_boot(&auth, &slot0)) {
        BOOT_LOG_ERR("sigu: slot0 trailer still open");
        return NO;
    }
    return YES;
}

// Checks a swap a second time, independent of check(). It reads the record and slot1 again.
static uint32_t verify_swap(void)
{
    install_auth_t auth;
    install_auth_image_t slot1;

    if (!auth_read(&auth) || auth.state != INSTALL_AUTH_SWAPPING) {
        return NO;
    }
    // An earlier boot checked slot1 and stored SWAPPING.
    if (resuming == YES) {
        return YES;
    }
    image_read(FLASH_AREA_IMAGE_SECONDARY(0), &slot1);
    if (!install_auth_may_run(&auth, swap_type(), &slot1)) {
        return NO;
    }
    return YES;
}

// The swap is done, or there was none. NS must not run while SWAPPING still allows a resume.
static uint32_t settle(void)
{
    install_auth_t before;
    install_auth_t auth;
    install_auth_slot0_t slot0;

    if (!auth_read(&auth)) {
        return NO;
    }
    if (auth.state != INSTALL_AUTH_SWAPPING) {
        return YES;
    }
    if (!slot0_state(&slot0)) {
        return NO;
    }
    before = auth;
    // boot_go() returned, so MCUboot has checked slot0.
    // If slot1 had a bad signature, there was no swap and slot0 still holds the old app.
    check_kept(&auth);
    install_auth_after_swap(&auth, &slot0);
    if (auth.state == INSTALL_AUTH_SWAPPING) {
        BOOT_LOG_ERR("sigu: swap not finished");
        return NO;
    }
    return auth_store(&before, &auth) ? YES : NO;
}

// If this fails it returns FIH_FAILURE, and MCUboot's main() panics.
fih_ret boot_go_hook(struct boot_rsp *rsp)
{
    FIH_DECLARE(fih_rc, FIH_FAILURE);
    volatile uint32_t checked;
    volatile uint32_t closed = NO;
    volatile uint32_t settled = NO;

    checked = check();
    if (checked != YES) {
        FIH_RET(FIH_FAILURE);
    }
    closed = verify_closed();
    if (checked != YES || closed != YES) {
        FIH_RET(FIH_FAILURE);
    }
    FIH_CALL(boot_go, fih_rc, rsp);
    if (FIH_NOT_EQ(fih_rc, FIH_SUCCESS)) {
        FIH_RET(fih_rc);
    }
    settled = settle();
    if (settled != YES) {
        FIH_RET(FIH_FAILURE);
    }
    if (checked != YES || closed != YES || settled != YES) {
        FIH_RET(FIH_FAILURE);
    }
    FIH_RET(fih_rc);
}

// Returning 0 skips the swap. MCUboot then validates slot0 and boots it. Image 0 is the app.
// Image 1 is MCUboot itself (the NCS second stage):
// a bootloader in slot1 is copied to the inactive s0/s1.
// Both come from slot1, which check() has read, so either one may run, once.
int boot_perform_update_hook(int img_index, struct image_header *img_head,
                             const struct flash_area *area)
{
    volatile uint32_t again = NO;

    (void)img_head;
    (void)area;
    if (swap_allowed != YES) {
        BOOT_LOG_ERR("sigu: swap of image %d not checked, skipped", img_index);
        return 0;
    }
    again = verify_swap();
    if (again != YES) {
        swap_allowed = NO;
        BOOT_LOG_ERR("sigu: swap of image %d failed the second check, skipped", img_index);
        return 0;
    }
    if (swap_allowed == YES && again == YES) {
        swap_allowed = NO;
        return BOOT_HOOK_REGULAR;
    }
    return 0;
}

int boot_read_image_header_hook(int img_index, int slot, struct image_header *img_head)
{
    (void)img_index;
    (void)slot;
    (void)img_head;
    return BOOT_HOOK_REGULAR;
}

fih_ret boot_image_check_hook(int img_index, int slot)
{
    (void)img_index;
    (void)slot;
    FIH_RET(FIH_BOOT_HOOK_REGULAR);
}

int boot_read_swap_state_primary_slot_hook(int image_index, struct boot_swap_state *state)
{
    (void)image_index;
    (void)state;
    return BOOT_HOOK_REGULAR;
}

int boot_copy_region_post_hook(int img_index, const struct flash_area *area, size_t size)
{
    (void)img_index;
    (void)area;
    (void)size;
    return 0;
}

int boot_serial_uploaded_hook(int img_index, const struct flash_area *area, size_t size)
{
    (void)img_index;
    (void)area;
    (void)size;
    return 0;
}

int boot_img_install_stat_hook(int image_index, int slot, int *img_install_stat)
{
    (void)image_index;
    (void)slot;
    (void)img_install_stat;
    return BOOT_HOOK_REGULAR;
}
