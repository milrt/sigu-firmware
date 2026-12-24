// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "camera.h"
#include "cam_take.h"
#include "ov5640.h"

#include "bitcoin/bitcoin_client.h"

#include <errno.h>
#include <stdbool.h>
#include <string.h>

#include <hal/nrf_gpio.h>
#include <hal/nrf_vpr.h>
#include <zephyr/kernel.h>

#define STOP_TIMEOUT_MS  3000
#define TAKE_STACK       2048
#define TAKE_BATCH       CAM_RING // slots to take before we let the other threads run
#define VIEW_POLL_MS     200 // how often we ask for the Camera screen if there is no picture
#define SCAN_VIEW_MS     1000 // between two pictures while a scan gets codes
#define SCAN_AIM_MS      2000 // no code for this long: show every picture again

BUILD_ASSERT(CAM_VIEW_W == BITCOIN_VIEW_W && CAM_VIEW_H == BITCOIN_VIEW_H &&
             CAM_VIEW_BYTES == BITCOIN_VIEW_SIZE, "the viewfinder is not the panel's picture");

// The CS pin of the SPI flash on the DK, which shares P2.0 to P2.4 with the camera.
// We keep it high, so the flash stays off these pins. The sigu board has nothing on this pin.
#define DK_FLASH_CS NRF_GPIO_PIN_MAP(2, 5)

static const uint8_t flpr_image[] = {
#include "flpr_capture.inc"
};

// The FLPR runs from RAM. It is an NS bus master, so it can only access NS memory.
// First comes the code, then the shared struct.
#define FLPR_CODE ROUND_UP(sizeof(flpr_image), 16)
static uint8_t flpr_ram[FLPR_CODE + sizeof(struct cam_shared)] __aligned(16);
static struct cam_shared *cam; // set when the FLPR runs. We start it once and never stop it.
static struct lineqr_scratch scratch;
static uint8_t decoded[1024];
static struct cam_take take;
static bool take_on;
static volatile bool scan_on;       // a scan gets the codes, not the Camera screen
static volatile uint32_t scan_code; // time of the last good code, in ms
static K_MUTEX_DEFINE(take_lock); // protects take and take_on
static K_MUTEX_DEFINE(init_lock); // the shell and the Camera screen both start the camera
static K_MUTEX_DEFINE(code_lock); // protects scratch and decoded (shell and screen both decode)

static void pins_init(void)
{
    static const uint8_t pins[] = {CAM_PIN_D5, CAM_PIN_D6, CAM_PIN_D7, CAM_PIN_PCLK};

    nrf_gpio_pin_set(DK_FLASH_CS);
    nrf_gpio_cfg_output(DK_FLASH_CS);
    for (size_t i = 0; i < ARRAY_SIZE(pins); i++) {
        uint32_t pin = NRF_GPIO_PIN_MAP(2, pins[i]);
        // The partition gives the pins to the VPR (CTRLSEL).
        // NS can't write that field, and TF-M has no GPIO service for the nRF54L.
        nrf_gpio_cfg_input(pin, NRF_GPIO_PIN_NOPULL);
    }
}

static void flpr_start(void)
{
    uint32_t arg;

    if (cam) {
        return;
    }
    memcpy(flpr_ram, flpr_image, sizeof(flpr_image));
    cam = (struct cam_shared *)&flpr_ram[FLPR_CODE];
    arg = (uint32_t)cam;
    memcpy(&flpr_ram[4], &arg, sizeof(arg));
    pins_init();
    cam->stack_top = (uint32_t)&cam->stack[CAM_STACK];
    nrf_vpr_initpc_set(NRF_VPR00, (uint32_t)flpr_ram);
    nrf_vpr_cpurun_set(NRF_VPR00, true);
}

// The FLPR only checks `run` between two lines,
// and waits about a second for a line that doesn't come.
// So it must stop before we set up the sensor again.
static int flpr_stop(void)
{
    int64_t end = k_uptime_get() + STOP_TIMEOUT_MS;

    cam->run = 0;
    while (cam->stage != CAM_STAGE_IDLE) {
        if (k_uptime_get() > end) {
            return -ETIMEDOUT;
        }
        k_msleep(10);
    }
    return 0;
}

static int init(void)
{
    int err;

    flpr_start();
    err = flpr_stop();
    if (!err) {
        k_mutex_lock(&take_lock, K_FOREVER);
        take_on = false;
        k_mutex_unlock(&take_lock);
    }
    if (!err) {
        err = ov5640_init();
    }
    if (err) {
        return err;
    }
    k_mutex_lock(&take_lock, K_FOREVER);
    cam->ring_seq = 0;
    cam->ring_ack = 0;
    cam_take_init(&take, cam);
    take_on = true;
    __DMB();
    cam->run = 1;
    k_mutex_unlock(&take_lock);
    return 0;
}

int camera_init(void)
{
    k_mutex_lock(&init_lock, K_FOREVER);
    int err = init();
    k_mutex_unlock(&init_lock);
    return err;
}

int camera_stop(void)
{
    int err = 0;

    k_mutex_lock(&init_lock, K_FOREVER);
    if (cam) {
        err = flpr_stop();
    }
    if (!err) {
        k_mutex_lock(&take_lock, K_FOREVER);
        take_on = false;
        k_mutex_unlock(&take_lock);
    }
    k_mutex_unlock(&init_lock);
    return err;
}

