// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Instead of TIMER22, a thread raises TFM_TIMER22_IRQ_SIGNAL every `ms`.

#include "drivers/tick.h"
#include "sched.h"
#include "sim.h"
#include <psa_manifest/tfm_bitcoin_partition.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

static uint32_t period_ms;
// Set while "ticks <n>" runs. The control thread writes it, and the SP thread reads it.
static atomic_bool in_burst;

static void tick_task(void *arg)
{
    (void)arg;
    for (;;) {
        sched_sleep_ms(period_ms);
        sim_ipc_irq(TFM_TIMER22_IRQ_SIGNAL);
    }
}

void tick_start(uint32_t ms)
{
    period_ms = ms;
    sched_start("tick", tick_task, NULL);
}

// Returns the periods since the last call, by the clock of the host, at least 1.
// In a burst ("ticks <n>") each tick counts as one.
// There a tick can take longer than a period (ASan), and by the clock we would count it twice.
uint32_t tick_ack(void)
{
    static uint64_t last_ms;
    struct timespec ts;
    uint64_t now_ms;
    uint32_t n = 1;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    now_ms = (uint64_t)ts.tv_sec * 1000 + (uint64_t)ts.tv_nsec / 1000000;
    if (!atomic_load(&in_burst) && last_ms && period_ms && now_ms - last_ms >= 2 * period_ms) {
        n = (uint32_t)((now_ms - last_ms) / period_ms);
    }
    last_ms = now_ms;
    return n;
}

// The idle lock takes minutes, and a test shouldn't wait that long.
// So this runs `n` ticks one after the other, each when the SP has finished the last one.
// The tick thread also keeps running.
void sim_tick_burst(uint32_t n)
{
    atomic_store(&in_burst, true);
    while (n--) {
        sim_ipc_irq(TFM_TIMER22_IRQ_SIGNAL);
        sim_ipc_wait_ticks(1);
    }
    atomic_store(&in_burst, false);
}
