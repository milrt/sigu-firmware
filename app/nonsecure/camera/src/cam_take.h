// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The NS half of the camera decoder.
// It takes the 1-bit lines from the FLPR out of the ring of a cam_shared and runs the rest
// of the QR decoder on them. It also makes the viewfinder picture.
// It doesn't use Zephyr, so host tools can run it too.

#pragma once

#include <stdint.h>

#include <lineqr.h>

#include "../shared/cam_shared.h"

// The viewfinder shows every CAM_VIEW-th line, with one bit for every CAM_VIEW pixels.
// A row has CAM_VIEW_W / 8 bytes, with the left pixel in bit 0 and 1 for dark.
// panel_draw_mono() of the panel needs this format.
#define CAM_VIEW       6
#define CAM_VIEW_W     (CAM_W / CAM_VIEW)
#define CAM_VIEW_H     (CAM_H / CAM_VIEW)
#define CAM_VIEW_BYTES (CAM_VIEW_W / 8 * CAM_VIEW_H)

_Static_assert(CAM_VIEW == 6 && CAM_VIEW_W % 8 == 0, "view_line() takes 6 pixels for a bit");

struct cam_take {
    struct lineqr q;
    uint32_t frame; // number of the current frame
    uint32_t next;  // the next line we need
    uint32_t fed;   // lines of the frame that the decoder got
    uint32_t ok;    // 1 as long as no line is missing

    // The matrix of the last frame, for lineqr_decode() in another thread.
    // We only write the next one after that thread has read this one.
    volatile uint32_t res_seq; // cam_take() adds 1 when code holds a new matrix
    volatile uint32_t res_ack; // the reader copies res_seq here after it has read code
    struct lineqr_code code;

    uint32_t view_seq; // goes up when a frame ends, complete or not. view then has its rows.
    uint8_t view[CAM_VIEW_BYTES];

    // counted since cam_take_init()
    uint32_t frames;  // frames that went through the decoder
    uint32_t lost;    // frames with missing lines, also counted in frames
    uint32_t dropped; // matrices that the reader didn't take in time
};

/**
 * Starts the decoder and sets the dark ratio for the FLPR.
 * Call this before the FLPR runs, with an empty ring.
 */
void cam_take_init(struct cam_take *t, struct cam_shared *s);

/**
 * Takes up to `max` slots from the ring and stops at the end of a frame. Returns how many it took.
 * At the end of a frame it adds 1 to view_seq,
 * and stores the matrix if the reader has taken the last one. `view` changes with every line.
 */
uint32_t cam_take(struct cam_take *t, struct cam_shared *s, uint32_t max);
