/*
 * Aether-x86 OS v2.0 - VGA 80x25 Text Mode Driver with Pinned Status Bar & Themes
 */
#ifndef AETHER_VGA_H
#define AETHER_VGA_H

#include "types.h"

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA_MEM    ((volatile uint16_t *)0x000B8000)

enum vga_color {
    VGA_BLACK = 0,
    VGA_BLUE = 1,
    VGA_GREEN = 2,
    VGA_CYAN = 3,
    VGA_RED = 4,
    VGA_MAGENTA = 5,
    VGA_BROWN = 6,
    VGA_LIGHT_GREY = 7,
    VGA_DARK_GREY = 8,
    VGA_LIGHT_BLUE = 9,
    VGA_LIGHT_GREEN = 10,
    VGA_LIGHT_CYAN = 11,
    VGA_LIGHT_RED = 12,
    VGA_LIGHT_MAGENTA = 13,
    VGA_YELLOW = 14,
    VGA_WHITE = 15,
};

typedef struct {
    const char *name;
    uint8_t bg;
    uint8_t fg;
    uint8_t accent;
    uint8_t prompt;
    uint8_t warn;
    uint8_t err;
    uint8_t bar_bg;
    uint8_t bar_fg;
} vga_theme_t;

static inline uint8_t vga_attr(uint8_t fg, uint8_t bg) {
    return (uint8_t)((bg << 4) | (fg & 0x0F));
}

void vga_init(void);
void vga_clear(void);
void vga_set_color(uint8_t fg, uint8_t bg);
void vga_reset_color(void);
void vga_set_theme(const char *name);
const vga_theme_t *vga_get_theme(void);
void vga_set_cursor(int row, int col);
void vga_get_cursor(int *row, int *col);
void vga_put_cell(int row, int col, char c, uint8_t attr);
void vga_putc(char c);
void vga_puts(const char *s);
void vga_puts_color(const char *s, uint8_t fg);
void vga_print_dec(uint32_t val);
void vga_print_signed(int32_t val);
void vga_print_hex(uint32_t val, int digits);
void vga_print_ip(uint32_t ip);
void vga_print_mac(const uint8_t mac[6]);
void vga_backspace(void);
void vga_update_statusbar(const char *left, const char *right);
void vga_enable_cursor(bool enable);
void vga_set_statusbar_enabled(bool enabled);
void vga_set_gfx_mirror(bool enabled);
void vga_flush_gfx(void);

#endif
