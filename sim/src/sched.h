// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The threads of the sim: the SP, the tick, the NS threads, the camera and the control loop.
// They only block through these calls. On the desktop they are pthreads.
// On the web they are fibers on the one JS thread,
// and they only switch inside sched_wait() and sched_sleep_ms().

#pragma once

#include <stdint.h>

void sched_start(const char *name, void (*fn)(void *arg), void *arg);

// One lock for all state that threads wait for.
void sched_lock(void);
void sched_unlock(void);

// Call this with the lock held.
// It releases the lock until some thread calls sched_wake(), then takes it again.
// The caller must check its own condition in a loop, like with a condition variable.
void sched_wait(void);
void sched_wake(void);

void sched_sleep_ms(uint32_t ms);

#ifdef __EMSCRIPTEN__
// Runs the fibers that are ready, for at most `budget_ms`. The page calls this once per frame.
void sched_run(double budget_ms);
#endif
