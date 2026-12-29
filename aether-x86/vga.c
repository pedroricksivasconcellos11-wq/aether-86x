/*
 * Aether-x86 OS v3.0 - VGA 80x25 Console Driver with VESA LFB Pixel Mirror
 */
#include "vga.h"
#include "gfx.h"
#include "io.h"
#include "string.h"

static const vga_theme_t g_themes[] = {
    { "emerald", VGA_BLACK, VGA_LIGHT_GREY, VGA_LIGHT_CYAN,  VGA_LIGHT_GREEN, VGA_YELLOW,      VGA_LIGHT_RED, VGA_GREEN,    VGA_BLACK },
    { "amber",   VGA_BLACK, VGA_YELLOW,     VGA_WHITE,       VGA_BROWN,       VGA_LIGHT_RED,   VGA_LIGHT_RED, VGA_BROWN,    VGA_BLACK },
    { "ocean",   VGA_BLUE,  VGA_WHITE,      VGA_LIGHT_CYAN,  VGA_YELLOW,      VGA_YELLOW,      VGA_LIGHT_RED, VGA_CYAN,     VGA_BLACK },
    { "matrix",  VGA_BLACK, VGA_GREEN,      VGA_LIGHT_GREEN, VGA_LIGHT_GREEN, VGA_YELLOW,      VGA_LIGHT_RED, VGA_BLACK,    VGA_LIGHT_GREEN },
    { "classic", VGA_BLACK, VGA_LIGHT_GREY, VGA_WHITE,       VGA_LIGHT_GREY,  VGA_YELLOW,      VGA_LIGHT_RED, VGA_LIGHT_GREY, VGA_BLACK },
    { "light",   VGA_WHITE, VGA_BLACK,      VGA_BLUE,        VGA_GREEN,       VGA_BROWN,       VGA_RED,       VGA_BLUE,     VGA_WHITE },
};
#define NUM_THEMES (int)(sizeof(g_themes) / sizeof(g_themes[0]))

static const uint32_t g_vga_rgb[16] = {
    RGB(10, 14, 22),    /* 0 BLACK */
    RGB(24, 64, 158),   /* 1 BLUE */
    RGB(22, 138, 72),   /* 2 GREEN */
    RGB(14, 132, 148),  /* 3 CYAN */
    RGB(185, 38, 38),   /* 4 RED */
    RGB(142, 46, 158),  /* 5 MAGENTA */
    RGB(180, 118, 28),  /* 6 BROWN */
    RGB(203, 213, 225), /* 7 LIGHT_GREY */
    RGB(71, 85, 105),   /* 8 DARK_GREY */
    RGB(59, 130, 246),  /* 9 LIGHT_BLUE */
    RGB(52, 211, 153),  /* 10 LIGHT_GREEN */
    RGB(56, 189, 248),  /* 11 LIGHT_CYAN */
    RGB(248, 113, 113), /* 12 LIGHT_RED */
    RGB(232, 121, 249), /* 13 LIGHT_MAGENTA */
    RGB(250, 204, 21),  /* 14 YELLOW */
    RGB(248, 250, 252), /* 15 WHITE */
};

static int g_cur_theme = 0;
static uint8_t g_attr = 0x07;
static int g_row = 1;
static int g_col = 0;
static bool g_bar_enabled = true;
static bool g_gfx_mirror  = true;
static bool g_cursor_on   = true;
static bool g_gfx_dirty   = false;
static uint16_t g_shadow[VGA_WIDTH * VGA_HEIGHT];

static void gfx_console_origin(int *ox, int *oy) {
    *ox = (gfx_width()  - VGA_WIDTH * 8)  / 2;
    *oy = (gfx_height() - VGA_HEIGHT * 16) / 2;
    if (*ox < 0) *ox = 0;
    if (*oy < 0) *oy = 0;
}

