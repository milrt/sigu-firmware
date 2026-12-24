// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

// Runs the UR decoder and encoder (nonsecure/camera/src/ur.c, ur_encode.c) for tests/test_ur.py.
// "encode" reads a PSBT from stdin and prints one code per line.
// Without it, each line on stdin is the text of a QR code, and we print the result for each:
// "ignored", "big", "part <have> <count>" or "psbt <hex>".
// The hex is "none" if the message is not a byte string.

#include "ur.h"
#include "ur_encode.h"

#include <psa/crypto.h>
#include <stdio.h>
#include <string.h>

static void print_psbt(const ur_t *ur)
{
    const uint8_t *psbt;
    size_t len;

    if (!ur_psbt(ur, &psbt, &len)) {
        printf("psbt none\n");
        return;
    }
    printf("psbt ");
    for (size_t i = 0; i < len; i++) {
        printf("%02x", psbt[i]);
    }
    printf("\n");
}

// The PSBT on stdin as codes, a line each.
static int encode(void)
{
    static uint8_t psbt[BITCOIN_PSBT_FILE_MAX + 1];
    char text[BITCOIN_UR_CODE_MAX + 1];
    ur_encoder_t e;

    if (!ur_encoder_init(&e, psbt, fread(psbt, 1, sizeof(psbt), stdin))) {
        return 1;
    }
    for (uint32_t i = 0; i < e.count; i++) {
        if (ur_encode(&e, i, text) != strlen(text)) {
            return 1;
        }
        printf("%s\n", text);
    }
    return 0;
}

int main(int argc, char **argv)
{
    static uint8_t buf[UR_BUF_SIZE];
    static char line[16384];
    uint32_t have, count;
    ur_t ur;

    if (argc > 1 && !strcmp(argv[1], "encode")) {
        return encode();
    }
    if (psa_crypto_init() != PSA_SUCCESS) {
        return 1;
    }
    ur_init(&ur, buf, sizeof(buf));
    while (fgets(line, sizeof(line), stdin)) {
        switch (ur_code(&ur, (uint8_t *)line, strcspn(line, "\n"))) {
        case UR_IGNORED:
            printf("ignored\n");
            break;
        case UR_TOO_BIG:
            printf("big\n");
            break;
        case UR_PART:
            ur_progress(&ur, &have, &count);
            printf("part %u %u\n", have, count);
            break;
        case UR_COMPLETE:
            print_psbt(&ur);
            break;
        }
    }
    return 0;
}
