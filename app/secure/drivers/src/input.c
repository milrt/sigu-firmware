// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "drivers/input.h"
#include "pins.h"
#include <hal/nrf_gpio.h>
#include <stdbool.h>

// The keys are on secure pins, set in the secure GPIO masks. The build checks that.
// NS can't read them, and can't drive them to fake a key press.
// This matters most for the select key, because it approves a transaction on the review screen.
// The keys are active-low with a pull-up.

#define PIN_DEL PINS_GET(sigu_key_del_gpios)
#define PIN_NEXT PINS_GET(sigu_key_next_gpios)
#define PIN_OK PINS_GET(sigu_key_ok_gpios)

PINS_ASSERT_SECURE(sigu_key_del_gpios);
PINS_ASSERT_SECURE(sigu_key_next_gpios);
PINS_ASSERT_SECURE(sigu_key_ok_gpios);

static uint32_t prev_del = 1;
static uint32_t prev_next = 1;
static uint32_t prev_ok = 1;

static bool pressed(uint32_t pin, uint32_t *prev)
{
    uint32_t now = nrf_gpio_pin_read(pin);
    bool edge = *prev == 1 && now == 0;

    *prev = now;
    return edge;
}

void input_init(void)
{
    nrf_gpio_cfg_input(PIN_DEL, NRF_GPIO_PIN_PULLUP);
    nrf_gpio_cfg_input(PIN_NEXT, NRF_GPIO_PIN_PULLUP);
    nrf_gpio_cfg_input(PIN_OK, NRF_GPIO_PIN_PULLUP);
}

uint32_t input_poll(void)
{
    uint32_t keys = 0;

    if (pressed(PIN_DEL, &prev_del)) {
        keys |= INPUT_DEL;
    }
    if (pressed(PIN_NEXT, &prev_next)) {
        keys |= INPUT_NEXT;
    }
    if (pressed(PIN_OK, &prev_ok)) {
        keys |= INPUT_OK;
    }
    return keys;
}