static void draw_gfx_cell(int row, int col) {
    if (!g_gfx_mirror || !gfx_is_active()) return;
    int ox, oy;
    gfx_console_origin(&ox, &oy);
    uint16_t val = g_shadow[row * VGA_WIDTH + col];
    char ch = (char)(val & 0xFFU);
    uint8_t attr = (uint8_t)(val >> 8);
    uint32_t fg = g_vga_rgb[attr & 0x0FU];
    uint32_t bg = g_vga_rgb[(attr >> 4) & 0x0FU];
    gfx_draw_char(ox + col * 8, oy + row * 16, ch, fg, bg, true);
    if (g_cursor_on && row == g_row && col == g_col) {
        gfx_fill_rect(ox + col * 8, oy + row * 16 + 13, 8, 2, fg);
    }
    g_gfx_dirty = true;
}

static void redraw_all_gfx(void) {
    if (!g_gfx_mirror || !gfx_is_active()) return;
    gfx_reset_clip();
    gfx_fill_rect(0, 0, gfx_width(), gfx_height(), RGB(11, 18, 32));
    int ox, oy;
    gfx_console_origin(&ox, &oy);
    gfx_rect(ox - 4, oy - 4, VGA_WIDTH * 8 + 8, VGA_HEIGHT * 16 + 8, RGB(56, 189, 248));
    for (int r = 0; r < VGA_HEIGHT; r++) {
        for (int c = 0; c < VGA_WIDTH; c++) {
            draw_gfx_cell(r, c);
        }
    }
    gfx_present_full(-20, -20, CURSOR_ARROW);
    g_gfx_dirty = false;
}

void vga_flush_gfx(void) {
    if (g_gfx_mirror && gfx_is_active() && g_gfx_dirty) {
        gfx_present_full(-20, -20, CURSOR_ARROW);
        g_gfx_dirty = false;
    }
}

void vga_set_gfx_mirror(bool enabled) {
    g_gfx_mirror = enabled;
    if (enabled && gfx_is_active()) {
        redraw_all_gfx();
    }
}

static void vga_sync_hw_cursor(void) {
    if (gfx_is_active()) return;
    uint16_t pos = (uint16_t)(g_row * VGA_WIDTH + g_col);
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)((pos >> 8) & 0xFF));
}

void vga_enable_cursor(bool enable) {
    g_cursor_on = enable;
    if (gfx_is_active()) return;
    if (enable) {
        outb(0x3D4, 0x0A);
        outb(0x3D5, (uint8_t)((inb(0x3D5) & 0xC0) | 13));
        outb(0x3D4, 0x0B);
        outb(0x3D5, (uint8_t)((inb(0x3D5) & 0xE0) | 15));
    } else {
        outb(0x3D4, 0x0A);
        outb(0x3D5, 0x20);
    }
}

void vga_set_statusbar_enabled(bool enabled) {
    g_bar_enabled = enabled;
}

const vga_theme_t *vga_get_theme(void) {
    return &g_themes[g_cur_theme];
}

void vga_set_color(uint8_t fg, uint8_t bg) {
    g_attr = vga_attr(fg, bg);
}

void vga_reset_color(void) {
    const vga_theme_t *t = &g_themes[g_cur_theme];
    g_attr = vga_attr(t->fg, t->bg);
}

void vga_set_theme(const char *name) {
    for (int i = 0; i < NUM_THEMES; i++) {
        if (k_strcasecmp(name, g_themes[i].name) == 0) {
            g_cur_theme = i;
            vga_reset_color();
            vga_clear();
            return;
        }
    }
}

void vga_put_cell(int row, int col, char c, uint8_t attr) {
    if (row < 0 || row >= VGA_HEIGHT || col < 0 || col >= VGA_WIDTH) return;
    uint16_t val = ((uint16_t)attr << 8) | (uint8_t)c;
    g_shadow[row * VGA_WIDTH + col] = val;
    if (!gfx_is_active()) {
        VGA_MEM[row * VGA_WIDTH + col] = val;
    } else {
        draw_gfx_cell(row, col);
    }
}

