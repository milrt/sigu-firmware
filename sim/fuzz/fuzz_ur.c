// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Fuzzes the UR decoder with QR codes from a malicious screen. The first byte picks the mode:
//   even: the rest is the text of a code
//   odd:  the rest is parts, 5 bytes each: the sequence number, the fragments, the bytes in each,
//         the padding of the last one and which of 4 messages.
//         We add a valid CRC, or the fuzzer would never get past that check.
// The buffers have the exact size, so ASan catches every overflow.

#include "ur.c" // for words, crc32() and put_be32()

#include <psa/crypto.h>
#include <stdio.h>
#include <stdlib.h>

#define STEP 5
#define DATA_MAX 512

static ur_t ur;

static void feed(const uint8_t *text, size_t len)
{
    uint8_t *copy = malloc(len ? len : 1);
    const uint8_t *psbt;
    size_t psbt_len;
    uint32_t have, count;

    if (!copy) {
        abort();
    }
    memcpy(copy, text, len);
    ur_result_t r = ur_code(&ur, copy, len);

    ur_progress(&ur, &have, &count);
    if (have > count || count > UR_FRAGMENTS_MAX || (r == UR_COMPLETE && have != count)) {
        abort();
    }
    if (r == UR_COMPLETE && ur_psbt(&ur, &psbt, &psbt_len) &&
        (psbt < ur.buf || psbt + psbt_len != ur.buf + ur.len)) {
        abort();
    }
    free(copy);
}

static size_t put_uint(uint8_t *p, uint8_t major, uint32_t v)
{
    p[0] = (uint8_t)(major << 5 | 26);
    put_be32(p + 1, v);
    return 5;
}

static void feed_part(const uint8_t *step)
{
    static uint8_t bytes[5 * 5 + 1 + DATA_MAX + CHECKSUM_SIZE];
    static char text[64 + 2 * sizeof(bytes)];
    // Over 255 too, for the sequence numbers of mixed parts and the limits.
    uint32_t seq = step[0] * (1U + (step[4] >> 5));
    uint32_t count = step[1] % 80;
    uint32_t len = step[2] * 2U;
    uint32_t message = count && len ? count * len - step[3] % len : 0;
    size_t n = 0;

    bytes[n++] = CBOR_ARRAY_OF_5;
    n += put_uint(bytes + n, CBOR_UINT, seq);
    n += put_uint(bytes + n, CBOR_UINT, count);
    n += put_uint(bytes + n, CBOR_UINT, message);
    // All fragments are zeros, and message 0 has the right checksum, so it can be complete.
    static const uint8_t zeros[80 * DATA_MAX];
    n += put_uint(bytes + n, CBOR_UINT, crc32(zeros, message) + (step[4] & 3));
    n += put_uint(bytes + n, CBOR_BYTES, len);
    memset(bytes + n, 0, len);
    n += len;
    put_be32(bytes + n, crc32(bytes, n));
    n += CHECKSUM_SIZE;

    int at = snprintf(text, sizeof(text), "UR:CRYPTO-PSBT/%u-%u/", seq, count);

    for (size_t i = 0; i < n; i++) {
        text[at++] = words[2 * bytes[i]];
        text[at++] = words[2 * bytes[i] + 1];
    }
    feed((const uint8_t *)text, (size_t)at);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static uint8_t *buf;

    if (!buf) {
        buf = malloc(UR_BUF_SIZE);
        if (!buf || psa_crypto_init() != PSA_SUCCESS) {
            abort();
        }
    }
    if (size == 0) {
        return -1;
    }
    ur_init(&ur, buf, UR_BUF_SIZE);
    if (data[0] % 2 == 0) {
        feed(data + 1, size - 1);
        return 0;
    }
    for (data++, size--; size >= STEP; data += STEP, size -= STEP) {
        feed_part(data);
    }
    return 0;
}
