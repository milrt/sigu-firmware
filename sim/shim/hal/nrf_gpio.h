// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The host has no pins. On the device, bitcoin_service.c gives the camera pins to the VPR.

#pragma once

#define NRF_GPIO_PIN_MAP(port, pin) (((port) << 5) | ((pin) & 0x1F))
#define NRF_GPIO_PIN_SEL_VPR 0
#define nrf_gpio_pin_control_select(pin, sel) ((void)(pin), (void)(sel))
