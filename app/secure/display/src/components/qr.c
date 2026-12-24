// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/qr.h"
#include "core/display_priv.h"
#include "qrcodegen.h"

// Minimum quiet zone in modules, left and right together. The standard wants 4 on each side.
// With 3.5, version 9 still fits with 4 pixels per module instead of 3.
#define QR_QUIET 7
// Scanners need dark modules on a light background, so these colors don't follow the theme.
#define QR_DARK RGB565(0x000000)
#define QR_LIGHT RGB565(0xFFFFFF)

void qr_draw(const uint8_t qr[])
{
    int size = qrcodegen_getSize(qr);
    int scale = PANEL_W / (size + QR_QUIET);
    int x0 = (PANEL_W - size * scale) / 2;
    int y0 = (PANEL_H - size * scale) / 2;

    panel_clear(QR_LIGHT);
    panel_draw_mono(x0, y0, qr + 1, size, size, scale, QR_DARK);
}
