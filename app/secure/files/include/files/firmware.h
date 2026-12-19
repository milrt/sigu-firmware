// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The facts about an install on the panel that don't come from NS:
// the images in slot0 and slot1 as the partition reads them,
// and the install record that tells MCUboot what it may install.

#pragma once

#include "shared/fw_image.h"
#include "shared/install_auth.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// A signed image that the partition read itself from slot0 or slot1.
// NS can't read the secure half of slot0.
// NS can change slot1 after we hashed it, but then MCUboot sees another hash and installs nothing.
typedef struct {
    bool ok;
    uint8_t major;
    uint8_t minor;
    uint16_t revision;
    bool is_boot;          // linked for s0 or s1, so it is a bootloader and not an app
    bool has_boot_version; // has a valid fw_info, as b0 reads it
    uint32_t boot_version;
    uint32_t security; // its security counter (protected TLV), 0 if none
    uint8_t sha256[INSTALL_AUTH_HASH_SIZE];
    char hash[FW_IMAGE_HASH_TEXT_SIZE]; // the first hex characters of sha256
} firmware_image_t;

// The running app.
// The first call hashes slot0, later calls return the same result.
// slot0 doesn't change before the next reset.
const firmware_image_t *firmware_now(void);

// Reads the header of the running app from slot0, without a hash. Returns false if slot0 has none.
bool firmware_now_header(fw_image_t *img);

// Hashes the image that NS wrote to slot1. `ok` is false if slot1 doesn't hold a signed image.
void firmware_staged(firmware_image_t *out);

// The security floor in the install record. MCUboot doesn't install an app below it.
uint32_t firmware_min_security(void);

// Writes AUTHORIZED with `sha256`, so MCUboot may install that image on the next boot.
// Returns one of BITCOIN_INSTALL_*:
// PENDING while the last install still swaps or runs as a test,
// or WRITE_FAILED if the write failed. MCUboot clears PENDING on the boot after the confirm.
uint32_t firmware_authorize(const uint8_t sha256[INSTALL_AUTH_HASH_SIZE]);

// Returns true if the last install didn't happen:
// MCUboot refused the image, swapped a test app back, or never started the swap.
// We see that when the record is IDLE and still has the authorized hash, but no image in slot0,
// s0 or s1 has that hash.
// The first call clears the hash in the record, so this is only true on one boot.
// Later calls return the same answer.
bool firmware_install_failed(void);

// The flash backend: firmware_flash.c on the device, sim/src/firmware_flash.c in the sim.
// A read past the end returns false.
bool firmware_slot0_read(uint32_t off, void *buf, size_t len);
uint32_t firmware_slot0_size(void);
bool firmware_slot1_read(uint32_t off, void *buf, size_t len);
uint32_t firmware_slot1_size(void);
// The two bootloader slots of b0. They have the same size.
bool firmware_s0_read(uint32_t off, void *buf, size_t len);
bool firmware_s1_read(uint32_t off, void *buf, size_t len);
uint32_t firmware_boot_size(void);
// Returns true if `load_addr` is the start of s0 or s1, so the image is a bootloader.
// NS checks it the same way. NCS signs the app with ROM_FIXED too, so that flag doesn't help here.
bool firmware_is_boot_addr(uint32_t load_addr);
// The b0 version in the fw_info of the image in slot1. Returns false if there is no valid one.
bool firmware_slot1_boot_version(uint32_t *version);
// Reads both copies of the install record.
void firmware_auth_read(uint8_t area[INSTALL_AUTH_AREA_SIZE]);
// Writes one copy at `off` in the record area. `rec` must be 4-byte aligned.
bool firmware_auth_write(uint32_t off, const uint8_t rec[INSTALL_AUTH_COPY_SIZE]);
