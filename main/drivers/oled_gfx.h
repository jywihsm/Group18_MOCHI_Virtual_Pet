#pragma once

#include <stdbool.h>
#include <stdint.h>

#define GFX_W 128
#define GFX_H 64

typedef enum {
    GFX_SET = 0,
    GFX_CLEAR,
    GFX_XOR,
} gfx_mode_t;

enum {
    GFX_FLIP_H = 1 << 0,
    GFX_FLIP_V = 1 << 1,
};

void gfx_bind(uint8_t *framebuffer);
void gfx_clear(void);
void gfx_pixel(int x, int y, gfx_mode_t mode);
bool gfx_get_pixel(int x, int y);
void gfx_hline(int x, int y, int w, gfx_mode_t mode);
void gfx_vline(int x, int y, int h, gfx_mode_t mode);
void gfx_line(int x0, int y0, int x1, int y1, gfx_mode_t mode);
void gfx_rect(int x, int y, int w, int h, gfx_mode_t mode);
void gfx_fill_rect(int x, int y, int w, int h, gfx_mode_t mode);
void gfx_round_rect(int x, int y, int w, int h, gfx_mode_t mode);
void gfx_circle(int cx, int cy, int r, gfx_mode_t mode);
void gfx_bitmap(int x, int y, const uint8_t *bits, int w, int h, gfx_mode_t mode, uint8_t flags);
void gfx_bitmap_scaled(int x, int y, const uint8_t *bits, int w, int h, int scale, gfx_mode_t mode);
int gfx_char(int x, int y, char c, int scale, gfx_mode_t mode);
int gfx_text(int x, int y, const char *s, int scale, gfx_mode_t mode);
int gfx_text_width(const char *s, int scale);
void gfx_text_center(int y, const char *s, int scale, gfx_mode_t mode);
void gfx_text_right(int right_x, int y, const char *s, int scale, gfx_mode_t mode);