void vga_clear(void) {
    const vga_theme_t *t = &g_themes[g_cur_theme];
    uint8_t bg_attr = vga_attr(t->fg, t->bg);
    uint16_t blank = ((uint16_t)bg_attr << 8) | ' ';
    int start = g_bar_enabled ? 1 : 0;
    for (int r = start; r < VGA_HEIGHT; r++) {
        for (int c = 0; c < VGA_WIDTH; c++) {
            g_shadow[r * VGA_WIDTH + c] = blank;
            if (!gfx_is_active()) VGA_MEM[r * VGA_WIDTH + c] = blank;
        }
    }
    if (g_bar_enabled) {
        uint8_t battr = vga_attr(t->bar_fg, t->bar_bg);
        uint16_t bblank = ((uint16_t)battr << 8) | ' ';
        for (int c = 0; c < VGA_WIDTH; c++) {
            g_shadow[c] = bblank;
            if (!gfx_is_active()) VGA_MEM[c] = bblank;
        }
    }
    g_row = start;
    g_col = 0;
    g_attr = bg_attr;
    vga_sync_hw_cursor();
    if (g_gfx_mirror && gfx_is_active()) redraw_all_gfx();
}

void vga_init(void) {
    g_cur_theme = 0;
    g_bar_enabled = true;
    vga_reset_color();
    vga_enable_cursor(true);
    vga_clear();
}

void vga_set_cursor(int row, int col) {
    int old_r = g_row, old_c = g_col;
    if (row < 0) row = 0;
    if (row >= VGA_HEIGHT) row = VGA_HEIGHT - 1;
    if (col < 0) col = 0;
    if (col >= VGA_WIDTH) col = VGA_WIDTH - 1;
    g_row = row;
    g_col = col;
    vga_sync_hw_cursor();
    if (g_gfx_mirror && gfx_is_active()) {
        draw_gfx_cell(old_r, old_c);
        draw_gfx_cell(g_row, g_col);
    }
}

void vga_get_cursor(int *row, int *col) {
    if (row) *row = g_row;
    if (col) *col = g_col;
}

static void vga_scroll(void) {
    int top = g_bar_enabled ? 1 : 0;
    const vga_theme_t *t = &g_themes[g_cur_theme];
    uint16_t blank = ((uint16_t)vga_attr(t->fg, t->bg) << 8) | ' ';
    for (int r = top; r < VGA_HEIGHT - 1; r++) {
        for (int c = 0; c < VGA_WIDTH; c++) {
            uint16_t v = g_shadow[(r + 1) * VGA_WIDTH + c];
            g_shadow[r * VGA_WIDTH + c] = v;
            if (!gfx_is_active()) VGA_MEM[r * VGA_WIDTH + c] = v;
        }
    }
    for (int c = 0; c < VGA_WIDTH; c++) {
        g_shadow[(VGA_HEIGHT - 1) * VGA_WIDTH + c] = blank;
        if (!gfx_is_active()) VGA_MEM[(VGA_HEIGHT - 1) * VGA_WIDTH + c] = blank;
    }
    g_row = VGA_HEIGHT - 1;
    if (g_gfx_mirror && gfx_is_active()) {
        for (int r = top; r < VGA_HEIGHT; r++) {
            for (int c = 0; c < VGA_WIDTH; c++) draw_gfx_cell(r, c);
        }
    }
}

void vga_putc(char c) {
    int prev_r = g_row, prev_c = g_col;
    if (c == '\r') {
        g_col = 0;
        vga_sync_hw_cursor();
        draw_gfx_cell(prev_r, prev_c);
        draw_gfx_cell(g_row, g_col);
        return;
    }
    if (c == '\n') {
        g_col = 0;
        g_row++;
        if (g_row >= VGA_HEIGHT) vga_scroll();
        else {
            draw_gfx_cell(prev_r, prev_c);
            draw_gfx_cell(g_row, g_col);
        }
        vga_sync_hw_cursor();
        vga_flush_gfx();
        return;
    }
    if (c == '\t') {
        int spaces = 4 - (g_col % 4);
        while (spaces--) vga_putc(' ');
        return;
    }
    if (c == '\b') {
        vga_backspace();
        vga_flush_gfx();
        return;
    }
    uint16_t val = ((uint16_t)g_attr << 8) | (uint8_t)c;
    g_shadow[g_row * VGA_WIDTH + g_col] = val;
    if (!gfx_is_active()) VGA_MEM[g_row * VGA_WIDTH + g_col] = val;
    else draw_gfx_cell(g_row, g_col);

    g_col++;
    if (g_col >= VGA_WIDTH) {
        g_col = 0;
        g_row++;
        if (g_row >= VGA_HEIGHT) vga_scroll();
    }
    draw_gfx_cell(g_row, g_col);
    vga_sync_hw_cursor();
}

