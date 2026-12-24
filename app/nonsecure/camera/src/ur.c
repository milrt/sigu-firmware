// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ur.h"
#include "shared/hash.h"
#include <string.h>

#define SCHEME "ur:crypto-psbt/"
#define SCHEME_LEN (sizeof(SCHEME) - 1)
#define CHECKSUM_SIZE 4

#define CBOR_UINT 0
#define CBOR_BYTES 2
#define CBOR_ARRAY_OF_5 0x85

// The CBOR header of a byte string as long as the largest PSBT.
#define PSBT_HEAD 3

// The first and the last letter of each Byteword (BCR-2020-012), two for each byte value.
static const char words[2 * 256 + 1] =
    "aeadaoaxaaahamatayasbkbdbnbtbabsbebybgbwbbbzcmchcscfcycwcecackct"
    "cxclcpcndkdadsdidedtdrdndwdpdmdldyeheyeoeeecenemetesftfrfnfsfmfh"
    "fzfpfwfxfyfefgflfdgagegrgsgtglgwgdgygmgughgohfhghdhkhthphhhlhyhe"
    "hnhsidiaieihiyioisinimjejzjnjtjljojsjpjkjykpkoktkskkknkgkekikblb"
    "lalylflslrlplnltloldlelulklgmnmymhmemomumwmdmtmsmknlnyndnsntnnne"
    "nboyoeotoxonolospdptpkpypspmplpepfpaprqdqzrerprlrorhrdrkrfryrnrs"
    "rtsesasrssskswstspsosgsbsfsntotktitttdtetytltbtstptatnuyuoutueur"
    "vtvyvovlvevwvavdvswlwdwmwpwewywswtwnwzwfwkykynylyaytzszoztzczezm";

typedef struct {
    uint32_t seq;
    uint32_t count;
    uint32_t len;
    uint32_t checksum;
    uint8_t *data;
    uint32_t data_len;
} part_t;

static uint32_t crc32(const uint8_t *p, size_t n)
{
    uint32_t c = 0xffffffff;

    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) {
            c = (c >> 1) ^ (c & 1 ? 0xedb88320 : 0);
        }
    }
    return ~c;
}

static uint32_t get_be32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void put_be32(uint8_t *p, uint32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)(v >> (24 - 8 * i));
    }
}

static char lower(uint8_t c)
{
    return (char)(c >= 'A' && c <= 'Z' ? c + 'a' - 'A' : c);
}

static bool word_value(const uint8_t *word, uint8_t *value)
{
    char first = lower(word[0]);
    char last = lower(word[1]);

    for (uint32_t i = 0; i < 256; i++) {
        if (words[2 * i] == first && words[2 * i + 1] == last) {
            *value = (uint8_t)i;
            return true;
        }
    }
    return false;
}

// Decodes Bytewords and checks the CRC-32 at the end.
// `out` can be the same buffer as `text`: two letters become one byte,
// so we never overwrite letters we still need.
static bool decode_words(const uint8_t *text, size_t text_len, uint8_t *out, size_t *len)
{
    size_t n = text_len / 2;

    if (text_len % 2 != 0 || n <= CHECKSUM_SIZE) {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        if (!word_value(&text[2 * i], &out[i])) {
            return false;
        }
    }
    *len = n - CHECKSUM_SIZE;
    return crc32(out, *len) == get_be32(&out[*len]);
}

// Reads a CBOR head of type `major`. Numbers over 32 bits are refused.
static bool cbor_head(const uint8_t **p, const uint8_t *end, uint8_t major, uint32_t *value)
{
    if (*p == end || **p >> 5 != major) {
        return false;
    }
    uint8_t info = *(*p)++ & 0x1f;

    if (info < 24) {
        *value = info;
        return true;
    }
    if (info > 26) {
        return false;
    }
    int n = 1 << (info - 24);

    if (end - *p < n) {
        return false;
    }
    *value = 0;
    while (n--) {
        *value = *value << 8 | *(*p)++;
    }
    return true;
}

// A byte string that goes exactly up to `end`.
static bool cbor_bytes(const uint8_t **p, const uint8_t *end, uint32_t *len)
{
    return cbor_head(p, end, CBOR_BYTES, len) && *len == (uint32_t)(end - *p);
}

// Reads a decimal number and the `stop` after it.
static bool number(const uint8_t **p, const uint8_t *end, char stop, uint32_t *value)
{
    uint64_t v = 0;

    for (; *p < end; (*p)++) {
        uint8_t c = **p;

        if (c == (uint8_t)stop) {
            (*p)++;
            *value = (uint32_t)v;
            return true;
        }
        if (c < '0' || c > '9') {
            return false;
        }
        v = v * 10 + (c - '0');
        if (v > UINT32_MAX) {
            return false;
        }
    }
    return false;
}

