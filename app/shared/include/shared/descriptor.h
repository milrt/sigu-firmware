// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// The BIP380 output descriptor of BIP84 account 0 on mainnet:
//
//   wpkh([<fingerprint>/84h/0h/0h]<xpub>/<0;1>/*)#<checksum>
//
// BlueWallet, Sparrow, Bitcoin Core and others import it as a watch-only wallet.
// It needs the key origin: the PSBTs from that wallet must contain this fingerprint,
// or psbt_signer.c doesn't sign them.
// A descriptor takes an xpub and not a zpub, because wpkh() already says P2WPKH.
// The <0;1> from BIP389 covers the receive and the change chain in one line.
// NS writes the descriptor to the card, and the partition builds it for the QR code.
// So we can't use snprintf here.

#pragma once

#include "shared/bitcoin_service_defs.h"
#include <stddef.h>
#include <stdint.h>

// The key in the descriptor: BIP84, mainnet, account 0.
#define DESCRIPTOR_ACCOUNT_PATH "m/84'/0'/0'"

// Room for the descriptor and its NUL.
#define DESCRIPTOR_MAX_SIZE                                                                        \
    (sizeof("wpkh([00000000/84h/0h/0h]/<0;1>/*)#00000000") + BITCOIN_XPUB_MAX_SIZE)

// Writes wpkh([<fp>/84h/0h/0h]<xpub>/<0;1>/*)#<checksum> to `out`, with a NUL.
// Returns the length without the NUL,
// or 0 if it doesn't fit or `xpub` has a char that BIP380 doesn't allow.
size_t descriptor_build(const uint8_t fp[BITCOIN_FINGERPRINT_SIZE], const char *xpub, char *out,
                        size_t size);
