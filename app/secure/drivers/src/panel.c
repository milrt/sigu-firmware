// Copyright (C) 2025 milrt <milrt@proton.me>
// SPDX-License-Identifier: GPL-3.0-or-later

#include "drivers/panel.h"
#include "panel_hw.h"
#include "shared/mem_util.h"
#include <string.h>
#include <zephyr/devicetree.h>

// There is no full framebuffer.
// 240x240 RGB565 needs 115 KB, which is more than the SRAM of the TF-M partition.
// We record the draw calls, and the flush draws them into one band at a time.
//
// We only send a band if its ops differ from the frame on the panel.
// We compare the ops themselves and not a hash of the pixels.
// The author of a PSBT chooses the address.
// So they could choose one whose band has the same hash as the last one,
// and the old address would stay on the screen.

#define BAND_H 24
#define OPS_MAX 40
#define TEXT_MAX 512

#define OVERFLOW_BG RGB565(0xE33124)

// Color calibration. The devicetree of the board sets it at build time (sigu-panel-*).
// Saturation and contrast are in percent, and 100 doesn't change the colors.
// Gamma picks an ST7789 GAMSET curve: 0 is 2.2, 1 is 1.8, 2 is 2.5, 3 is 1.0.
#define CAL_SAT DT_PROP(DT_PATH(zephyr_user), sigu_panel_saturation)
#define CAL_CON DT_PROP(DT_PATH(zephyr_user), sigu_panel_contrast)
#define CAL_GAMMA DT_PROP(DT_PATH(zephyr_user), sigu_panel_gamma)

_Static_assert(CAL_SAT <= 200, "sigu-panel-saturation must be 0 to 200");
_Static_assert(CAL_CON <= 200, "sigu-panel-contrast must be 0 to 200");
_Static_assert(CAL_GAMMA <= 3, "sigu-panel-gamma must be 0 to 3");

enum op_kind {
    OP_RECT,
    OP_TEXT,
    OP_MONO,
};

struct op {
    uint8_t kind;
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    uint16_t color;
    // For OP_MONO: the scale.
    uint16_t scale;
    // For OP_TEXT the offset in `text`, for OP_MONO the offset in `mono`.
    uint16_t text;
    const font_t *font;
};

struct frame {
    struct op ops[OPS_MAX];
    char text[TEXT_MAX];
    uint8_t mono[PANEL_MONO_MAX];
    size_t nops;
    size_t text_len;
    size_t mono_len;
    uint16_t bg;
    // A draw call didn't fit.
    // Then the whole frame is red, so we never show a frame with missing text.
    bool overflow;
};

static uint16_t band[PANEL_W * BAND_H];
static struct frame cur;
static struct frame sent;
static bool sent_valid;
static bool dirty;
// A flush is running, and the band at flush_y is the next one to check.
// `cur` must not change until the flush is done.
static bool flushing;
static int flush_y;

void panel_init(void)
{
    panel_hw_init();
    panel_hw_blank(false);
    panel_hw_gamma(CAL_GAMMA);
    sent_valid = false;
}

// The text pool may hold seed words, so wipe the old frame and don't just reset it.
void panel_clear(uint16_t color)
{
    mem_zeroize(&cur, sizeof(cur));
    cur.bg = color;
    dirty = true;
}

static struct op *add_op(enum op_kind kind, int x, int y, int w, int h)
{
    struct op *o;

    if (cur.nops == OPS_MAX) {
        cur.overflow = true;
        return NULL;
    }

    o = &cur.ops[cur.nops++];
    o->kind = kind;
    o->x = x;
    o->y = y;
    o->w = w;
    o->h = h;
    dirty = true;
    return o;
}

void panel_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    struct op *o = add_op(OP_RECT, x, y, w, h);

    if (o) {
        o->color = color;
    }
}

// We copy the text, because it is often on the caller's stack.
static void add_text(int x, int y, const char *s, size_t n, const font_t *f, uint16_t fg)
{
    struct op *o;

    if (n == 0) {
        return;
    }
    if (cur.text_len + n + 1 > TEXT_MAX) {
        cur.overflow = true;
        return;
    }

    o = add_op(OP_TEXT, x, y, 0, f->line_height);
    if (!o) {
        return;
    }
    o->color = fg;
    o->font = f;
    o->text = cur.text_len;
    memcpy(&cur.text[cur.text_len], s, n);
    cur.text_len += n + 1;
}

