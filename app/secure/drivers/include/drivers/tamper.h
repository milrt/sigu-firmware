// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>

// Keeps the glitch detector on.
// Locks it, the TAMPC detectors and the tamper reset until the next reset.
void tamper_init(void);

// True if the glitch detector is on, and every detector that tamper_init() locks is on and locked.
bool tamper_ok(void);
