// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The built-in key ids of TF-M. The sim only has the identity key.

#pragma once

#include <psa/crypto.h>

#define TFM_BUILTIN_KEY_ID_IAK sim_identity_key()

// Makes the key on the first call.
psa_key_id_t sim_identity_key(void);
