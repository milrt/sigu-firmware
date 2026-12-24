// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "shared/bitcoin_service_defs.h"
#include <stdbool.h>

// The camera's picture, which NS sends while a screen has it open (display_camera_view()).

// 160 x 160 pixels take 51 ms to send, and a camera frame takes 120 ms.
// Full screen would take 115 ms, and you would see each picture build up from the top.
#define VIEWFINDER_SCALE 2
#define VIEWFINDER_SIZE (BITCOIN_VIEW_W * VIEWFINDER_SCALE)
// The panel sends 24 px bands, and a band with text is always sent completely.
// Starting one band down keeps the picture and the text around it in separate bands.
#define VIEWFINDER_Y 24

// NS sends pictures from now on. Forgets the last one, it would be old.
void viewfinder_open(void);
void viewfinder_close(void);

// True once for each new picture.
bool viewfinder_fresh(void);

// Draws the picture, or a white square before the first one. Uses two ops.
void viewfinder_draw(void);
