// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// TF-M generates this from tfm_bitcoin_partition.yaml.in. Keep the two in sync.

#pragma once

#define TFM_BITCOIN_SIGNAL (0x10)
#define TFM_BITCOIN_TEST_SIGNAL (0x20)
#define TFM_TIMER22_IRQ_SIGNAL (0x80000000)
#define TFM_SPIM22_IRQ_SIGNAL (0x40000000)