// We copy the bits like the text, so that we can compare the frame with the one
// on the panel byte by byte.
void panel_draw_mono(int x, int y, const uint8_t *bits, int w, int h, int scale, uint16_t fg)
{
    size_t n = ((size_t)w * h + 7) / 8;
    struct op *o;

    if (w <= 0 || h <= 0 || scale <= 0) {
        return;
    }
    if (cur.mono_len + n > PANEL_MONO_MAX) {
        cur.overflow = true;
        return;
    }

    o = add_op(OP_MONO, x, y, w * scale, h * scale);
    if (!o) {
        return;
    }
    o->color = fg;
    o->scale = scale;
    o->text = cur.mono_len;
    memcpy(&cur.mono[cur.mono_len], bits, n);
    cur.mono_len += n;
}

void panel_draw_text(int x, int y, const char *s, const font_t *f, uint16_t fg)
{
    add_text(x, y, s, strlen(s), f, fg);
}

static int glyph_id(char c)
{
    unsigned char u = c;

    if (u < FONT_FIRST || u >= FONT_FIRST + FONT_GLYPHS) {
        return -1;
    }
    return u - FONT_FIRST;
}

// Returns the advance in whole pixels, rounded, including the kerning with the next letter.
static int advance(const font_t *f, int g, int next)
{
    int adv = f->glyph[g].adv;

    if (next >= 0) {
        uint8_t l = f->kern_left[g];
        uint8_t r = f->kern_right[next];

        if (l && r) {
            adv += f->kern[(l - 1) * f->kern_right_n + (r - 1)];
        }
    }
    return (adv + 8) >> 4;
}

int panel_text_width(const char *s, const font_t *f)
{
    int w = 0;

    for (; *s; s++) {
        int g = glyph_id(*s);

        if (g >= 0) {
            w += advance(f, g, glyph_id(s[1]));
        }
    }
    return w;
}

// Returns how many chars of `s` fit on a line of `w` px.
// It breaks at the last space that fits, or else inside the word, and takes at least one char.
// An address has no spaces, and its end matters as much as its start.
// So addresses wrap and are never cut.
static size_t line_fit(const char *s, int w, const font_t *f)
{
    size_t space = 0;
    int x = 0;
    size_t i;

    for (i = 0; s[i]; i++) {
        int g = glyph_id(s[i]);

        if (s[i] == ' ') {
            space = i;
        }
        if (g >= 0) {
            x += advance(f, g, glyph_id(s[i + 1]));
        }
        if (x > w) {
            if (space) {
                return space;
            }
            return i ? i : 1;
        }
    }
    return i;
}

int panel_draw_text_wrapped(int x, int y, int w, const char *s, const font_t *f, uint16_t fg)
{
    int h = 0;

    do {
        size_t n = line_fit(s, w, f);

        add_text(x, y + h, s, n, f, fg);
        s += n;
        while (*s == ' ') {
            s++;
        }
        h += f->line_height;
    } while (*s);
    return h;
}

static uint16_t *at(int x, int y, int y0)
{
    if (x < 0 || x >= PANEL_W || y < y0 || y >= y0 + BAND_H) {
        return NULL;
    }
    return &band[(y - y0) * PANEL_W + x];
}

// Alpha blending in RGB565 for anti-aliased text. The alpha is rounded to steps of 1/32.
static uint16_t mix(uint16_t fg, uint16_t bg, uint8_t a)
{
    uint32_t f;
    uint32_t b;
    uint32_t r;

    if (a == 255) {
        return fg;
    }
    if (a == 0 || fg == bg) {
        return bg;
    }

    a = (a + 4) >> 3;
    f = (fg | ((uint32_t)fg << 16)) & 0x07E0F81F;
    b = (bg | ((uint32_t)bg << 16)) & 0x07E0F81F;
    r = ((((f - b) * a) >> 5) + b) & 0x07E0F81F;
    return (uint16_t)((r >> 16) | r);
}