// A part is a CBOR array:
// sequence number, number of fragments, message length, message checksum, data.
static bool parse_part(uint8_t *bytes, size_t len, part_t *part)
{
    const uint8_t *p = bytes;
    const uint8_t *end = bytes + len;

    if (len == 0 || *p++ != CBOR_ARRAY_OF_5) {
        return false;
    }
    if (!cbor_head(&p, end, CBOR_UINT, &part->seq) ||
        !cbor_head(&p, end, CBOR_UINT, &part->count) ||
        !cbor_head(&p, end, CBOR_UINT, &part->len) ||
        !cbor_head(&p, end, CBOR_UINT, &part->checksum) || !cbor_bytes(&p, end, &part->data_len)) {
        return false;
    }
    part->data = bytes + (p - bytes);
    // The message must end inside the last fragment.
    return part->seq > 0 && part->count > 0 && part->data_len > 0 &&
           part->len <= (uint64_t)part->count * part->data_len &&
           part->len > (uint64_t)(part->count - 1) * part->data_len;
}

static uint64_t rotl(uint64_t x, int k)
{
    return x << k | x >> (64 - k);
}

// xoshiro256**, scaled to 0..1. Rounding can make it exactly 1.0.
static double random_double(uint64_t s[4])
{
    uint64_t r = rotl(s[1] * 5, 7) * 9;
    uint64_t t = s[1] << 17;

    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= t;
    s[3] = rotl(s[3], 45);
    return (double)r / 0x1p64;
}

// Picks how many fragments are in a mixed part. The chance of d is proportional to 1 / d.
// This is the alias method, and the sender does exactly the same.
// Don't reorder steps or change double to float, or we get other fragments than the sender.
static uint32_t random_degree(uint32_t count, uint64_t s[4])
{
    double p[UR_FRAGMENTS_MAX];
    uint8_t alias[UR_FRAGMENTS_MAX] = {0};
    uint8_t stack[UR_FRAGMENTS_MAX]; // p < 1 grows from the start, the rest from the end
    uint32_t small = 0;
    uint32_t large = count;
    double sum = 0;

    for (uint32_t i = 0; i < count; i++) {
        sum += 1.0 / (i + 1);
    }
    for (uint32_t i = count; i-- > 0;) {
        p[i] = 1.0 / (i + 1) * count / sum;
        if (p[i] < 1.0) {
            stack[small++] = (uint8_t)i;
        } else {
            stack[--large] = (uint8_t)i;
        }
    }
    while (small > 0 && large < count) {
        uint8_t a = stack[--small];
        uint8_t g = stack[large++];

        alias[a] = g;
        p[g] += p[a] - 1.0;
        if (p[g] < 1.0) {
            stack[small++] = g;
        } else {
            stack[--large] = g;
        }
    }
    // The rest would be 1.0 without rounding errors.
    while (small > 0) {
        p[stack[--small]] = 1.0;
    }
    while (large < count) {
        p[stack[large++]] = 1.0;
    }

    double r1 = random_double(s);
    double r2 = random_double(s);
    uint32_t i = (uint32_t)(count * r1);

    if (i >= count) {
        i = count - 1;
    }
    return (r2 < p[i] ? i : alias[i]) + 1;
}

// Which fragments are in a part, one bit each. They follow from the sequence number and checksum.
// Returns 0 on error.
static uint64_t part_fragments(const part_t *part)
{
    uint8_t seed[8];
    uint8_t digest[32];
    uint8_t left[UR_FRAGMENTS_MAX];
    uint64_t s[4];
    uint64_t set = 0;
    uint32_t n = part->count;

    if (part->seq <= n) {
        return 1ULL << (part->seq - 1);
    }
    put_be32(seed, part->seq);
    put_be32(seed + 4, part->checksum);
    if (hash_sha256(seed, sizeof(seed), digest, sizeof(digest)) != PSA_SUCCESS) {
        return 0;
    }
    for (int i = 0; i < 4; i++) {
        s[i] = (uint64_t)get_be32(&digest[8 * i]) << 32 | get_be32(&digest[8 * i + 4]);
    }
    uint32_t degree = random_degree(n, s);

    for (uint32_t i = 0; i < n; i++) {
        left[i] = (uint8_t)i;
    }
    while (degree--) {
        uint32_t i = (uint32_t)(random_double(s) * n);

        if (i >= n) {
            return 0;
        }
        set |= 1ULL << left[i];
        n--;
        memmove(&left[i], &left[i + 1], n - i);
    }
    return set;
}

static uint8_t *place(const ur_t *ur, uint32_t i)
{
    return ur->buf + i * ur->fragment;
}

static void xor_into(uint8_t *to, const uint8_t *from, size_t n)
{
    while (n--) {
        *to++ ^= *from++;
    }
}

