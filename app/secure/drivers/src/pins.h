// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The pins of the panel and the keys,
// from the zephyr,user node of the board devicetree (boards/sigu).
// TF-M builds against the NS devicetree. There, this node is only data.

#pragma once

#include <hal/nrf_gpio.h>
#include <zephyr/autoconf.h>
#include <zephyr/devicetree.h>

#define PINS_NODE DT_PATH(zephyr_user)
#define PINS_PORT(prop) DT_PROP(DT_GPIO_CTLR(PINS_NODE, prop), port)
#define PINS_NUM(prop) DT_GPIO_PIN(PINS_NODE, prop)

// The nrf_gpio pin number of a <name>-gpios property, for example PINS_GET(sigu_key_ok_gpios).
#define PINS_GET(prop) NRF_GPIO_PIN_MAP(PINS_PORT(prop), PINS_NUM(prop))

// Only P0 and P1 can be secure. A pin that is not in the masks is NS, so NS could read or drive it.
#define PINS_SECURE(prop)                                                                          \
    ((PINS_PORT(prop) == 0 && ((CONFIG_NRF_GPIO0_PIN_MASK_SECURE >> PINS_NUM(prop)) & 1)) ||     \
     (PINS_PORT(prop) == 1 && ((CONFIG_NRF_GPIO1_PIN_MASK_SECURE >> PINS_NUM(prop)) & 1)))

#define PINS_ASSERT_SECURE(prop)                                                                   \
    _Static_assert(PINS_SECURE(prop), #prop " is not in CONFIG_NRF_GPIO0/1_PIN_MASK_SECURE")
