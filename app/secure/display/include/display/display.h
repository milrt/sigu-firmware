// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The panel, as the main loop of the partition sees it.
// The screens and the coordinator are in display/src.

#pragma once

#include <stdbool.h>
#include <stddef.h>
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

// The viewfinder of the camera. Returns the buffer for a picture of BITCOIN_VIEW_SIZE bytes.
// The screen that shows it draws it on its next tick. The picture is an NS claim.
uint8_t *display_camera_view(void);

// A QR code that NS decoded, `n` bytes from 1 to BITCOIN_CAMERA_CODE_MAX.
// The Camera screen shows it under the picture until the next one comes. An NS claim.
void display_camera_code(const uint8_t *code, size_t n);

// Shows `text` as a QR code on the signed_qr screen, until the next one. An NS claim.
// False if it is too long.
bool display_ur_code(const char *text);

// True while the Camera screen or a scan shows the viewfinder. NS then sends pictures.
bool display_camera_open(void);
