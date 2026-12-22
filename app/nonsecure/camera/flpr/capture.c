// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The program of the FLPR (VPR, RV32EMC).
// It reads the camera on P2 through VIO, line by line in a tight loop.
// In the pause before the next line,
// lineqr_threshold() turns the line into bits and we put them into a ring.
// An NS thread runs the rest of the QR decoder from there (src/cam_take.c).
// The frame is never stored.
//
// We have no HREF and no VSYNC. PCLK only runs while the sensor sends pixels.
// So a line is CAM_W edges after a pause, and a frame starts after a long pause.
//
// NS copies the binary to RAM and writes the address of the cam_shared into the word at offset 4.
// The code has no data section and no relocations, so it runs at any address.
// Build it with Homebrew LLVM (Xcode clang has no RISC-V), from app/nonsecure/camera:
//
//   /opt/homebrew/opt/llvm/bin/clang --target=riscv32-unknown-elf -march=rv32emc -mabi=ilp32e \
//       -O2 -mno-relax -ffreestanding -fno-builtin -fno-jump-tables -nostdlib \
//       -I ../../../../external/lineqr/include \
//       -c flpr/capture.c -o /tmp/capture.o
//   /opt/homebrew/opt/llvm/bin/llvm-objdump -hr /tmp/capture.o   # only .text, no relocations
//   /opt/homebrew/opt/llvm/bin/llvm-objcopy -O binary -j .text /tmp/capture.o /tmp/capture.bin
//   xxd -i < /tmp/capture.bin > src/flpr_capture.inc

#include <stdint.h>

#include <lineqr_threshold.h>

#include "../shared/cam_shared.h"

// VPR CSRs, from the nRF54L15 MDK (nrf54l15_types.h).
#define CSR_VPRNORDICCTRL "0x7c0"
#define CSR_VIO_DIR       "0xbc1"
#define CSR_VIO_IN        "0xbc2"
#define NORDICKEY         (0x507dU << 16)
#define ENABLERTPERIPH    1u
#define VPRBUSPRI         (1u << 7)

// Counted in polls of PCLK, about 6.5 FLPR cycles each.
// The pause between two lines is the line time without its 96 us of pixels, about 2800 polls.
// The pause between two frames is about 31 sensor lines, or 73000 polls.
#define QUIET    64          // PCLK is low for this long: we are between two lines
#define GAP      20000       // a longer wait than this is the pause between two frames
#define WAIT_MAX (1u << 24)  // about a second: the sensor sends nothing
#define NO_LINE  0xffffffffu

__asm__(".option push\n"
        ".option norvc\n"
        ".option norelax\n"
        ".globl _start\n"
        "_start:\n"
        "  j 1f\n"
        "  .word 0\n" // address of the cam_shared, NS fills it in
        "1:\n"
        "  auipc t0, 0\n"
        "  lw a0, -4(t0)\n"
        "  lw sp, 0(a0)\n"
        "  j flpr_main\n"
        ".option pop\n");

static inline uint32_t vio_in(void)
{
    uint32_t v;
    __asm volatile("csrr %0, " CSR_VIO_IN : "=r"(v));
    return v;
}

static void vio_init(void)
{
    uint32_t ctrl;
    __asm volatile("csrr %0, " CSR_VPRNORDICCTRL : "=r"(ctrl));
    // The code and the line buffer are in RAM that the Arm core uses too.
    // With low priority (the reset value) the FLPR has to wait for the bus and misses PCLK edges.
    ctrl = (ctrl & 0xffffu) | NORDICKEY | ENABLERTPERIPH | VPRBUSPRI;
    __asm volatile("csrw " CSR_VPRNORDICCTRL ", %0" ::"r"(ctrl));
    __asm volatile("csrw " CSR_VIO_DIR ", zero"); // all VIO pins are inputs
}

// Waits about 1 ms by polling the VIO pins. They are a CSR and don't use the RAM bus.
// The FLPR has the higher priority on that bus (VPRBUSPRI),
// so polling `run` in a tight loop would slow down the Arm core.
static void idle_wait(void)
{
    for (uint32_t i = 0; i < 20000; i++) {
        (void)vio_in();
    }
}

// Reads the next line. Returns how many polls it waited for the line, or NO_LINE.
// If a line is already running, it skips that one.
static uint32_t line_read(uint8_t *line)
{
    uint32_t in;
    uint32_t n = 0;
    uint32_t low = 0;

    while (low < QUIET) {
        if (vio_in() & CAM_VIO_PCLK) {
            low = 0;
        } else {
            low++;
        }
        if (++n > WAIT_MAX) {
            return NO_LINE;
        }
    }
    while (!((in = vio_in()) & CAM_VIO_PCLK)) {
        if (++n > WAIT_MAX) {
            return NO_LINE;
        }
    }
    line[0] = (uint8_t)in;
    for (uint32_t x = 1; x < CAM_W; x++) {
        while (vio_in() & CAM_VIO_PCLK) {
        }
        while (!((in = vio_in()) & CAM_VIO_PCLK)) {
        }
        line[x] = (uint8_t)in;
    }
    return n;
}

// Passes the next slot in the ring to NS, with this tag. The bits must already be in it.
static void ring_push(struct cam_shared *s, uint32_t tag)
{
    uint32_t seq = s->ring_seq;

    s->tag[seq & (CAM_RING - 1)] = tag;
    __asm volatile("fence" ::: "memory");
    s->ring_seq = seq + 1;
}

static uint32_t ring_room(const struct cam_shared *s)
{
    return s->ring_seq - s->ring_ack < CAM_RING;
}

// Ends a complete frame with an end tag for NS. A short frame gets no end tag.
// Then NS sees the start of the next frame and counts this one as lost.
// The same happens if there is no room for the tag.
static void frame_end(struct cam_shared *s, uint32_t frame)
{
    if (ring_room(s)) {
        ring_push(s, frame << 16 | CAM_TAG_END | CAM_H);
    }
}

// Reads frames until NS clears `run` or the sensor stops.
static void frames_read(struct cam_shared *s)
{
    uint32_t y = CAM_H; // CAM_H means between two frames
    uint32_t frame = 0;
    uint32_t dark = 0;
    uint32_t skip = 0; // the ring was full, so NS doesn't get the rest of the frame

    while (s->run) {
        uint32_t wait = line_read(s->line);

        if (wait == NO_LINE) {
            return;
        }
        if (wait > GAP) {
            // A frame starts. If the last one had fewer than CAM_H lines, we lost a line.
            y = 0;
            frame = (frame + 1) & 0xffffu;
            dark = s->ratio;
            skip = 0;
        } else if (y == CAM_H) {
            continue; // wait for the first frame start
        }
        // If there is no room for a line, the frame is broken, so we don't send its other lines.
        if (!skip && !ring_room(s)) {
            skip = 1;
        }
        if (!skip) {
            lineqr_threshold(s->line, 0, CAM_W, dark, s->ring[s->ring_seq & (CAM_RING - 1)]);
            ring_push(s, frame << 16 | y);
        }
        if (++y == CAM_H) {
            frame_end(s, frame);
        }
    }
}

__attribute__((used, noreturn)) static void flpr_main(struct cam_shared *s)
{
    vio_init();
    for (;;) {
        s->stage = CAM_STAGE_IDLE;
        idle_wait();
        if (s->run) {
            s->stage = CAM_STAGE_READ;
            frames_read(s);
        }
    }
}
