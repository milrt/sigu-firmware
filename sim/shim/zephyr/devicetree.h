// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The few devicetree values that NS and the SP read.
// They come from boards/sigu: the partitions from sigu_partitions.dtsi,
// and the panel settings from the zephyr,user node of sigu_nrf54l15_cpuapp_ns.dts.
// Keep them in sync. DT_ALIAS only names a node for DEVICE_DT_GET in zephyr/device.h.

#pragma once

#define SIM_DT_CAT(a, b) a##b
#define SIM_DT_PASTE(a, b) SIM_DT_CAT(a, b)

#define DT_NODELABEL(label) SIM_DT_##label
#define DT_ALIAS(alias) SIM_DT_alias_##alias
#define DT_REG_ADDR(node) SIM_DT_PASTE(node, _ADDR)
#define DT_REG_SIZE(node) SIM_DT_PASTE(node, _SIZE)
#define DT_PATH(name) SIM_DT_path_##name
#define DT_PROP(node, prop) SIM_DT_PASTE(node, SIM_DT_PASTE(_, prop))

#define SIM_DT_path_zephyr_user_sigu_panel_saturation 100
#define SIM_DT_path_zephyr_user_sigu_panel_contrast 100
#define SIM_DT_path_zephyr_user_sigu_panel_gamma 0
#define SIM_DT_path_zephyr_user_sigu_backlight_on 100
#define SIM_DT_path_zephyr_user_sigu_backlight_dim 10

#define SIM_DT_s0_partition_ADDR 0x8000
#define SIM_DT_s0_partition_SIZE (68 * 1024)
#define SIM_DT_s1_partition_ADDR 0x19000
#define SIM_DT_s1_partition_SIZE (68 * 1024)
