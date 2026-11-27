// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

// Starts TIMER22. It raises TFM_TIMER22_IRQ_SIGNAL every `ms`.
void tick_start(uint32_t ms);

// Clears the tick event, so that the IRQ doesn't fire again at once.
// Returns how many periods have passed since the last call, at least 1.
// If a long IPC call has delayed the tick, all of that time counts.
uint32_t tick_ack(void);
