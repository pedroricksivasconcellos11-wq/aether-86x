/*
 * Aether-x86 OS v3.0 - True-Color VESA VBE Linear Framebuffer Graphics Driver
 * 100% Pure Freestanding C. Supports 32bpp/24bpp, flicker-free double buffering,
 * Aero-style alpha glass blending, soft shadows, rounded rects, and resize cursors.
 */
#ifndef AETHER_GFX_H
#define AETHER_GFX_H

#include "types.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

typedef enum {
    CURSOR_ARROW       = 0,
    CURSOR_HAND        = 1,
    CURSOR_IBEAM       = 2,
    CURSOR_RESIZE_H    = 3,
    CURSOR_RESIZE_V    = 4,
    CURSOR_RESIZE_DIAG = 5,
} cursor_style_t;

bool gfx_init(void);
bool gfx_is_active(void);
int  gfx_width(void);
int  gfx_height(void);
uint8_t gfx_bpp(void);
uint32_t *gfx_backbuffer(void);

/* Clipping control for window interiors */
void gfx_set_clip(int x, int y, int w, int h);
void gfx_reset_clip(void);

/* Drawing primitives (render to RAM backbuffer cleanly) */
void gfx_putpixel(int x, int y, uint32_t rgb);
void gfx_putpixel_alpha(int x, int y, uint32_t rgb, uint8_t alpha);
void gfx_fill_rect(int x, int y, int w, int h, uint32_t rgb);
void gfx_fill_rect_alpha(int x, int y, int w, int h, uint32_t rgb, uint8_t alpha);
void gfx_rect(int x, int y, int w, int h, uint32_t rgb);
void gfx_fill_grad_v(int x, int y, int w, int h, uint32_t top_rgb, uint32_t bot_rgb);
void gfx_fill_grad_v_alpha(int x, int y, int w, int h, uint32_t top_rgb, uint32_t bot_rgb, uint8_t alpha);
void gfx_fill_circle(int cx, int cy, int r, uint32_t rgb);
void gfx_fill_circle_alpha(int cx, int cy, int r, uint32_t rgb, uint8_t alpha);
void gfx_fill_rounded_rect(int x, int y, int w, int h, int r, uint32_t rgb);
void gfx_fill_rounded_rect_alpha(int x, int y, int w, int h, int r, uint32_t rgb, uint8_t alpha);
void gfx_line(int x0, int y0, int x1, int y1, uint32_t rgb);
void gfx_draw_shadow_box(int x, int y, int w, int h);
void gfx_draw_shadow_soft(int x, int y, int w, int h);
void gfx_draw_aero_glass(int x, int y, int w, int h, uint32_t tint_rgb, uint8_t alpha, bool active);

/* Crisp Bitmap & Anti-Aliased Font Rendering */
#define FONT_STYLE_COUNT 4
void        gfx_set_font_style(int style);
int         gfx_get_font_style(void);
const char *gfx_font_style_name(int style);
void gfx_draw_char(int x, int y, char c, uint32_t fg, uint32_t bg, bool opaque);
void gfx_draw_text(int x, int y, const char *s, uint32_t fg);
void gfx_draw_text_shadow(int x, int y, const char *s, uint32_t fg, uint32_t shadow);
void gfx_draw_text_bg(int x, int y, const char *s, uint32_t fg, uint32_t bg);
void gfx_draw_text_scale(int x, int y, const char *s, uint32_t fg, int scale);
void gfx_draw_text_bold(int x, int y, const char *s, uint32_t fg);
void gfx_blit_rgba32_2x(int dx, int dy, const uint8_t *rgba, int w, int h);

/* Present backbuffer & hardware-smooth mouse cursor overlay */
void gfx_set_cursor_hidden(bool hidden);
bool gfx_is_cursor_hidden(void);
void gfx_present_full(int cursor_x, int cursor_y, cursor_style_t style);
void gfx_present_rect(int x, int y, int w, int h, int cursor_x, int cursor_y, cursor_style_t style);
void gfx_update_cursor_only(int old_x, int old_y, int new_x, int new_y, cursor_style_t style);

#endif
