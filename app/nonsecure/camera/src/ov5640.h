// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

// Length of a sensor line in SCLK cycles (HTS), with an SCLK of OV5640_SCLK_MHZ.
// An output line takes two of them.
// The FLPR reads its pixels and turns them into bits in the pause after it (lineqr_threshold()).
// An NS thread runs the rest of the decoder.
// A frame has 1000 lines (VTS), so we get 8.3 frames per second.
// With a shorter line, the FLPR would not have enough time.
#define OV5640_HTS      2400
#define OV5640_SCLK_MHZ 20

/**
 * Resets the sensor and starts CAM_W x CAM_H Y8, with a slow PCLK and a line of OV5640_HTS.
 * Returns 0, -EIO if there is no ACK, or -ENODEV if the chip ID is wrong.
 */
int ov5640_init(void);
