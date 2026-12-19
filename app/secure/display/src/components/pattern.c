// Copyright (C) 2026 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "components/pattern.h"
#include "components/header.h"
#include "components/label.h"
#include "core/display_priv.h"
#include "core/text.h"
#include "shared/mem_util.h"
#include <stddef.h>

// A mirrored 5x5 shape in one color. We only store the 3 columns from the left edge to the middle.
// One solid shape is easier to remember than cells in different colors.
#define GRID 5
#define GRID_CELLS (GRID * GRID)
#define HALF 3
#define CELLS (GRID * HALF)
// With fewer filled cells, there is hardly a shape to see.
#define FILLED_MIN 5
#define PALETTE 8
#define ANIMALS 64
#define TEXT_X 12

// Both sizes have the card in the center and the words under it.
// This is the full size for setup, under the header.
#define BIG_SCALE 18
#define BIG_PAD 8
#define BIG_CARD (GRID * BIG_SCALE + 2 * BIG_PAD)
#define BIG_Y (HEADER_H + 8)
#define BIG_WORDS_Y (BIG_Y + BIG_CARD + 8)
#define BIG_HINT_Y (BIG_WORDS_Y + 24)

// The small size for the PIN screen.
#define SMALL_SCALE 12
#define SMALL_PAD 10
#define SMALL_CARD (GRID * SMALL_SCALE + 2 * SMALL_PAD)
#define SMALL_GAP 2

// RGB565 can show white exactly, so the card has no tint.
// The frame uses the select color of the theme, so the card stands out from a light background.
// Only the frame follows the theme.
#define CARD_COLOR RGB565(0xFFFFFF)
#define FRAME 2

typedef struct {
    uint32_t rgb;
    const char *name;
} shade_t;

typedef struct {
    // Bit row * HALF + col is set if the cell is filled.
    uint16_t cells;
    uint8_t color;
    uint8_t animal;
} pattern_t;

// Strong colors that are easy to tell apart on the light card. pattern_t.color is the index.
// We avoid BIP39 words as names.
// Orange, yellow, green and blue are such words, so they have other names here.
static const shade_t palette[PALETTE] = {
    {0xD32F2F, "red"},  {0xF57C00, "amber"}, {0xC9A400, "golden"}, {0x388E3C, "jade"},
    {0x0097A7, "teal"}, {0x1976D2, "azure"}, {0x7B1FA2, "purple"}, {0x616161, "gray"},
};

// 64 different animals, short and easy to spell.
// None of them is a BIP39 word, so nobody takes the pattern for seed words.
static const char *const animals[ANIMALS] = {
    "alpaca", "ant",     "badger", "bat",    "beagle", "beaver",  "bee",    "beetle",
    "bison",  "boar",    "bull",   "camel",  "canary", "cheetah", "cobra",  "cow",
    "crab",   "crow",    "dingo",  "eel",    "elk",    "emu",     "ferret", "finch",
    "gecko",  "gopher",  "heron",  "hippo",  "hyena",  "ibis",    "iguana", "koala",
    "lemur",  "llama",   "lynx",   "magpie", "mantis", "mole",    "moose",  "moth",
    "newt",   "octopus", "otter",  "owl",    "ox",     "penguin", "poodle", "puffin",
    "puma",   "robin",   "seal",   "shark",  "sheep",  "skunk",   "sloth",  "snail",
    "squid",  "stork",   "swan",   "toad",   "trout",  "walrus",  "wombat", "yak",
};

_Static_assert(GRID_CELLS <= 32, "the shape fits a 4-byte bitmap");
_Static_assert(256 % PALETTE == 0 && 256 % ANIMALS == 0, "a MAC byte picks with no bias");

static pattern_t view;
static psa_status_t view_status = PSA_ERROR_BAD_STATE;

static int filled(uint16_t cells)
{
    int n = 0;

    for (; cells; cells &= (uint16_t)(cells - 1)) {
        n++;
    }
    return n;
}

