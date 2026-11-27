// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdbool.h>

// Runs one boot of MCUboot on the sim's flash, with our hooks.
// Returns false if there is nothing to boot. The device would stop there.
bool sim_mcuboot_boot(void);