// Gaussian elimination. We XOR the rows we have out of the new part, and what is left is a new row.
// This way mixed parts need no extra RAM.
static void add_row(ur_t *ur, uint64_t set, uint8_t *data)
{
    for (uint32_t i = 0; i < ur->count; i++) {
        if (!(set >> i & 1)) {
            continue;
        }
        if (!(ur->have >> i & 1)) {
            ur->rows[i] = set;
            ur->have |= 1ULL << i;
            memcpy(place(ur, i), data, ur->fragment);
            return;
        }
        set ^= ur->rows[i];
        xor_into(data, place(ur, i), ur->fragment);
    }
}

// Back substitution, once all rows are there. Row i then holds only fragment i.
static void solve(ur_t *ur)
{
    for (uint32_t i = ur->count; i-- > 0;) {
        for (uint32_t k = i + 1; k < ur->count; k++) {
            if (ur->rows[i] >> k & 1) {
                xor_into(place(ur, i), place(ur, k), ur->fragment);
            }
        }
        ur->rows[i] = 1ULL << i;
    }
}

static bool too_big(const ur_t *ur, uint32_t len)
{
    return len > BITCOIN_PSBT_FILE_MAX + PSBT_HEAD || len > ur->size;
}

static bool same_message(const ur_t *ur, const part_t *part)
{
    return ur->count == part->count && ur->fragment == part->data_len && ur->len == part->len &&
           ur->checksum == part->checksum;
}

static ur_result_t take_part(ur_t *ur, uint8_t *bytes, size_t len, uint32_t seq, uint32_t count)
{
    part_t part;

    if (!parse_part(bytes, len, &part) || part.seq != seq || part.count != count) {
        return UR_IGNORED;
    }
    if (too_big(ur, part.len) || part.count > UR_FRAGMENTS_MAX ||
        part.count * part.data_len > ur->size) {
        return UR_TOO_BIG;
    }
    uint64_t set = part_fragments(&part);

    if (!set) {
        return UR_IGNORED;
    }
    if (!same_message(ur, &part)) {
        ur_init(ur, ur->buf, ur->size);
        ur->count = part.count;
        ur->fragment = part.data_len;
        ur->len = part.len;
        ur->checksum = part.checksum;
    }
    add_row(ur, set, part.data);
    if (ur->have != UINT64_MAX >> (64 - ur->count)) {
        return UR_PART;
    }
    solve(ur);
    if (crc32(ur->buf, ur->len) != ur->checksum) {
        ur_init(ur, ur->buf, ur->size);
        return UR_IGNORED;
    }
    return UR_COMPLETE;
}

// A small PSBT fits in one code. That code has the message directly, without the part array.
static ur_result_t take_whole(ur_t *ur, const uint8_t *bytes, size_t len)
{
    if (too_big(ur, (uint32_t)len)) {
        return UR_TOO_BIG;
    }
    ur_init(ur, ur->buf, ur->size);
    memcpy(ur->buf, bytes, len);
    ur->count = 1;
    ur->fragment = (uint32_t)len;
    ur->len = (uint32_t)len;
    ur->checksum = crc32(bytes, len);
    ur->have = 1;
    ur->rows[0] = 1;
    return UR_COMPLETE;
}

void ur_init(ur_t *ur, uint8_t *buf, size_t size)
{
    memset(ur, 0, sizeof(*ur));
    ur->buf = buf;
    ur->size = size;
}

ur_result_t ur_code(ur_t *ur, uint8_t *text, size_t len)
{
    const uint8_t *p = text + SCHEME_LEN;
    const uint8_t *end = text + len;
    uint32_t seq = 0;
    uint32_t count = 0;
    size_t n;

    if (len <= SCHEME_LEN) {
        return UR_IGNORED;
    }
    for (size_t i = 0; i < SCHEME_LEN; i++) {
        if (lower(text[i]) != SCHEME[i]) {
            return UR_IGNORED;
        }
    }
    // A part has "<seq>-<count>/" before the words.
    bool whole = !memchr(p, '/', (size_t)(end - p));

    if (!whole && (!number(&p, end, '-', &seq) || !number(&p, end, '/', &count))) {
        return UR_IGNORED;
    }
    if (!decode_words(p, (size_t)(end - p), text, &n)) {
        return UR_IGNORED;
    }
    return whole ? take_whole(ur, text, n) : take_part(ur, text, n, seq, count);
}

void ur_progress(const ur_t *ur, uint32_t *have, uint32_t *count)
{
    *have = 0;
    *count = ur->count;
    for (uint64_t rows = ur->have; rows; rows &= rows - 1) {
        (*have)++;
    }
}

bool ur_psbt(const ur_t *ur, const uint8_t **psbt, size_t *len)
{
    const uint8_t *p = ur->buf;
    uint32_t n;

    if (ur->len == 0 || !cbor_bytes(&p, ur->buf + ur->len, &n)) {
        return false;
    }
    *psbt = p;
    *len = n;
    return true;
}
