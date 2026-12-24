// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ur_encode.h"
#include "ur_words.h"
#include <string.h>

// Message bytes per code. With the longest header ("99-99/" and the CBOR heads),
// this just fits into BITCOIN_UR_CODE_MAX.
#define FRAGMENT_MAX 138
#define SEQ_MAX 6
#define PART_HEAD_MAX 15
#define CHECKSUM_SIZE 4

#define CBOR_UINT 0
#define CBOR_BYTES 2
#define CBOR_ARRAY_OF_5 0x85

_Static_assert(sizeof(BITCOIN_UR_CODE_SCHEME) - 1 + SEQ_MAX +
                       2 * (PART_HEAD_MAX + FRAGMENT_MAX + CHECKSUM_SIZE) <=
                   BITCOIN_UR_CODE_MAX,
               "a code is too long");
_Static_assert((BITCOIN_PSBT_FILE_MAX + 3) / FRAGMENT_MAX < 99, "too many codes for SEQ_MAX");

typedef struct {
    char *p;
    uint32_t crc;
} out_t;

static size_t cbor_head(uint8_t *p, uint8_t major, uint32_t v)
{
    int log = v < 0x100 ? 0 : v < 0x10000 ? 1 : 2;
    int n = 1 << log;

    if (v < 24) {
        p[0] = (uint8_t)(major << 5 | v);
        return 1;
    }
    p[0] = (uint8_t)(major << 5 | (24 + log));
    for (int i = 0; i < n; i++) {
        p[1 + i] = (uint8_t)(v >> (8 * (n - 1 - i)));
    }
    return 1 + (size_t)n;
}

static void put_words(out_t *out, const uint8_t *bytes, size_t n)
{
    out->crc = ur_crc32(out->crc, bytes, n);
    for (size_t i = 0; i < n; i++) {
        *out->p++ = (char)(ur_words[2 * bytes[i]] - 'a' + 'A');
        *out->p++ = (char)(ur_words[2 * bytes[i] + 1] - 'a' + 'A');
    }
}

static void put_checksum(out_t *out)
{
    uint32_t crc = out->crc;
    uint8_t bytes[CHECKSUM_SIZE] = {(uint8_t)(crc >> 24), (uint8_t)(crc >> 16), (uint8_t)(crc >> 8),
                                    (uint8_t)crc};

    put_words(out, bytes, sizeof(bytes));
}

// `v` is at most 99.
static void put_number(out_t *out, uint32_t v)
{
    if (v >= 10) {
        *out->p++ = (char)('0' + v / 10);
    }
    *out->p++ = (char)('0' + v % 10);
}

// "2-3/" and the CBOR in front of the fragment.
static void put_part_head(out_t *out, const ur_encoder_t *e, uint32_t seq)
{
    uint8_t head[PART_HEAD_MAX + 4];
    size_t n = 0;

    put_number(out, seq);
    *out->p++ = '-';
    put_number(out, e->count);
    *out->p++ = '/';
    head[n++] = CBOR_ARRAY_OF_5;
    n += cbor_head(&head[n], CBOR_UINT, seq);
    n += cbor_head(&head[n], CBOR_UINT, e->count);
    n += cbor_head(&head[n], CBOR_UINT, e->len);
    n += cbor_head(&head[n], CBOR_UINT, e->checksum);
    n += cbor_head(&head[n], CBOR_BYTES, e->fragment);
    put_words(out, head, n);
}

// The last fragment is padded with zeros.
static uint8_t message_byte(const ur_encoder_t *e, uint32_t i)
{
    if (i < e->head_len) {
        return e->head[i];
    }
    return i < e->len ? e->psbt[i - e->head_len] : 0;
}

bool ur_encoder_init(ur_encoder_t *e, const uint8_t *psbt, size_t len)
{
    memset(e, 0, sizeof(*e));
    if (len == 0 || len > BITCOIN_PSBT_FILE_MAX) {
        return false;
    }
    e->psbt = psbt;
    e->head_len = (uint32_t)cbor_head(e->head, CBOR_BYTES, (uint32_t)len);
    e->len = e->head_len + (uint32_t)len;
    e->checksum = ur_crc32(ur_crc32(0, e->head, e->head_len), psbt, len);
    e->count = (e->len + FRAGMENT_MAX - 1) / FRAGMENT_MAX;
    e->fragment = (e->len + e->count - 1) / e->count;
    return true;
}

size_t ur_encode(const ur_encoder_t *e, uint32_t i, char text[BITCOIN_UR_CODE_MAX + 1])
{
    out_t out = {.p = text + sizeof(BITCOIN_UR_CODE_SCHEME) - 1};

    memcpy(text, BITCOIN_UR_CODE_SCHEME, sizeof(BITCOIN_UR_CODE_SCHEME) - 1);
    if (e->count > 1) {
        put_part_head(&out, e, i + 1);
    }
    for (uint32_t k = i * e->fragment; k < (i + 1) * e->fragment; k++) {
        uint8_t byte = message_byte(e, k);

        put_words(&out, &byte, 1);
    }
    put_checksum(&out);
    *out.p = '\0';
    return (size_t)(out.p - text);
}
