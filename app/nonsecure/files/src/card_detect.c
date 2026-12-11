// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "card_detect.h"

#include <zephyr/device.h>
#include <zephyr/drivers/sdhc.h>

// Reads the detect switch of the socket, cd-gpios on sdhc0. An error counts as no card.
bool card_present(void)
{
    return sdhc_card_present(DEVICE_DT_GET(DT_NODELABEL(sdhc0))) == 1;
}
