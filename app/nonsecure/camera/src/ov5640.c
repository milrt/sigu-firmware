// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ov5640.h"
#include "../shared/cam_shared.h"

#include <errno.h>
#include <stddef.h>

#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/kernel.h>

struct ov5640_reg {
    uint16_t addr;
    uint8_t val;
};

#include "ov5640_regs.h"

// SCCB is the gpio-i2c bus cam_i2c of the board.
#define CAM_I2C DT_NODELABEL(cam_i2c)
BUILD_ASSERT(DT_NODE_HAS_STATUS_OKAY(CAM_I2C), "the board has no cam_i2c bus");

#define ADDR 0x3c

#define CHIP_ID_HI 0x300a
#define CHIP_ID_LO 0x300b

// Converts microseconds to sensor lines, rounded to the nearest line.
#define LINES(us) (((us) * OV5640_SCLK_MHZ + OV5640_HTS / 2) / OV5640_HTS)

BUILD_ASSERT(LINES(10000) < 256, "the exposure limits are written as a low byte");

// Our changes for the FLPR, written after Zephyr's tables.
static const struct ov5640_reg ov5640_sigu[] = {
    {0x4300, 0x10}, // Y8: one byte per pixel, only the luma
    {0x501f, 0x00}, // the ISP YUV path
    {0x4740, 0x2d}, // no PCLK outside HREF and VSYNC: a line is CAM_W edges, no HREF pin needed
    // The FLPR needs a PCLK of about 5 MHz, and time for lineqr_threshold() between two lines.
    // But the sensor clock itself must stay fast:
    // with the system divider at 15, every pixel is bright, even in the dark.
    // So we use divider 4 (SCLK 20 MHz), PCLK divider 8 (5 MHz), and a long line (HTS, at the end).
    {0x3035, 0x41},
    {0x3824, 0x08},
    // Take a square from the center of the sensor and scale it to CAM_W x CAM_H.
    // A QR code is square, so the sides of the 4:3 frame would only waste RAM.
    // The rows are the same as in Zephyr's QVGA setup (2 to 1953), the columns are 332 to 2291.
    // After the 2x subsampling and the offsets, both give 972 pixels for the ISP.
    {0x3800, 332 >> 8},
    {0x3801, 332 & 0xff},
    {0x3804, 2291 >> 8},
    {0x3805, 2291 & 0xff},
    {0x3808, CAM_W >> 8},
    {0x3809, CAM_W & 0xff},
    {0x380a, CAM_H >> 8},
    {0x380b, CAM_H & 0xff},
    // Set the lens to 672 of 1023, for a phone at about 20 cm.
    // In its rest position only things far away are sharp.
    // A focus sweep on the DK was best between 640 and 704.
    {0x3602, (672 & 15) << 4},
    {0x3603, 672 >> 4},
    // Turn off the gamma curve.
    // It makes dark modules brighter and compresses the bright end,
    // and the FLPR only sees the top 3 bits.
    {0x5000, 0x87},
    // Measure the exposure in the middle of the frame, where the code is.
    // The weights are a 4 x 4 grid with 4 bits per zone:
    // 15 for the 4 zones in the middle, 1 for the 12 around them.
    // With Zephyr's weights a dark room counted as much as the phone,
    // and the white of the code only reached level 4 of 7.
    {0x5688, 0x11},
    {0x5689, 0x11},
    {0x568a, 0xf1},
    {0x568b, 0x1f},
    {0x568c, 0xf1},
    {0x568d, 0x1f},
    {0x568e, 0x11},
    {0x568f, 0x11},
    // The target for that average.
    // A code with its white border has an average of about 0.65 of white.
    // So a target of 136 to 152 puts white near 220, which is level 6 to 7.
    // Zephyr's target was 40 to 48.
    // The gamma curve is off, so the average is linear, like the pixels.
    {0x3a0f, 0x98}, // the stable range starts below this
    {0x3a10, 0x88}, // and above this
    {0x3a1b, 0xa0}, // leave the stable range above this
    {0x3a1e, 0x80}, // or below this
    {0x3a11, 0xd0}, // above this the exposure halves at once
    {0x3a1f, 0x40}, // below this it doubles at once
    // The high bytes of the exposure limits. The low bytes are at the end.
    {0x3a02, 0x00},
    {0x3a14, 0x00},
    {0x3a08, 0x00},
    {0x3a0a, 0x00},
    {0x3a18, 0x01}, // the maximum gain, 0x1ff: 32x in 1/16 steps
    {0x3a19, 0xff},
    // The line length, and the auto exposure limits in lines. The exposure is at most 10 ms.
    // In that time a hand-held phone moves less than a pixel,
    // and after a dark scene the auto exposure recovers quickly.
    // The gain makes up for the missing light, and its noise is far below one of the 8 levels.
    // The band steps are 10 ms for 50 Hz light and 8.3 ms for 60 Hz.
    // Zephyr's values are for a shorter line.
    {0x380c, OV5640_HTS >> 8},
    {0x380d, OV5640_HTS & 0xff},
    {0x3a03, LINES(10000)}, // the longest exposure under 60 Hz light
    {0x3a15, LINES(10000)}, // and under 50 Hz light
    {0x3a09, LINES(10000)}, // the band step for 50 Hz
    {0x3a0b, LINES(8333)},  // and for 60 Hz
};

static const struct device *const bus = DEVICE_DT_GET(CAM_I2C);

static int reg_write(uint16_t reg, uint8_t val)
{
    const uint8_t buf[] = {reg >> 8, reg & 0xff, val};

    return i2c_write(bus, buf, sizeof(buf), ADDR);
}

// Reads a register over SCCB.
// This takes two transfers, each with its own stop: first the register address, then the byte.
static int reg_read(uint16_t reg, uint8_t *val)
{
    const uint8_t buf[] = {reg >> 8, reg & 0xff};
    int err = i2c_write(bus, buf, sizeof(buf), ADDR);

    return err ? err : i2c_read(bus, val, 1, ADDR);
}

static int table_write(const struct ov5640_reg *table, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        int err = reg_write(table[i].addr, table[i].val);
        if (err) {
            return err;
        }
    }
    return 0;
}

int ov5640_init(void)
{
    uint8_t hi;
    uint8_t lo;
    int err;

    if (!device_is_ready(bus)) {
        return -ENODEV;
    }
    err = reg_read(CHIP_ID_HI, &hi);
    if (!err) {
        err = reg_read(CHIP_ID_LO, &lo);
    }
    if (err) {
        return err;
    }
    if (hi != 0x56 || lo != 0x40) {
        return -ENODEV;
    }

    // Reset like Zephyr's driver does: write all registers, then do the software reset.
    err = reg_write(0x3103, 0x11);
    if (!err) {
        err = reg_write(0x3008, 0x82);
    }
    if (err) {
        return err;
    }
    k_msleep(5);

    err = table_write(ov5640_common, ARRAY_SIZE(ov5640_common));
    if (!err) {
        err = table_write(ov5640_dvp, ARRAY_SIZE(ov5640_dvp));
    }
    if (!err) {
        err = table_write(ov5640_qvga, ARRAY_SIZE(ov5640_qvga));
    }
    if (!err) {
        err = table_write(ov5640_sigu, ARRAY_SIZE(ov5640_sigu));
    }
    if (err) {
        return err;
    }
    return reg_write(0x3008, 0x02); // power up and start streaming
}
