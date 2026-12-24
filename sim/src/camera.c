// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The camera: the sensor and the FLPR program (app/nonsecure/camera/flpr/capture.c).
// The pictures come from the webcam of the page or from a file.
// A thread turns them into 1-bit lines and puts these in the ring.
// Everything after that is the firmware: NS decodes the lines, and the panel shows them.
// Without a picture, the sensor works and the viewfinder stays empty.

#include "sched.h"
#include "sim.h"
#include "ov5640.h"
#include "../shared/cam_shared.h"
#include <errno.h>
#include <hal/nrf_vpr.h>
#include <lineqr_threshold.h>
#include <stdio.h>
#include <string.h>

#define GRAY_SHIFT 5 // lineqr_threshold() takes the top 3 bits, which the device wires
#define FILE_TIMEOUT_MS 3000

_Static_assert(SIM_CAMERA_SIZE == CAM_W * CAM_H, "not the camera's picture");

static uint8_t picture[SIM_CAMERA_SIZE];
static bool unplugged;
static bool fresh; // picture is not read yet, under the lock
static const uint8_t *flpr_ram;
static struct cam_shared *cam;

// Makes a host pointer from the low 32 bits that NS gives the FLPR. It points to static data of NS.
// That is in the same program as the data of this file, so it is less than 2 GB away.
static void *host_ptr(uint32_t low)
{
    uintptr_t here = (uintptr_t)picture;

    return (void *)(here + (uintptr_t)(intptr_t)(int32_t)(low - (uint32_t)here));
}

static void fence(void)
{
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
}

// Waits for room in the ring.
// The FLPR would drop the rest of the frame, but a computer doesn't run in real time.
// Returns false if NS stops the camera.
static bool ring_room(void)
{
    while (cam->ring_seq - cam->ring_ack == CAM_RING) {
        if (!cam->run) {
            return false;
        }
        sched_sleep_ms(1);
    }
    return true;
}

static void ring_push(uint32_t tag)
{
    uint32_t seq = cam->ring_seq;

    cam->tag[seq % CAM_RING] = tag;
    fence();
    cam->ring_seq = seq + 1;
}

static void frame_push(uint32_t frame)
{
    uint32_t dark = cam->ratio;

    for (uint32_t y = 0; y < CAM_H; y++) {
        if (!ring_room()) {
            return;
        }
        lineqr_threshold(&picture[y * CAM_W], GRAY_SHIFT, CAM_W, dark,
                         cam->ring[cam->ring_seq % CAM_RING]);
        ring_push(frame << 16 | y);
    }
    if (ring_room()) {
        ring_push(frame << 16 | CAM_TAG_END | CAM_H);
    }
}

static bool is_fresh(void)
{
    sched_lock();
    bool f = fresh;
    sched_unlock();
    return f;
}

static void flpr(void *arg)
{
    uint32_t frame = 0;

    (void)arg;
    for (;;) {
        cam->stage = cam->run ? CAM_STAGE_READ : CAM_STAGE_IDLE;
        if (is_fresh()) {
            if (cam->run) { // otherwise the screen has closed, and the picture is too old
                frame = (frame + 1) & 0xffffu;
                frame_push(frame);
            }
            sched_lock();
            fresh = false;
            sched_unlock();
        } else {
            sched_sleep_ms(1);
        }
    }
}

void sim_vpr_initpc(uint32_t pc)
{
    flpr_ram = host_ptr(pc);
}

void sim_vpr_run(void)
{
    uint32_t arg;

    memcpy(&arg, &flpr_ram[4], sizeof(arg)); // NS writes the address here
    cam = host_ptr(arg);
    sched_start("flpr", flpr, NULL);
}

void sim_camera_unplug(void)
{
    unplugged = true;
}

int ov5640_init(void)
{
    return unplugged ? -EIO : 0;
}

bool sim_camera_wants(void)
{
    return cam && cam->run && !is_fresh();
}

bool sim_camera_picture(const uint8_t *gray)
{
    if (!sim_camera_wants()) {
        return false;
    }
    memcpy(picture, gray, sizeof(picture));
    sched_lock();
    fresh = true;
    sched_unlock();
    return true;
}

static bool wait_wants(void)
{
    for (int ms = 0; !sim_camera_wants(); ms++) {
        if (ms == FILE_TIMEOUT_MS) {
            return false;
        }
        sched_sleep_ms(1);
    }
    return true;
}

const char *sim_camera_file(const char *path)
{
    static uint8_t gray[SIM_CAMERA_SIZE];
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(gray, 1, sizeof(gray), f) : 0;

    if (f) {
        fclose(f);
    }
    if (n != sizeof(gray)) {
        return "cannot read 480 x 480 bytes";
    }
    if (!wait_wants() || !sim_camera_picture(gray) || !wait_wants()) {
        return "the camera is off";
    }
    return NULL;
}