void vga_backspace(void) {
    int old_r = g_row, old_c = g_col;
    int top = g_bar_enabled ? 1 : 0;
    if (g_col > 0) {
        g_col--;
    } else if (g_row > top) {
        g_row--;
        g_col = VGA_WIDTH - 1;
    } else {
        return;
    }
    uint16_t blank = ((uint16_t)g_attr << 8) | ' ';
    g_shadow[g_row * VGA_WIDTH + g_col] = blank;
    if (!gfx_is_active()) VGA_MEM[g_row * VGA_WIDTH + g_col] = blank;
    draw_gfx_cell(old_r, old_c);
    draw_gfx_cell(g_row, g_col);
    vga_sync_hw_cursor();
}

void vga_puts(const char *s) {
    if (!s) return;
    while (*s) vga_putc(*s++);
    vga_flush_gfx();
}

void vga_puts_color(const char *s, uint8_t fg) {
    uint8_t old = g_attr;
    g_attr = vga_attr(fg, g_themes[g_cur_theme].bg);
    vga_puts(s);
    g_attr = old;
}

void vga_print_dec(uint32_t val) {
    char buf[16];
    k_utoa(val, buf, 10);
    vga_puts(buf);
}

void vga_print_signed(int32_t val) {
    char buf[16];
    k_itoa(val, buf);
    vga_puts(buf);
}

void vga_print_hex(uint32_t val, int digits) {
    const char *hex = "0123456789ABCDEF";
    for (int i = digits - 1; i >= 0; i--) {
        vga_putc(hex[(val >> (i * 4)) & 0xF]);
    }
    vga_flush_gfx();
}

void vga_print_ip(uint32_t ip) {
    char buf[20];
    k_format_ip(ip, buf);
    vga_puts(buf);
}

void vga_print_mac(const uint8_t mac[6]) {
    char buf[20];
    k_format_mac(mac, buf);
    vga_puts(buf);
}

void vga_update_statusbar(const char *left, const char *right) {
    if (!g_bar_enabled) return;
    const vga_theme_t *t = &g_themes[g_cur_theme];
    uint8_t battr = vga_attr(t->bar_fg, t->bar_bg);
    for (int c = 0; c < VGA_WIDTH; c++) {
        uint16_t b = ((uint16_t)battr << 8) | ' ';
        g_shadow[c] = b;
        if (!gfx_is_active()) VGA_MEM[c] = b;
    }
    if (left) {
        for (int c = 0; left[c] && c < VGA_WIDTH; c++) {
            uint16_t v = ((uint16_t)battr << 8) | (uint8_t)left[c];
            g_shadow[c] = v;
            if (!gfx_is_active()) VGA_MEM[c] = v;
        }
    }
    if (right) {
        int rlen = (int)k_strlen(right);
        int start = VGA_WIDTH - rlen - 1;
        if (start < 0) start = 0;
        for (int i = 0; right[i] && (start + i) < VGA_WIDTH; i++) {
            uint16_t v = ((uint16_t)battr << 8) | (uint8_t)right[i];
            g_shadow[start + i] = v;
            if (!gfx_is_active()) VGA_MEM[start + i] = v;
        }
    }
    if (g_gfx_mirror && gfx_is_active()) {
        for (int c = 0; c < VGA_WIDTH; c++) draw_gfx_cell(0, c);
        vga_flush_gfx();
    }
}