// Byte 0 of the MAC is the color and byte 1 the animal. Then each try for the shape uses 2 bytes.
// If a shape has too few filled cells, we try the next 2 bytes,
// so the same MAC always gives the same result. About 1 in 17 shapes has too few.
// If all 31 tries fail, we use the last one.
static void make_pattern(const uint8_t mac[BITCOIN_PATTERN_MAC_SIZE])
{
    view.color = mac[0] % PALETTE;
    view.animal = mac[1] % ANIMALS;
    for (size_t at = 2; at + 1 < BITCOIN_PATTERN_MAC_SIZE; at += 2) {
        view.cells = (uint16_t)((mac[at] | mac[at + 1] << 8) & ((1u << CELLS) - 1));
        if (filled(view.cells) >= FILLED_MIN) {
            break;
        }
    }
}

// The shape in the format of panel_draw_mono(). The right columns mirror the left ones.
static void shape_bits(uint16_t cells, uint8_t bits[4])
{
    for (size_t i = 0; i < 4; i++) {
        bits[i] = 0;
    }
    for (int row = 0; row < GRID; row++) {
        for (int col = 0; col < GRID; col++) {
            int half = col < HALF ? col : GRID - 1 - col;
            int bit = row * GRID + col;

            if (cells & (1u << (row * HALF + half))) {
                bits[bit / 8] |= (uint8_t)(1u << (bit % 8));
            }
        }
    }
}

// Draws the shape on a light card. Its color doesn't follow the theme.
static void draw_card(int x, int y, int scale, int pad)
{
    uint8_t bits[4];
    int size = GRID * scale + 2 * pad;

    panel_fill_rect(x - FRAME, y - FRAME, size + 2 * FRAME, size + 2 * FRAME, COL_SELECT);
    panel_fill_rect(x, y, size, size, CARD_COLOR);
    shape_bits(view.cells, bits);
    panel_draw_mono(x + pad, y + pad, bits, GRID, GRID, scale, RGB565(palette[view.color].rgb));
}

// Draws for example "azure otter": the color of the shape, then the animal.
static void draw_words(int y, const font_t *font)
{
    char line[32];
    size_t len = 0;

    line[0] = '\0';
    text_add(line, sizeof(line), &len, palette[view.color].name);
    text_add(line, sizeof(line), &len, " ");
    text_add(line, sizeof(line), &len, animals[view.animal]);
    label_draw(line, font, COL_INK, LABEL_TOP_MID, 0, y);
}

static const char *none_text(void)
{
    // This view would have used the last try.
    if (view_status == PSA_ERROR_NOT_PERMITTED) {
        return "no tries left, wallet wiped";
    }
    return "pattern unavailable";
}

void pattern_view_start(const char *digits)
{
    uint8_t mac[BITCOIN_PATTERN_MAC_SIZE];

    view_status = bitcoin_core_pattern(bitcoin_core_session_production(), digits, mac);
    if (view_status == PSA_SUCCESS) {
        make_pattern(mac);
    }
    mem_zeroize(mac, sizeof(mac));
}

void pattern_view_set(const uint8_t mac[BITCOIN_PATTERN_MAC_SIZE])
{
    make_pattern(mac);
    view_status = PSA_SUCCESS;
}

void pattern_view_draw(const char *title, const char *hint)
{
    header_draw(title);
    if (view_status != PSA_SUCCESS) {
        panel_draw_text_wrapped(TEXT_X, BIG_Y + 20, PANEL_W - 2 * TEXT_X, none_text(), &font_20,
                                COL_ALERT);
        return;
    }
    draw_card((PANEL_W - BIG_CARD) / 2, BIG_Y, BIG_SCALE, BIG_PAD);
    draw_words(BIG_WORDS_Y, &font_20);
    if (hint) {
        label_draw_centered_in(hint, &font_16, COL_MUTE, 0, PANEL_W, BIG_HINT_Y);
    }
}

void pattern_view_draw_small(int y)
{
    if (view_status != PSA_SUCCESS) {
        panel_draw_text_wrapped(TEXT_X, y, PANEL_W - 2 * TEXT_X, none_text(), &font_16, COL_ALERT);
        return;
    }
    draw_card((PANEL_W - SMALL_CARD) / 2, y, SMALL_SCALE, SMALL_PAD);
    draw_words(y + SMALL_CARD + SMALL_GAP, &font_20);
}

void pattern_view_wipe(void)
{
    mem_zeroize(&view, sizeof(view));
    view_status = PSA_ERROR_BAD_STATE;
}
