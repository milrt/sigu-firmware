// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The panel, as the main loop of the partition sees it.
// The screens and the coordinator are in display/src.

#pragma once

#include <stdint.h>

// Turns on the panel and the keys, shows the status screen and starts the TIMER22 tick.
void display_init(void);

// One 20 ms step.
// It clears the tick event, reads the keys,
// runs the screen and starts sending the frame to the panel.
// If the panel is still busy with the last frame, it only notes the time and the keys.
void display_tick(void);

// Called on the SPIM22 interrupt: a band is out, so we send the next one.
void display_band(void);
