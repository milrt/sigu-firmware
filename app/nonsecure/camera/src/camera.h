// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>
#include <stdint.h>

/**
 * Sets up the sensor and starts the FLPR, which then reads frames and looks for a QR code.
 * Returns 0 or a negative errno: -ETIMEDOUT if the FLPR doesn't stop for a new setup,
 * -EIO if the sensor sends no ACK, -ENODEV if it is the wrong chip.
 */
int camera_init(void);

/**
 * Stops the FLPR and the decoder. The sensor keeps running.
 * Returns 0, or -ETIMEDOUT if the FLPR doesn't stop.
 */
int camera_stop(void);

/**
 * Gets the result for camera_code().
 * `ret` is the length of `data` or a LINEQR_ERR_*, and `n` is the number of modules per side.
 * `data` is only valid during the call, and fn may write to it.
 */
typedef void (*camera_code_fn)(int ret, uint8_t *data, uint32_t n, void *arg);

/**
 * Takes the matrix of a frame, decodes it and calls fn.
 * Returns false if there is none, or if another call is running.
 * The shell and the Camera screen both take matrices, and each matrix goes to only one of them.
 */
bool camera_code(camera_code_fn fn, void *arg);

/**
 * Turn this on for a scan. The scan then gets every code and the Camera screen gets none.
 * The panel also shows fewer pictures while codes come in, to leave more time for the decoder.
 */
void camera_scan(bool on);

/**
 * Returns the counters since camera_init():
 * frames that went through the decoder, how many of them were lost,
 * and matrices that camera_code() didn't take in time. Returns false if the camera is not running.
 */
bool camera_counts(uint32_t *frames, uint32_t *lost, uint32_t *dropped);
