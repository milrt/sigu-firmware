// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "camera.h"
#include "ov5640.h"

#include "../shared/cam_shared.h"

#include <errno.h>
#include <stdlib.h>

#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>

#define SCAN_S 10 // how long cam scan runs without an argument

static uint32_t crc32(const uint8_t *p, uint32_t n)
{
    uint32_t c = 0xffffffff;

    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) {
            c = (c >> 1) ^ (c & 1 ? 0xedb88320 : 0);
        }
    }
    return ~c;
}

static int cmd_init(const struct shell *sh, size_t argc, char **argv)
{
    int err = camera_init();

    if (err == -EIO) {
        shell_error(sh, "No ACK from the sensor. Check SDA, SCL, power and GND.");
    } else if (err == -ENODEV) {
        shell_error(sh, "The chip ID is not 0x5640.");
    } else if (err == -ETIMEDOUT) {
        shell_error(sh, "The FLPR does not stop. Restart.");
    } else if (err) {
        shell_error(sh, "Init failed: %d", err);
    } else {
        // A frame has 1000 lines (VTS), so it takes OV5640_HTS / OV5640_SCLK_MHZ ms.
        uint32_t fps10 = 10000 * OV5640_SCLK_MHZ / OV5640_HTS;

        shell_print(sh,
                    "Streaming %dx%d Y8, HTS %u, %u.%u frames a second. Give the exposure a few "
                    "seconds, then cam scan.",
                    CAM_W, CAM_H, OV5640_HTS, fps10 / 10, fps10 % 10);
    }
    return err;
}

struct scan {
    const struct shell *sh;
    uint32_t matrices;
    uint32_t decoded;
    uint32_t last; // CRC-32 of the last code we printed
};

static void scan_code(int ret, const uint8_t *data, uint32_t n, void *arg)
{
    struct scan *s = arg;

    s->matrices++;
    if (ret <= 0) {
        shell_print(s->sh, "matrix %u: error %d", n, ret);
        return;
    }
    s->decoded++;
    uint32_t crc = crc32(data, (uint32_t)ret);
    if (crc != s->last) {
        shell_print(s->sh, "QR %u, %d bytes: %.*s", n, ret, ret, (const char *)data);
        s->last = crc;
    }
}

// Decodes the codes from the camera and prints each new one. The Camera screen takes codes too.
// While it is open, we only see some of them here.
static int cmd_scan(const struct shell *sh, size_t argc, char **argv)
{
    uint32_t seconds = argc > 1 ? strtoul(argv[1], NULL, 10) : SCAN_S;
    int64_t end = k_uptime_get() + 1000 * (int64_t)seconds;
    uint32_t frames, lost, dropped;
    struct scan s = {.sh = sh};

    if (!camera_counts(&frames, &lost, &dropped)) {
        shell_error(sh, "Run cam init first, or open the Camera screen.");
        return -ENODEV;
    }
    while (k_uptime_get() < end) {
        if (!camera_code(scan_code, &s)) {
            // Sleep long. While this CPU runs, the FLPR has to share the RAM bus with it.
            k_msleep(20);
        }
    }
    uint32_t frames_end, lost_end, dropped_end;
    camera_counts(&frames_end, &lost_end, &dropped_end);
    shell_print(sh, "%u frames: %u matrices, %u decoded, %u not taken, %u lost",
                frames_end - frames, s.matrices, s.decoded, dropped_end - dropped,
                lost_end - lost);
    return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(
    cam_subcmds, SHELL_CMD_ARG(init, NULL, "Start the camera", cmd_init, 1, 0),
    SHELL_CMD_ARG(scan, NULL, "Print the QR codes the camera sees: scan [seconds]", cmd_scan, 1,
                  1),
    SHELL_SUBCMD_SET_END);

SHELL_CMD_REGISTER(cam, &cam_subcmds, "Camera: OV5640 read by the FLPR", NULL);
