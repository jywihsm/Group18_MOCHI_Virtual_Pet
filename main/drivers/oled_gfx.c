#include "oled_gfx.h"

#include <stdlib.h>
#include <string.h>
#include "font5x7.h"

static uint8_t *s_fb;

void gfx_bind(uint8_t *framebuffer)
{
    s_fb = framebuffer;
}

void gfx_clear(void)
{
    memset(s_fb, 0, GFX_W * GFX_H / 8);
}

void gfx_pixel(int x, int y, gfx_mode_t mode)
{
    if ((unsigned)x >= GFX_W || (unsigned)y >= GFX_H) {
        return;
    }
    uint8_t *b = &s_fb[(y >> 3) * GFX_W + x];
    uint8_t m = (uint8_t)(1u << (y & 7));
    switch (mode) {
    case GFX_SET:
        *b |= m;
        break;
    case GFX_CLEAR:
        *b &= (uint8_t)~m;
        break;
    case GFX_XOR:
        *b ^= m;
        break;
    }
}

bool gfx_get_pixel(int x, int y)
{
    if ((unsigned)x >= GFX_W || (unsigned)y >= GFX_H) {
        return false;
    }
    return (s_fb[(y >> 3) * GFX_W + x] >> (y & 7)) & 1;
}

void gfx_hline(int x, int y, int w, gfx_mode_t mode)
{
    for (int i = 0; i < w; i++) {
        gfx_pixel(x + i, y, mode);
    }
}

void gfx_vline(int x, int y, int h, gfx_mode_t mode)
{
    for (int i = 0; i < h; i++) {
        gfx_pixel(x, y + i, mode);
    }
}

void gfx_line(int x0, int y0, int x1, int y1, gfx_mode_t mode)
{
    int dx = abs(x1 - x0);
    int dy = -abs(y1 - y0);
    int sx = x0 < x1 ? 1 : -1;
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_pixel(x0, y0, mode);
        if (x0 == x1 && y0 == y1) {
            break;
        }
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

void gfx_rect(int x, int y, int w, int h, gfx_mode_t mode)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    gfx_hline(x, y, w, mode);
    if (h > 1) {
        gfx_hline(x, y + h - 1, w, mode);
    }
    if (h > 2) {
        gfx_vline(x, y + 1, h - 2, mode);
        if (w > 1) {
            gfx_vline(x + w - 1, y + 1, h - 2, mode);
        }
    }
}

void gfx_fill_rect(int x, int y, int w, int h, gfx_mode_t mode)
{
    for (int j = 0; j < h; j++) {
        gfx_hline(x, y + j, w, mode);
    }
}

void gfx_round_rect(int x, int y, int w, int h, gfx_mode_t mode)
{
    if (w < 3 || h < 3) {
        gfx_rect(x, y, w, h, mode);
        return;
    }
    gfx_hline(x + 1, y, w - 2, mode);
    gfx_hline(x + 1, y + h - 1, w - 2, mode);
    gfx_vline(x, y + 1, h - 2, mode);
    gfx_vline(x + w - 1, y + 1, h - 2, mode);
}

void gfx_circle(int cx, int cy, int r, gfx_mode_t mode)
{
    int x = r;
    int y = 0;
    int err = 1 - r;
    while (x >= y) {
        gfx_pixel(cx + x, cy + y, mode);
        gfx_pixel(cx + y, cy + x, mode);
        gfx_pixel(cx - y, cy + x, mode);
        gfx_pixel(cx - x, cy + y, mode);
        gfx_pixel(cx - x, cy - y, mode);
        gfx_pixel(cx - y, cy - x, mode);
        gfx_pixel(cx + y, cy - x, mode);
        gfx_pixel(cx + x, cy - y, mode);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

void gfx_bitmap(int x, int y, const uint8_t *bits, int w, int h, gfx_mode_t mode, uint8_t flags)
{
    int stride = (w + 7) / 8;
    for (int j = 0; j < h; j++) {
        int sy = (flags & GFX_FLIP_V) ? (h - 1 - j) : j;
        const uint8_t *row = &bits[sy * stride];
        for (int i = 0; i < w; i++) {
            int sx = (flags & GFX_FLIP_H) ? (w - 1 - i) : i;
            if (row[sx >> 3] & (0x80 >> (sx & 7))) {
                gfx_pixel(x + i, y + j, mode);
            }
        }
    }
}

void gfx_bitmap_scaled(int x, int y, const uint8_t *bits, int w, int h, int scale, gfx_mode_t mode)
{
    int stride = (w + 7) / 8;
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            if (bits[j * stride + (i >> 3)] & (0x80 >> (i & 7))) {
                gfx_fill_rect(x + i * scale, y + j * scale, scale, scale, mode);
            }
        }
    }
}

int gfx_char(int x, int y, char c, int scale, gfx_mode_t mode)
{
    if (c < FONT5X7_FIRST || c > FONT5X7_LAST) {
        c = '?';
    }
    const uint8_t *glyph = font5x7[c - FONT5X7_FIRST];
    for (int col = 0; col < 5; col++) {
        uint8_t bits = glyph[col];
        for (int row = 0; row < 7; row++) {
            if (bits & (1 << row)) {
                if (scale == 1) {
                    gfx_pixel(x + col, y + row, mode);
                } else {
                    gfx_fill_rect(x + col * scale, y + row * scale, scale, scale, mode);
                }
            }
        }
    }
    return 6 * scale;
}

int gfx_text(int x, int y, const char *s, int scale, gfx_mode_t mode)
{
    int start = x;
    while (*s) {
        x += gfx_char(x, y, *s++, scale, mode);
    }
    return x - start;
}

int gfx_text_width(const char *s, int scale)
{
    int n = (int)strlen(s);
    return n > 0 ? n * 6 * scale - scale : 0;
}

void gfx_text_center(int y, const char *s, int scale, gfx_mode_t mode)
{
    gfx_text((GFX_W - gfx_text_width(s, scale)) / 2, y, s, scale, mode);
}

void gfx_text_right(int right_x, int y, const char *s, int scale, gfx_mode_t mode)
{
    gfx_text(right_x - gfx_text_width(s, scale), y, s, scale, mode);
}
