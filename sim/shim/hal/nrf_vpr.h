// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The FLPR, which reads the camera on the device. In the sim it is a thread in sim/src/camera.c.

#pragma once

#include <stdint.h>

#define NRF_VPR00 0
#define nrf_vpr_initpc_set(vpr, pc) ((void)(vpr), sim_vpr_initpc(pc))
#define nrf_vpr_cpurun_set(vpr, on) ((void)(vpr), (void)(on), sim_vpr_run())

void sim_vpr_initpc(uint32_t pc);
void sim_vpr_run(void);
