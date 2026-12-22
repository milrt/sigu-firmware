// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cam_take.h"

#include <stddef.h>

_Static_assert(CAM_W <= LINEQR_WIDTH_MAX, "the line is too wide for the decoder");
_Static_assert(CAM_BITS == LINEQR_WIDTH_MAX / 8, "a slot is not a line of the decoder's ring");

static void fence(void)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

// Makes a viewfinder row from the bits of a line.
// One bit stands for 6 pixels and is dark if 3 or more of them are.
// Three bytes of the line are 24 pixels, with the left one in the top bit. They give 4 bits.
static void view_line(struct cam_take *t, const uint8_t *bits, uint32_t row)
{
    uint8_t *out = &t->view[row * (CAM_VIEW_W / 8)];

    for (uint32_t i = 0; i < CAM_VIEW_W / 8; i++) {
        uint32_t v = 0;

        for (uint32_t k = 0; k < 2; k++) {
            const uint8_t *b = &bits[6 * i + 3 * k];
            uint32_t px = (uint32_t)b[0] << 16 | (uint32_t)b[1] << 8 | b[2];

            for (uint32_t j = 0; j < 4; j++) {
                v |= (uint32_t)(__builtin_popcount((px >> (18 - 6 * j)) & 63u) >= 3) << (4 * k + j);
            }
        }
        out[i] = (uint8_t)v;
    }
}

void cam_take_init(struct cam_take *t, struct cam_shared *s)
{
    lineqr_init(&t->q, CAM_W);
    lineqr_start(&t->q);
    t->frame = 0;
    t->next = 0;
    t->fed = 0;
    t->ok = 0;
    t->res_ack = t->res_seq;
    t->frames = 0;
    t->lost = 0;
    t->dropped = 0;
    s->ratio = t->q.dark;
}

// Ends the current frame. If lines were missing, the decoder only got the frame up to the gap.
// Then the matrix is wrong, but the state of the decoder is still fine.
static void frame_done(struct cam_take *t, struct cam_shared *s, uint32_t whole)
{
    const struct lineqr_code *code = lineqr_finish(&t->q);

    if (!whole) {
        code = NULL;
        t->lost++;
    }
    if (code && t->res_ack != t->res_seq) {
        t->dropped++;
    } else if (code) {
        t->code = *code;
        fence();
        t->res_seq++;
    }
    // Count frames with a gap too, because the rows up to the gap are new.
    // If the picture stood still, the user couldn't see where the camera points.
    t->view_seq++;
    t->frames++;
    lineqr_start(&t->q);
    s->ratio = t->q.dark;
    t->fed = 0;
    t->ok = 0;
}

// Takes a slot. Returns 1 if it ended a frame.
static uint32_t slot_take(struct cam_take *t, struct cam_shared *s, uint32_t slot)
{
    uint32_t tag = s->tag[slot];
    uint32_t frame = tag >> 16;
    uint32_t y = tag & (CAM_TAG_END - 1);

    if (tag & CAM_TAG_END) {
        if (t->fed) {
            frame_done(t, s, t->ok && frame == t->frame && t->next == y);
            return 1;
        }
        return 0;
    }
    if (y == 0) {
        if (t->fed) {
            frame_done(t, s, 0); // no end tag: a short frame, or no room for the tag
        }
        t->frame = frame;
        t->next = 0;
        t->ok = 1;
    }
    if (t->ok && frame == t->frame && y == t->next) {
        if (y % CAM_VIEW == 0) {
            view_line(t, s->ring[slot], y / CAM_VIEW);
        }
        lineqr_line_bits(&t->q, s->ring[slot]);
        t->next++;
        t->fed++;
    } else {
        t->ok = 0;
    }
    return 0;
}

uint32_t cam_take(struct cam_take *t, struct cam_shared *s, uint32_t max)
{
    uint32_t seq = s->ring_seq;
    uint32_t ack = s->ring_ack;
    uint32_t n = 0;

    fence(); // read ring_seq before the slots
    while (ack != seq && n < max) {
        uint32_t end = slot_take(t, s, ack & (CAM_RING - 1));

        fence(); // read the slots before giving them back
        s->ring_ack = ++ack;
        n++;
        if (end) {
            break;
        }
    }
    return n;
}