bool camera_code(camera_code_fn fn, void *arg)
{
    // Don't wait here. The shell prints in fn, and that must not block the decoder thread.
    if (k_mutex_lock(&code_lock, K_NO_WAIT) != 0) {
        return false;
    }
    if (take.res_seq == take.res_ack) {
        k_mutex_unlock(&code_lock);
        return false;
    }
    __DMB();
    // the decoder thread doesn't touch code until the ack
    uint32_t n = take.code.n;
    int ret = lineqr_decode(&take.code, decoded, sizeof(decoded), &scratch);
    take.res_ack = take.res_seq;
    if (ret > 0) {
        scan_code = (uint32_t)k_uptime_get();
    }
    fn(ret, decoded, n, arg);
    k_mutex_unlock(&code_lock);
    return true;
}

void camera_scan(bool on)
{
    scan_code = (uint32_t)k_uptime_get() - SCAN_AIM_MS; // the user aims first
    scan_on = on;
}

bool camera_counts(uint32_t *frames, uint32_t *lost, uint32_t *dropped)
{
    k_mutex_lock(&take_lock, K_FOREVER);
    bool on = take_on;
    *frames = take.frames;
    *lost = take.lost;
    *dropped = take.dropped;
    k_mutex_unlock(&take_lock);
    return on;
}

// A decoded code for the panel: its first bytes, and the length of the whole code.
struct view_code {
    uint8_t data[BITCOIN_CAMERA_CODE_MAX];
    uint32_t n;
    uint32_t len; // 0 if there is no code
};

static void take_code(int ret, uint8_t *data, uint32_t n, void *arg)
{
    struct view_code *c = arg;

    ARG_UNUSED(n);
    if (ret <= 0) {
        return;
    }
    c->len = (uint32_t)ret;
    c->n = MIN(c->len, sizeof(c->data));
    memcpy(c->data, data, c->n);
}

static bool same_code(const struct view_code *a, const struct view_code *b)
{
    return a->len == b->len && !memcmp(a->data, b->data, a->n);
}

// While a scan gets codes, one picture per SCAN_VIEW_MS is enough.
static bool view_due(uint32_t shown_at)
{
    uint32_t now = (uint32_t)k_uptime_get();

    return !scan_on || now - scan_code >= SCAN_AIM_MS || now - shown_at >= SCAN_VIEW_MS;
}

// Serves the Camera screen on the panel.
// The partition can't call NS, so we ask it every VIEW_POLL_MS.
// While the screen is open, we send the picture of each frame and every new code.
// The camera runs while the screen is open. We also decode the codes then, unless a scan does it.
// If the shell started the camera, we leave it alone.
static void view_step(void)
{
    static uint32_t sent;          // the last view_seq that we sent to the panel
    static uint32_t sent_at;       // when it got it, in ms
    static int64_t next;           // when to ask again without a picture
    static bool open;
    static bool started;           // the screen started the camera, so it also stops it
    static struct view_code shown; // the last code that we sent to the panel
    static struct view_code got;
    const uint8_t *view = NULL;
    const uint8_t *code = NULL;
    uint32_t now_open;

    got.len = 0;
    if (open && take_on && !scan_on) {
        camera_code(take_code, &got);
    }
    if (got.len && !same_code(&got, &shown)) {
        code = got.data;
    }
    if (open && take_on && take.view_seq != sent && view_due(sent_at)) {
        sent = take.view_seq;
        sent_at = (uint32_t)k_uptime_get();
        view = take.view;
    } else if (!code && k_uptime_get() < next) {
        return;
    }
    next = k_uptime_get() + VIEW_POLL_MS;
    if (bitcoin_client_camera_view(view, code, code ? got.n : 0, &now_open) != PSA_SUCCESS) {
        return;
    }
    if (code) {
        shown = got;
    }
    // When the screen opens again, it shows no code.
    if (!now_open) {
        shown.len = 0;
    }
    // Try only once each time the screen opens. Without a sensor it would fail every time.
    if (now_open && !open && !take_on) {
        started = camera_init() == 0;
    } else if (!now_open && open && started) {
        started = false;
        camera_stop();
    }
    open = now_open;
}

// Runs the decoder on the lines from the ring.
// Its priority is one step above the shell, the log and health,
// because their time slices (20 ms) are longer than a small ring.
// It never uses the CPU for long: it sleeps when the ring is empty, and if NS falls behind,
// the FLPR skips the rest of the frame.
static void take_run(void *a, void *b, void *c)
{
    ARG_UNUSED(a);
    ARG_UNUSED(b);
    ARG_UNUSED(c);
    for (;;) {
        uint32_t n = 0;

        k_mutex_lock(&take_lock, K_FOREVER);
        if (take_on) {
            n = cam_take(&take, cam, TAKE_BATCH);
        }
        k_mutex_unlock(&take_lock);
        view_step();
        if (n) {
            k_yield();
        } else {
            k_msleep(1);
        }
    }
}

K_THREAD_DEFINE(cam_take_thread, TAKE_STACK, take_run, NULL, NULL, NULL,
                K_LOWEST_APPLICATION_THREAD_PRIO - 1, 0, 0);
