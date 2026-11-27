// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "bitcoin_client.h"
#include "psbt.h"
#include "psbt_result.h"

// Signs the inputs of `psbt` that belong to the wallet of `svc`, and adds the partial signatures.
// The partition shows the tx on the review screen, and we wait for the approve press here.
// `on_wait` may be NULL.
// It runs once when the wait starts, so that the self-tests can approve from it.
//
// Fails if the wallet is not open, the partition refuses the tx, the user rejects it,
// or no input is ours.
psbt_result_t psbt_sign(psbt_t *psbt, const bitcoin_service_t *svc, void (*on_wait)(void));
