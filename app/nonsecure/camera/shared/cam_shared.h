// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Memory shared by NS (src/camera.c, src/cam_take.c) and the FLPR program (flpr/capture.c).
// Both compilers must use the same layout, so it only has fixed-width fields.

#pragma once

#include <stdint.h>

#define CAM_W     480
#define CAM_H     480
#define CAM_STACK 128 // FLPR stack, in words

// The FLPR sends the lines to NS through a ring of CAM_RING slots,
// with 1 bit per pixel (lineqr_threshold()).
// The tag of a slot has the frame number in the top 16 bits and the line in the low 15.
// CAM_TAG_END marks the end of a frame.
// Such a slot has no bits, and its line field is the number of lines in the frame.
// The ring holds 61 ms of lines.
// NS can stop for that long while the partition runs:
// the panel takes 115 ms for a full frame, but draws it in bands.
#define CAM_RING    256 // a power of 2
#define CAM_BITS    (CAM_W / 8)
#define CAM_TAG_END 0x8000u

_Static_assert((CAM_RING & (CAM_RING - 1)) == 0, "a slot is the entry number masked");

// The camera on P2. VIO bit n is not P2.n on the nRF54L15:
// VIO0 = P2.1, VIO1 = P2.2, VIO2 = P2.4, VIO4 = P2.0.
#define CAM_PIN_D5   1 // P2.1, VIO0
#define CAM_PIN_D6   2 // P2.2, VIO1
#define CAM_PIN_D7   4 // P2.4, VIO2
#define CAM_PIN_PCLK 0 // P2.0, VIO4

#define CAM_VIO_PCLK (1u << 4)

#define CAM_STAGE_IDLE 1 // the program runs, but `run` is 0
#define CAM_STAGE_READ 2 // it reads lines or waits for one

struct cam_shared {
    uint32_t stack_top;      // set by NS, the FLPR start code loads it first
    volatile uint32_t run;   // set by NS: 1 reads frames, 0 stops. NS empties the ring before 1.
    volatile uint32_t stage; // CAM_STAGE_*, 0 before the program runs

    // The ring. The FLPR writes a slot and then adds 1 to ring_seq.
    // NS adds 1 to ring_ack when it is done with a slot. Both use slot n % CAM_RING for entry n.
    // If each side had its own slot index, it could get out of step with the counters.
    // NS sets `ratio`, the dark ratio for lineqr_threshold(),
    // and the FLPR reads it at the start of a frame.
    volatile uint32_t ring_seq;
    volatile uint32_t ring_ack;
    volatile uint32_t ratio;

    uint8_t line[CAM_W]; // only for the FLPR: the raw line, one VIO byte per pixel
    uint32_t tag[CAM_RING];
    uint8_t ring[CAM_RING][CAM_BITS];
    uint32_t stack[CAM_STACK];
};
