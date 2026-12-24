// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The part of the Zephyr kernel API that NS uses, on the host.

#pragma once

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <zephyr/sys/util.h>

typedef struct {
    int32_t ms;
} k_timeout_t;

#define K_NO_WAIT ((k_timeout_t){0})
#define K_FOREVER ((k_timeout_t){-1})

// A heap with the same size as K_HEAP_DEFINE gives on the device.
// So if a PSBT doesn't fit there, it doesn't fit here.
// We don't count the block overhead of Zephyr's heap.
struct k_heap {
    size_t limit;
    size_t used;
};

#define K_HEAP_DEFINE(name, bytes) struct k_heap name = {.limit = (bytes)}

void *k_heap_alloc(struct k_heap *h, size_t bytes, k_timeout_t timeout);
void k_heap_free(struct k_heap *h, void *mem);

int32_t k_msleep(int32_t ms);
void k_yield(void);
int64_t k_uptime_get(void);

// Not recursive, unlike Zephyr's mutex. A timeout is K_NO_WAIT or K_FOREVER.
struct k_mutex {
    bool held;
};

#define K_MUTEX_DEFINE(name) struct k_mutex name

int k_mutex_lock(struct k_mutex *m, k_timeout_t timeout);
int k_mutex_unlock(struct k_mutex *m);

#define BUILD_ASSERT(cond, msg) _Static_assert(cond, msg)
#define __DMB() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#ifndef __aligned
#define __aligned(n) __attribute__((aligned(n)))
#endif

// Priorities only matter on the device. The sim runs all threads the same way.
#define K_LOWEST_APPLICATION_THREAD_PRIO 14

static inline void *k_current_get(void)
{
    return NULL;
}

static inline void k_thread_priority_set(void *thread, int prio)
{
    (void)thread;
    (void)prio;
}

typedef void (*k_thread_entry_t)(void *p1, void *p2, void *p3);

// NS threads start when the SP waits in psa_wait(), like on TF-M. See sim_ns_start().
void sim_k_thread_register(const char *name, k_thread_entry_t entry, void *p1, void *p2, void *p3);

#define K_THREAD_DEFINE(name, stack, entry, p1, p2, p3, prio, options, delay)                      \
    __attribute__((constructor)) static void name##_register(void)                                 \
    {                                                                                              \
        sim_k_thread_register(#name, entry, p1, p2, p3);                                           \
    }
