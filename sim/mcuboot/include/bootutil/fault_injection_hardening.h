// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Wraps MCUboot's header and comes first in the include path.
// MCUboot's FIH_LABEL is an assembly label for a fault test tool,
// and WebAssembly doesn't support that. So the web build removes it.
// Native builds use MCUboot's header as it is.

#pragma once

#include_next <bootutil/fault_injection_hardening.h>

#ifdef __EMSCRIPTEN__
#undef FIH_LABEL
#define FIH_LABEL(str) ((void)0)
#endif
