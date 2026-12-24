// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "psbt_scan.h"

#include "../../camera/src/camera.h"
#include "../../camera/src/ur.h"
#include "bitcoin/bitcoin_client.h"
#include "card_detect.h"

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(psbt_scan);

// Sleep between two checks for a code. A busy CPU slows down the FLPR, they share the RAM bus.
#define LOOK_MS 20
// Report at least this often, so we notice soon when the user cancels.
#define REPORT_MS 500

static ur_t ur;

static void take_code(int ret, uint8_t *data, uint32_t n, void *arg)
{
    ur_result_t *result = arg;

    ARG_UNUSED(n);
    if (ret > 0) {
        *result = ur_code(&ur, data, (size_t)ret);
    }
}

// False when the user left the scan.
static bool report(void)
{
    uint32_t have;
    uint32_t count;
    uint32_t go_on;

    ur_progress(&ur, &have, &count);
    return bitcoin_client_scan_progress((uint8_t)have, (uint8_t)count, &go_on) == PSA_SUCCESS &&
           go_on;
}

// Reads codes until the PSBT is complete. False when the user left the scan.
static bool receive(uint32_t *code)
{
    uint32_t frames, lost, dropped;
    int64_t next_report = 0;

    for (;;) {
        ur_result_t result = UR_IGNORED;
        bool looked = camera_code(take_code, &result);

        if (result == UR_TOO_BIG) {
            *code = BITCOIN_FILES_TOO_BIG;
            return true;
        }
        if (result != UR_IGNORED || k_uptime_get() >= next_report) {
            next_report = k_uptime_get() + REPORT_MS;
            if (!report()) {
                return false;
            }
            if (!card_present()) {
                *code = BITCOIN_FILES_NO_CARD;
                return true;
            }
            if (result == UR_COMPLETE) {
                *code = BITCOIN_FILES_OK;
                return true;
            }
            // Whoever started the camera (shell or Camera screen) may have stopped it.
            if (!camera_counts(&frames, &lost, &dropped)) {
                *code = BITCOIN_FILES_NO_CAMERA;
                return true;
            }
        }
        if (!looked) {
            k_msleep(LOOK_MS);
        }
    }
}

// Turns on the camera if needed and runs receive().
// The panel asks for pictures only after our first report,
// so the camera thread doesn't start the camera at the same time.
static bool scan(uint32_t *code)
{
    uint32_t frames, lost, dropped;
    bool was_on = camera_counts(&frames, &lost, &dropped);
    bool ended = true;
    int err = 0;

    camera_scan(true);
    if (!was_on) {
        err = camera_init();
    }
    if (!err) {
        ended = receive(code);
        camera_counts(&frames, &lost, &dropped);
        LOG_INF("scan: %u frames, %u lost, %u codes not taken", frames, lost, dropped);
    } else {
        LOG_ERR("no camera: %d", err);
        *code = BITCOIN_FILES_NO_CAMERA;
    }
    if (!was_on) {
        camera_stop();
    }
    camera_scan(false);
    return ended;
}

bool psbt_scan(uint8_t *buf, size_t size, const uint8_t **psbt, size_t *len, uint32_t *code)
{
    ur_init(&ur, buf, size);
    if (!scan(code)) {
        return false;
    }
    if (*code == BITCOIN_FILES_OK && !ur_psbt(&ur, psbt, len)) {
        *code = BITCOIN_FILES_BAD_PSBT;
    }
    return true;
}
