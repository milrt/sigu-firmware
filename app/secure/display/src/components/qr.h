// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

// Draws a QR code from qrcodegen, full screen and centered.
// It is always black on white, with the quiet zone of 4 modules.
// Its bits must fit in PANEL_MONO_MAX.
void qr_draw(const uint8_t qr[]);