static int clamp8(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

// Applies saturation around the luma, then contrast around mid gray, with 8 bits.
// With 100 and 100, `c` doesn't change.
static uint16_t cal(uint16_t c)
{
    int r5 = c >> 11;
    int g6 = (c >> 5) & 0x3F;
    int b5 = c & 0x1F;
    int rgb[3] = {(r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2)};
    int y = (77 * rgb[0] + 150 * rgb[1] + 29 * rgb[2]) >> 8;

    for (int i = 0; i < 3; i++) {
        int v = y + (rgb[i] - y) * CAL_SAT / 100;

        rgb[i] = clamp8((v - 128) * CAL_CON / 100 + 128);
    }
    return (uint16_t)(((rgb[0] >> 3) << 11) | ((rgb[1] >> 2) << 5) | (rgb[2] >> 3));
}

static void draw_rect(const struct op *o, int y0)
{
    uint16_t c = cal(o->color);

    for (int y = o->y; y < o->y + o->h; y++) {
        for (int x = o->x; x < o->x + o->w; x++) {
            uint16_t *p = at(x, y, y0);

            if (p) {
                *p = c;
            }
        }
    }
}

static void draw_glyph(const font_t *f, const font_glyph_t *g, int x, int y, uint16_t fg, int y0)
{
    for (int r = 0; r < g->h; r++) {
        for (int c = 0; c < g->w; c++) {
            uint32_t k = (uint32_t)r * g->w + c;
            uint8_t byte = f->bitmap[g->bitmap + k / 2];
            uint8_t a = (k & 1) ? byte & 0x0F : byte >> 4;
            uint16_t *p = at(x + c, y + r, y0);

            if (p && a) {
                *p = mix(fg, *p, a * 17);
            }
        }
    }
}

static void draw_mono(const struct op *o, int y0)
{
    const uint8_t *bits = &cur.mono[o->text];
    int scale = o->scale;
    int w = o->w / scale;
    uint16_t fg = cal(o->color);
    // Only go through the rows of this band.
    // The viewfinder covers many bands, and NS stops while we render one.
    int top = o->y > y0 ? o->y : y0;
    int end = o->y + o->h < y0 + BAND_H ? o->y + o->h : y0 + BAND_H;

    for (int y = top; y < end; y++) {
        for (int x = o->x; x < o->x + o->w; x++) {
            uint32_t i = (uint32_t)((y - o->y) / scale) * w + (x - o->x) / scale;
            uint16_t *p = at(x, y, y0);

            if (p && ((bits[i >> 3] >> (i & 7)) & 1)) {
                *p = fg;
            }
        }
    }
}

// Each glyph box has its own offset from the baseline.
static void draw_text(const struct op *o, const char *s, int y0)
{
    const font_t *f = o->font;
    int base = o->y + f->line_height - f->base_line;
    int pen = o->x;
    uint16_t fg = cal(o->color);

    for (; *s; s++) {
        int g = glyph_id(*s);
        const font_glyph_t *gl;

        if (g < 0) {
            continue;
        }
        gl = &f->glyph[g];
        draw_glyph(f, gl, pen + gl->x, base - gl->h - gl->y, fg, y0);
        pen += advance(f, g, glyph_id(s[1]));
    }
}

static bool hits(const struct op *o, int y0)
{
    return o->y < y0 + BAND_H && o->y + o->h > y0;
}

static void render(int y0)
{
    uint16_t bg = cal(cur.overflow ? OVERFLOW_BG : cur.bg);

    for (size_t i = 0; i < PANEL_W * BAND_H; i++) {
        band[i] = bg;
    }
    if (cur.overflow) {
        return;
    }

    for (size_t i = 0; i < cur.nops; i++) {
        const struct op *o = &cur.ops[i];

        if (!hits(o, y0)) {
            continue;
        }
        if (o->kind == OP_TEXT) {
            draw_text(o, &cur.text[o->text], y0);
        } else if (o->kind == OP_MONO) {
            draw_mono(o, y0);
        } else {
            draw_rect(o, y0);
        }
    }
}

static bool same_op(const struct op *a, const struct op *b)
{
    if (a->kind != b->kind || a->x != b->x || a->y != b->y || a->w != b->w || a->h != b->h ||
        a->color != b->color || a->scale != b->scale || a->font != b->font) {
        return false;
    }
    if (a->kind == OP_MONO) {
        size_t n = ((size_t)(a->w / a->scale) * (a->h / a->scale) + 7) / 8;

        return memcmp(&cur.mono[a->text], &sent.mono[b->text], n) == 0;
    }
    return a->kind != OP_TEXT || strcmp(&cur.text[a->text], &sent.text[b->text]) == 0;
}

// True if the band at y0 has the same ops, in the same order, as the frame on the panel.
static bool band_same(int y0)
{
    size_t i = 0;
    size_t j = 0;

    if (!sent_valid || cur.overflow || sent.overflow || cur.bg != sent.bg) {
        return false;
    }

    for (;;) {
        while (i < cur.nops && !hits(&cur.ops[i], y0)) {
            i++;
        }
        while (j < sent.nops && !hits(&sent.ops[j], y0)) {
            j++;
        }
        if (i == cur.nops || j == sent.nops) {
            return i == cur.nops && j == sent.nops;
        }
        if (!same_op(&cur.ops[i], &sent.ops[j])) {
            return false;
        }
        i++;
        j++;
    }
}

static void swap_band(void)
{
    for (size_t i = 0; i < PANEL_W * BAND_H; i++) {
        band[i] = __builtin_bswap16(band[i]);
    }
}

struct window {
    int x0;
    int y0;
    int x1; // one past the last column
    int y1; // one past the last row
};

static void window_add(struct window *win, const struct op *o, int y0)
{
    int x1 = o->x + o->w < PANEL_W ? o->x + o->w : PANEL_W;
    int y1 = o->y + o->h < y0 + BAND_H ? o->y + o->h : y0 + BAND_H;
    int x = o->x > 0 ? o->x : 0;
    int y = o->y > y0 ? o->y : y0;

    win->x0 = x < win->x0 ? x : win->x0;
    win->y0 = y < win->y0 ? y : win->y0;
    win->x1 = x1 > win->x1 ? x1 : win->x1;
    win->y1 = y1 > win->y1 ? y1 : win->y1;
}

// Finds the part of the band at y0 that can differ from the panel.
// If the background is the same, only the pixels under an op of either frame can differ.
// We don't know the width of a text op here, so with text we send the whole band.
// Fewer pixels take less time on the wire, and the viewfinder of the camera needs that.
static struct window band_window(int y0)
{
    struct window all = {0, y0, PANEL_W, y0 + BAND_H};
    struct window win = {PANEL_W, y0 + BAND_H, 0, y0};
    const struct frame *frames[] = {&cur, &sent};

    if (!sent_valid || cur.overflow || sent.overflow || cur.bg != sent.bg) {
        return all;
    }
    for (size_t f = 0; f < 2; f++) {
        for (size_t i = 0; i < frames[f]->nops; i++) {
            const struct op *o = &frames[f]->ops[i];

            if (!hits(o, y0)) {
                continue;
            }
            if (o->kind == OP_TEXT) {
                return all;
            }
            window_add(&win, o, y0);
        }
    }
    return win.x0 < win.x1 && win.y0 < win.y1 ? win : all;
}

// Moves the pixels of the window to the start of the band buffer, row by row.
static void pack_band(const struct window *win, int y0)
{
    int w = win->x1 - win->x0;
    uint16_t *out = band;

    for (int y = win->y0; y < win->y1; y++) {
        memmove(out, &band[(y - y0) * PANEL_W + win->x0], (size_t)w * sizeof(*band));
        out += w;
    }
}

// Starts sending the next band that changed. Returns false if there is none left.
static bool send_band(void)
{
    while (flush_y < PANEL_H) {
        int y0 = flush_y;

        flush_y += BAND_H;
        if (!band_same(y0)) {
            struct window win = band_window(y0);

            render(y0);
            swap_band();
            pack_band(&win, y0);
            panel_hw_write_start(win.x0, win.y0, win.x1 - win.x0, win.y1 - win.y0, band);
            return true;
        }
    }
    return false;
}

// Nothing may draw while a flush runs.
// If something did, the panel may show a mix of two frames, so the next flush sends every band.
void panel_flush_step(void)
{
    if (!flushing) {
        return;
    }
    while (panel_hw_write_done()) {
        if (!send_band()) {
            sent = cur;
            sent_valid = !dirty;
            flushing = false;
            return;
        }
    }
}

void panel_flush(void)
{
    if (!dirty || flushing) {
        return;
    }
    dirty = false;
    flushing = true;
    flush_y = 0;
    panel_flush_step();
}

bool panel_busy(void)
{
    return flushing;
}

void panel_flush_wait(void)
{
    while (flushing) {
        panel_flush_step();
    }
}

void panel_backlight(uint8_t percent)
{
    panel_hw_backlight(percent);
}
