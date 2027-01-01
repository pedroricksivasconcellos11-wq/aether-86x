/*
 * Aether-x86 OS v3.0 - True-Color VESA VBE Linear Framebuffer Graphics Driver
 * Supports 32bpp & 24bpp VBE LFB (Compaq Presario C700 GMA X3100 + QEMU).
 * Backbuffer placed at 0x00400000 (4 MB physical RAM) for zero-flicker rendering.
 */
#include "gfx.h"
#include "font8x16.h"
#include "font_alt.h"
#include "cpu.h"
#include "paging.h"
#include "kheap.h"
#include "string.h"

#define BOOT_VBE_INFO_ADDR 0x00000900U
#define BOOT_VBE_MAGIC     0x56424531U /* "VBE1" */
#define GFX_BACKBUF_ADDR   0x00400000U

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t width;
    uint16_t height;
    uint16_t pitch;
    uint8_t  bpp;
    uint8_t  r_pos;
    uint8_t  g_pos;
    uint8_t  b_pos;
    uint16_t mode;
    uint32_t fb_phys;
} boot_vbe_t;

static bool      g_active  = false;
static int       g_w       = 0;
static int       g_h       = 0;
static uint32_t  g_pitch   = 0;
static uint8_t   g_bpp     = 32;
static uint8_t   g_rpos    = 16;
static uint8_t   g_gpos    = 8;
static uint8_t   g_bpos    = 0;
static bool      g_std_xrgb = true;

static volatile uint8_t *g_fb           = NULL;
static uint32_t         *g_backbuf      = (uint32_t *)(uintptr_t)GFX_BACKBUF_ADDR;
static uint32_t         *g_backbuf_heap = NULL;
static uint32_t          g_backbuf_cap  = 0;
static uint32_t         *g_fb_shadow    = NULL;
static uint32_t          g_shadow_cap   = 0;
static bool              g_shadow_valid = false;
static int               g_cur_x = -100, g_cur_y = -100;
static cursor_style_t    g_cur_style    = CURSOR_ARROW;
static bool              g_cur_drawn    = false;
static bool              g_cur_hidden   = false;

static int g_clip_x0 = 0, g_clip_y0 = 0, g_clip_x1 = 0, g_clip_y1 = 0;

/* 12x19 Crisp Arrow Cursor Mask: '.'=bg, '#'=black border, 'W'=white fill */
static const char *const g_arrow_bmp[19] = {
    "#........... ",
    "##.......... ",
    "#W#......... ",
    "#WW#........ ",
    "#WWW#....... ",
    "#WWWW#...... ",
    "#WWWWW#..... ",
    "#WWWWWW#.... ",
    "#WWWWWWW#... ",
    "#WWWWWWWW#.. ",
    "#WWWWWWWWW#. ",
    "#WWWWWWWWWW# ",
    "#WWWWWW##### ",
    "#WWW#WW#.... ",
    "#WW#.#WW#... ",
    "#W#..#WW#... ",
    "##....#WW#.. ",
    "......#WW#.. ",
    ".......##... "
};

/* 14x19 Hand Link Cursor */
static const char *const g_hand_bmp[19] = {
    "....##........",
    "...#WW#.......",
    "...#WW#.......",
    "...#WW#.......",
    "...#WW###.....",
    "...#WW#WW###..",
    ".###WW#WW#WW#.",
    "#WW#WW#WW#WW#.",
    "#WWW#########.",
    ".#WWWWWWWWWW#.",
    ".#WWWWWWWWWW#.",
    "..#WWWWWWWWW#.",
    "..#WWWWWWWW#..",
    "...#WWWWWWW#..",
    "...#WWWWWW#...",
    "....#WWWWW#...",
    "....#######...",
    "..............",
    ".............."
};

static inline uint32_t blend_rgb(uint32_t dst, uint32_t src, uint8_t alpha) {
    if (alpha == 255U) return src;
    if (alpha == 0U)   return dst;
    uint32_t inv = 255U - alpha;
    uint32_t rb = (((src & 0x00FF00FFU) * alpha + (dst & 0x00FF00FFU) * inv) >> 8) & 0x00FF00FFU;
    uint32_t g  = (((src & 0x0000FF00U) * alpha + (dst & 0x0000FF00U) * inv) >> 8) & 0x0000FF00U;
    return rb | g;
}

static inline uint32_t pack_hw_pixel(uint32_t rgb) {
    if (g_std_xrgb) return rgb;
    uint32_t r = (rgb >> 16) & 0xFFU;
    uint32_t g = (rgb >> 8)  & 0xFFU;
    uint32_t b = rgb & 0xFFU;
    return (r << g_rpos) | (g << g_gpos) | (b << g_bpos);
}

static volatile uintptr_t g_vbe_info_addr = BOOT_VBE_INFO_ADDR;

bool gfx_init(void) {
    volatile const uint8_t *raw = (volatile const uint8_t *)g_vbe_info_addr;
    boot_vbe_t vbe;
    uint8_t *dst = (uint8_t *)&vbe;
    for (uint32_t i = 0; i < (uint32_t)sizeof(vbe); i++) dst[i] = raw[i];

    if (vbe.magic != BOOT_VBE_MAGIC) return false;
    if (vbe.width < 640 || vbe.height < 480 || vbe.fb_phys < 0x01000000U) return false;
    if (vbe.bpp != 32 && vbe.bpp != 24) return false;
    if (cpu_get_info()->ram_usable_kb < 16384U) return false;
    uint32_t backbuf_bytes = (uint32_t)vbe.width * (uint32_t)vbe.height * 4U;
    if (backbuf_bytes == 0U || backbuf_bytes > 10U * 1024U * 1024U) return false;

    /* Fixed 0x00400000..0x0087FFFF safely holds modes up to 1280x900 (4.5 MB);
     * larger panels (1366x768, 1600x900, 1920x1080) use high-RAM kernel heap. */
    if (backbuf_bytes <= 4608000U) {
        g_backbuf = (uint32_t *)(uintptr_t)GFX_BACKBUF_ADDR;
    } else {
        if (!g_backbuf_heap || g_backbuf_cap < backbuf_bytes) {
            if (g_backbuf_heap) kfree(g_backbuf_heap);
            g_backbuf_heap = (uint32_t *)kmalloc((size_t)backbuf_bytes);
            g_backbuf_cap  = g_backbuf_heap ? backbuf_bytes : 0U;
        }
        if (!g_backbuf_heap) return false;
        g_backbuf = g_backbuf_heap;
    }

    g_w        = (int)vbe.width;
    g_h        = (int)vbe.height;
    g_pitch    = vbe.pitch ? (uint32_t)vbe.pitch : (uint32_t)(g_w * (vbe.bpp / 8));
    g_bpp      = vbe.bpp;
    g_rpos     = vbe.r_pos;
    g_gpos     = vbe.g_pos;
    g_bpos     = vbe.b_pos;
    g_std_xrgb = (g_rpos == 16 && g_gpos == 8 && g_bpos == 0);
    uint32_t fb_bytes = g_pitch * (uint32_t)g_h;
    if (fb_bytes == 0U || (uint64_t)vbe.fb_phys + (uint64_t)fb_bytes > 0xFFFFFFFFULL) return false;
    if (paging_is_enabled()) {
        uint32_t fb_flags = PAGE_PRESENT | PAGE_RW | (paging_has_pat_wc() ? PAGE_PAT : PAGE_PWT);
        if (!paging_map_range(vbe.fb_phys, vbe.fb_phys, fb_bytes, fb_flags)) {
            return false;
        }
    }
    g_fb       = (volatile uint8_t *)(uintptr_t)vbe.fb_phys;
    g_active   = true;

    if ((!g_fb_shadow || g_shadow_cap < backbuf_bytes) && cpu_get_info()->ram_usable_kb >= 65536U) {
        if (g_fb_shadow) kfree(g_fb_shadow);
        g_fb_shadow  = (uint32_t *)kmalloc((size_t)backbuf_bytes);
        g_shadow_cap = g_fb_shadow ? backbuf_bytes : 0U;
    }
    g_shadow_valid = false;
    g_cur_drawn    = false;
    g_cur_style    = CURSOR_ARROW;

    gfx_reset_clip();
    memset(g_backbuf, 0, (size_t)backbuf_bytes);
    return true;
}

bool gfx_is_active(void) { return g_active; }
int gfx_width(void)      { return g_w; }
int gfx_height(void)     { return g_h; }
uint8_t gfx_bpp(void)    { return g_bpp; }
uint32_t *gfx_backbuffer(void) { return g_backbuf; }

void gfx_blit_rgba32_2x(int dx, int dy, const uint8_t *rgba, int w, int h) {
    if (!g_active || !rgba || w <= 0 || h <= 0) return;
    int sx0 = 0;
    if (dx < g_clip_x0) sx0 = (g_clip_x0 - dx + 1) / 2;
    int sx1 = w;
    if (dx + sx1 * 2 > g_clip_x1) sx1 = (g_clip_x1 - dx) / 2;
    if (sx0 >= sx1) return;

    bool full_ok = ((uintptr_t)rgba & 3U) == 0;
    for (int y = 0; y < h; y++) {
        int y0 = dy + y * 2;
        int y1 = y0 + 1;
        bool ok0 = (y0 >= g_clip_y0 && y0 < g_clip_y1);
        bool ok1 = (y1 >= g_clip_y0 && y1 < g_clip_y1);
        if (!ok0 && !ok1) continue;
        const uint8_t *row = rgba + (size_t)y * (size_t)w * 4U;
        uint32_t *d0 = ok0 ? (g_backbuf + (uint32_t)y0 * (uint32_t)g_w + dx + sx0 * 2) : NULL;
        uint32_t *d1 = ok1 ? (g_backbuf + (uint32_t)y1 * (uint32_t)g_w + dx + sx0 * 2) : NULL;
        if (full_ok) {
            const uint32_t *s32 = (const uint32_t *)row;
            for (int x = sx0; x < sx1; x++) {
                uint32_t v = s32[x];
                uint32_t px = ((v & 0xFFU) << 16) | (v & 0xFF00U) | ((v >> 16) & 0xFFU);
                if (d0) { d0[0] = px; d0[1] = px; d0 += 2; }
                if (d1) { d1[0] = px; d1[1] = px; d1 += 2; }
            }
        } else {
            for (int x = sx0; x < sx1; x++) {
                const uint8_t *p = row + x * 4;
                uint32_t px = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
                if (d0) { d0[0] = px; d0[1] = px; d0 += 2; }
                if (d1) { d1[0] = px; d1[1] = px; d1 += 2; }
            }
        }
    }
}

void gfx_set_clip(int x, int y, int w, int h) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w;
    int y1 = y + h;
    if (x1 > g_w) x1 = g_w;
    if (y1 > g_h) y1 = g_h;
    g_clip_x0 = x0; g_clip_y0 = y0;
    g_clip_x1 = x1; g_clip_y1 = y1;
}

void gfx_reset_clip(void) {
    g_clip_x0 = 0; g_clip_y0 = 0;
    g_clip_x1 = g_w; g_clip_y1 = g_h;
}

void gfx_putpixel(int x, int y, uint32_t rgb) {
    if (!g_active) return;
    if (x < g_clip_x0 || x >= g_clip_x1 || y < g_clip_y0 || y >= g_clip_y1) return;
    g_backbuf[(uint32_t)y * (uint32_t)g_w + (uint32_t)x] = rgb;
}

void gfx_putpixel_alpha(int x, int y, uint32_t rgb, uint8_t alpha) {
    if (!g_active) return;
    if (x < g_clip_x0 || x >= g_clip_x1 || y < g_clip_y0 || y >= g_clip_y1) return;
    uint32_t idx = (uint32_t)y * (uint32_t)g_w + (uint32_t)x;
    g_backbuf[idx] = blend_rgb(g_backbuf[idx], rgb, alpha);
}

void gfx_fill_rect(int x, int y, int w, int h, uint32_t rgb) {
    if (!g_active || w <= 0 || h <= 0) return;
    int x0 = x < g_clip_x0 ? g_clip_x0 : x;
    int y0 = y < g_clip_y0 ? g_clip_y0 : y;
    int x1 = (x + w) > g_clip_x1 ? g_clip_x1 : (x + w);
    int y1 = (y + h) > g_clip_y1 ? g_clip_y1 : (y + h);
    if (x0 >= x1 || y0 >= y1) return;

    int cw = x1 - x0;
    for (int ry = y0; ry < y1; ry++) {
        uint32_t *row = g_backbuf + (uint32_t)ry * (uint32_t)g_w + x0;
        uint32_t cnt = (uint32_t)cw;
        asm volatile("rep stosl" : "+D"(row), "+c"(cnt) : "a"(rgb) : "memory");
    }
}

void gfx_fill_rect_alpha(int x, int y, int w, int h, uint32_t rgb, uint8_t alpha) {
    if (!g_active || w <= 0 || h <= 0 || alpha == 0U) return;
    if (alpha == 255U) { gfx_fill_rect(x, y, w, h, rgb); return; }
    int x0 = x < g_clip_x0 ? g_clip_x0 : x;
    int y0 = y < g_clip_y0 ? g_clip_y0 : y;
    int x1 = (x + w) > g_clip_x1 ? g_clip_x1 : (x + w);
    int y1 = (y + h) > g_clip_y1 ? g_clip_y1 : (y + h);
    if (x0 >= x1 || y0 >= y1) return;

    int cw = x1 - x0;
    for (int ry = y0; ry < y1; ry++) {
        uint32_t *row = g_backbuf + (uint32_t)ry * (uint32_t)g_w + x0;
        for (int i = 0; i < cw; i++) row[i] = blend_rgb(row[i], rgb, alpha);
    }
}

void gfx_rect(int x, int y, int w, int h, uint32_t rgb) {
    if (w <= 0 || h <= 0) return;
    gfx_fill_rect(x, y, w, 1, rgb);
    gfx_fill_rect(x, y + h - 1, w, 1, rgb);
    gfx_fill_rect(x, y, 1, h, rgb);
    gfx_fill_rect(x + w - 1, y, 1, h, rgb);
}

void gfx_fill_grad_v(int x, int y, int w, int h, uint32_t top_rgb, uint32_t bot_rgb) {
    if (!g_active || w <= 0 || h <= 0) return;
    int tr = (int)((top_rgb >> 16) & 0xFFU), tg = (int)((top_rgb >> 8) & 0xFFU), tb = (int)(top_rgb & 0xFFU);
    int br = (int)((bot_rgb >> 16) & 0xFFU), bg = (int)((bot_rgb >> 8) & 0xFFU), bb = (int)(bot_rgb & 0xFFU);
    int denom = h > 1 ? (h - 1) : 1;

    for (int i = 0; i < h; i++) {
        int r = tr + ((br - tr) * i) / denom;
        int g = tg + ((bg - tg) * i) / denom;
        int b = tb + ((bb - tb) * i) / denom;
        gfx_fill_rect(x, y + i, w, 1, RGB(r, g, b));
    }
}

void gfx_fill_grad_v_alpha(int x, int y, int w, int h, uint32_t top_rgb, uint32_t bot_rgb, uint8_t alpha) {
    if (!g_active || w <= 0 || h <= 0 || alpha == 0U) return;
    int tr = (int)((top_rgb >> 16) & 0xFFU), tg = (int)((top_rgb >> 8) & 0xFFU), tb = (int)(top_rgb & 0xFFU);
    int br = (int)((bot_rgb >> 16) & 0xFFU), bg = (int)((bot_rgb >> 8) & 0xFFU), bb = (int)(bot_rgb & 0xFFU);
    int denom = h > 1 ? (h - 1) : 1;

    for (int i = 0; i < h; i++) {
        int r = tr + ((br - tr) * i) / denom;
        int g = tg + ((bg - tg) * i) / denom;
        int b = tb + ((bb - tb) * i) / denom;
        gfx_fill_rect_alpha(x, y + i, w, 1, RGB(r, g, b), alpha);
    }
}

void gfx_fill_circle(int cx, int cy, int r, uint32_t rgb) {
    int rr = r * r;
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy <= rr) gfx_putpixel(cx + dx, cy + dy, rgb);
        }
    }
}

void gfx_fill_circle_alpha(int cx, int cy, int r, uint32_t rgb, uint8_t alpha) {
    int rr = r * r;
    for (int dy = -r; dy <= r; dy++) {
        for (int dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy <= rr) gfx_putpixel_alpha(cx + dx, cy + dy, rgb, alpha);
        }
    }
}

void gfx_fill_rounded_rect(int x, int y, int w, int h, int r, uint32_t rgb) {
    if (w <= 0 || h <= 0) return;
    if (r <= 1) { gfx_fill_rect(x, y, w, h, rgb); return; }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    gfx_fill_rect(x + r, y, w - 2 * r, h, rgb);
    gfx_fill_rect(x, y + r, r, h - 2 * r, rgb);
    gfx_fill_rect(x + w - r, y + r, r, h - 2 * r, rgb);
    int rr = r * r;
    for (int dy = 0; dy < r; dy++) {
        for (int dx = 0; dx < r; dx++) {
            int ox = r - 1 - dx;
            int oy = r - 1 - dy;
            if (ox * ox + oy * oy <= rr) {
                gfx_putpixel(x + dx, y + dy, rgb);
                gfx_putpixel(x + w - 1 - dx, y + dy, rgb);
                gfx_putpixel(x + dx, y + h - 1 - dy, rgb);
                gfx_putpixel(x + w - 1 - dx, y + h - 1 - dy, rgb);
            }
        }
    }
}

void gfx_fill_rounded_rect_alpha(int x, int y, int w, int h, int r, uint32_t rgb, uint8_t alpha) {
    if (w <= 0 || h <= 0 || alpha == 0U) return;
    if (r <= 1) { gfx_fill_rect_alpha(x, y, w, h, rgb, alpha); return; }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    gfx_fill_rect_alpha(x + r, y, w - 2 * r, h, rgb, alpha);
    gfx_fill_rect_alpha(x, y + r, r, h - 2 * r, rgb, alpha);
    gfx_fill_rect_alpha(x + w - r, y + r, r, h - 2 * r, rgb, alpha);
    int rr = r * r;
    for (int dy = 0; dy < r; dy++) {
        for (int dx = 0; dx < r; dx++) {
            int ox = r - 1 - dx;
            int oy = r - 1 - dy;
            if (ox * ox + oy * oy <= rr) {
                gfx_putpixel_alpha(x + dx, y + dy, rgb, alpha);
                gfx_putpixel_alpha(x + w - 1 - dx, y + dy, rgb, alpha);
                gfx_putpixel_alpha(x + dx, y + h - 1 - dy, rgb, alpha);
                gfx_putpixel_alpha(x + w - 1 - dx, y + h - 1 - dy, rgb, alpha);
            }
        }
    }
}

void gfx_line(int x0, int y0, int x1, int y1, uint32_t rgb) {
    int dx = x1 > x0 ? (x1 - x0) : (x0 - x1);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? (y1 - y0) : (y0 - y1));
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        gfx_putpixel(x0, y0, rgb);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void gfx_draw_shadow_box(int x, int y, int w, int h) {
    gfx_fill_rect_alpha(x + 4, y + 4, w, h, RGB(6, 12, 24), 100);
}

void gfx_draw_shadow_soft(int x, int y, int w, int h) {
    gfx_fill_rect_alpha(x + 2, y + 3, w + 4, h + 4, RGB(4, 10, 22), 55);
    gfx_fill_rect_alpha(x + 4, y + 5, w + 1, h + 1, RGB(4, 10, 22), 80);
}

void gfx_draw_aero_glass(int x, int y, int w, int h, uint32_t tint_rgb, uint8_t alpha, bool active) {
    if (w <= 2 || h <= 2) return;
    /* Base translucent glass tint */
    gfx_fill_rect_alpha(x, y, w, h, tint_rgb, alpha);
    /* Top specular glass sheen */
    int shine_h = h / 3;
    if (shine_h > 22) shine_h = 22;
    if (shine_h > 2) {
        gfx_fill_grad_v_alpha(x + 1, y + 1, w - 2, shine_h, RGB(255, 255, 255), RGB(220, 240, 255), active ? 78 : 42);
    }
    /* Crisp outer + inner glass highlight border */
    gfx_fill_rect_alpha(x + 1, y + 1, w - 2, 1, RGB(230, 245, 255), active ? 175 : 110);
    gfx_fill_rect_alpha(x + 1, y + 1, 1, h - 2, RGB(215, 238, 255), active ? 130 : 80);
    gfx_fill_rect_alpha(x + w - 2, y + 1, 1, h - 2, RGB(180, 215, 245), active ? 115 : 70);
    gfx_rect(x, y, w, h, active ? RGB(28, 78, 138) : RGB(84, 108, 136));
}

/* Active font style: 0=Moderna (AA Sans), 1=Mono Pro (AA), 2=Elegante (AA Serif), 3=Classica (IBM 8x16) */
static int g_font_style = 0;

static const char *const g_font_names[FONT_STYLE_COUNT] = {
    "Moderna",
    "Mono Pro",
    "Elegante",
    "Classica"
};

void gfx_set_font_style(int style) {
    if (style < 0) style = 0;
    if (style >= FONT_STYLE_COUNT) style = FONT_STYLE_COUNT - 1;
    g_font_style = style;
}

int gfx_get_font_style(void) {
    return g_font_style;
}

const char *gfx_font_style_name(int style) {
    if (style < 0 || style >= FONT_STYLE_COUNT) return g_font_names[0];
    return g_font_names[style];
}

static const uint8_t (*aa_table(void))[64] {
    if (g_font_style == 1) return g_font_mono;
    if (g_font_style == 2) return g_font_elegante;
    return g_font_moderna;
}

static const char g_latin1_base[] = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
static const char g_latin1_mark[] = "`'^~\"  ,`'^\"`'^\" ~`'^~\"  `'^\"'  `'^~\"  ,`'^\"`'^\" ~`'^~\"  `'^\"' \"";

/* Glifos Latin-1 acentuados para fonte bitmap 1-bit classica */
static const uint8_t *glyph_of(uint8_t c, uint8_t *tmp) {
    if (c >= 32 && c <= 126) return g_font8x16[c - 32];
    if (c < 0xC0) return g_font8x16['?' - 32];
    char bch = g_latin1_base[c - 0xC0];
    char a = g_latin1_mark[c - 0xC0];
    int top = 0, bot = 15;
    for (int r = 0; r < 16; r++) tmp[r] = g_font8x16[bch - 32][r];
    if (bch == 'i') for (int r = 0; r < 6; r++) tmp[r] = 0;
    while (top < 15 && !tmp[top]) top++;
    while (bot > 0 && !tmp[bot]) bot--;
    if (a == ',') {
        if (bot < 14) { tmp[bot + 1] = 0x18; tmp[bot + 2] = 0x30; }
    } else if (a != ' ') {
        uint8_t hi = 0x0C, lo = 0x18;
        if (a == '`') hi = 0x30;
        if (a == '^') { hi = 0x18; lo = 0x66; }
        if (a == '~') { hi = 0x76; lo = 0xDC; }
        if (a == '"') { hi = 0x66; lo = 0x66; }
        int ay = top >= 3 ? top - 3 : 0;
        tmp[ay] = hi; tmp[ay + 1] = lo;
    }
    return tmp;
}

/* Desempacota glifo AA 4-bit (16x8 nibbles) com suporte a acentos Latin-1 */
static void unpack_aa_glyph(uint8_t c, uint8_t cov[16][8]) {
    const uint8_t (*tbl)[64] = aa_table();
    uint8_t idx_ch = c;
    char mark = ' ';
    bool drop_i_dot = false;

    if (c >= 0xC0) {
        idx_ch = (uint8_t)g_latin1_base[c - 0xC0];
        mark   = g_latin1_mark[c - 0xC0];
        if (idx_ch == 'i' && mark != ' ') drop_i_dot = true;
    } else if (c < 32 || c > 126) {
        idx_ch = (uint8_t)'?';
    }

    const uint8_t *packed = tbl[idx_ch - 32];
    for (int r = 0; r < 16; r++) {
        for (int col = 0; col < 4; col++) {
            uint8_t byte = packed[r * 4 + col];
            cov[r][col * 2]     = (uint8_t)(byte >> 4);
            cov[r][col * 2 + 1] = (uint8_t)(byte & 0x0FU);
        }
    }

    if (drop_i_dot) {
        for (int r = 0; r < 5; r++) {
            for (int col = 0; col < 8; col++) cov[r][col] = 0;
        }
    }

    if (mark != ' ') {
        int top = 0, bot = 15;
        while (top < 15) {
            bool any = false;
            for (int col = 0; col < 8; col++) if (cov[top][col] > 3) { any = true; break; }
            if (any) break;
            top++;
        }
        while (bot > 0) {
            bool any = false;
            for (int col = 0; col < 8; col++) if (cov[bot][col] > 3) { any = true; break; }
            if (any) break;
            bot--;
        }
        if (mark == ',') {
            if (bot < 13) {
                cov[bot + 1][3] = 10; cov[bot + 1][4] = 12;
                cov[bot + 2][2] = 7;  cov[bot + 2][3] = 13; cov[bot + 2][4] = 6;
            }
        } else {
            int ay = top >= 3 ? top - 3 : 0;
            if (mark == '\'') {
                cov[ay][4] = 9;  cov[ay][5] = 14;
                cov[ay + 1][3] = 11; cov[ay + 1][4] = 12;
            } else if (mark == '`') {
                cov[ay][2] = 14; cov[ay][3] = 9;
                cov[ay + 1][3] = 12; cov[ay + 1][4] = 11;
            } else if (mark == '^') {
                cov[ay][3] = 12; cov[ay][4] = 12;
                cov[ay + 1][2] = 12; cov[ay + 1][3] = 5; cov[ay + 1][4] = 5; cov[ay + 1][5] = 12;
            } else if (mark == '~') {
                cov[ay][2] = 12; cov[ay][3] = 11; cov[ay][4] = 6;
                cov[ay + 1][3] = 6;  cov[ay + 1][4] = 11; cov[ay + 1][5] = 12;
            } else if (mark == '"') {
                cov[ay + 1][2] = 14; cov[ay + 1][5] = 14;
                cov[ay][2] = 6; cov[ay][5] = 6;
            }
        }
    }
}

static void draw_char_alpha(int x, int y, char c, uint32_t fg, uint32_t bg, bool opaque, uint8_t weight_alpha) {
    if (!g_active) return;
    uint8_t uc = (uint8_t)c;

    if (g_font_style == 3) {
        uint8_t tmp[16];
        const uint8_t *glyph = glyph_of(uc, tmp);
        for (int row = 0; row < 16; row++) {
            int py = y + row;
            if (py < g_clip_y0 || py >= g_clip_y1) continue;
            uint8_t bits = glyph[row];
            uint32_t *line = g_backbuf + (uint32_t)py * (uint32_t)g_w;
            for (int col = 0; col < 8; col++) {
                int px = x + col;
                if (px < g_clip_x0 || px >= g_clip_x1) continue;
                if (bits & (0x80U >> col)) {
                    line[px] = (weight_alpha == 255U) ? fg : blend_rgb(line[px], fg, weight_alpha);
                } else if (opaque) {
                    line[px] = bg;
                }
            }
        }
        return;
    }

    uint8_t cov[16][8];
    unpack_aa_glyph(uc, cov);
    for (int row = 0; row < 16; row++) {
        int py = y + row;
        if (py < g_clip_y0 || py >= g_clip_y1) continue;
        uint32_t *line = g_backbuf + (uint32_t)py * (uint32_t)g_w;
        for (int col = 0; col < 8; col++) {
            int px = x + col;
            if (px < g_clip_x0 || px >= g_clip_x1) continue;
            uint8_t v = cov[row][col];
            if (opaque) {
                uint32_t a = (uint32_t)v * 17U;
                line[px] = blend_rgb(bg, fg, (uint8_t)a);
            } else if (v != 0U) {
                uint32_t a = (uint32_t)v * 17U;
                if (weight_alpha != 255U) a = (a * (uint32_t)weight_alpha) >> 8;
                if (a > 0U) line[px] = blend_rgb(line[px], fg, (uint8_t)a);
            }
        }
    }
}

void gfx_draw_char(int x, int y, char c, uint32_t fg, uint32_t bg, bool opaque) {
    draw_char_alpha(x, y, c, fg, bg, opaque, 255U);
}

void gfx_draw_text(int x, int y, const char *s, uint32_t fg) {
    if (!s) return;
    while (*s) {
        if (x >= g_clip_x1) break;
        draw_char_alpha(x, y, *s++, fg, 0, false, 255U);
        x += 8;
    }
}

void gfx_draw_text_shadow(int x, int y, const char *s, uint32_t fg, uint32_t shadow) {
    gfx_draw_text(x + 1, y + 1, s, shadow);
    gfx_draw_text(x, y, s, fg);
}

void gfx_draw_text_bg(int x, int y, const char *s, uint32_t fg, uint32_t bg) {
    if (!s) return;
    while (*s) {
        if (x >= g_clip_x1) break;
        draw_char_alpha(x, y, *s++, fg, bg, true, 255U);
        x += 8;
    }
}

void gfx_draw_text_bold(int x, int y, const char *s, uint32_t fg) {
    if (!s) return;
    if (g_font_style == 3) {
        gfx_draw_text(x, y, s, fg);
        gfx_draw_text(x + 1, y, s, fg);
        return;
    }
    /* Soft-weight synthetic bold for anti-aliased fonts so stems stay sharp */
    int cx = x;
    const char *p = s;
    while (*p) {
        if (cx >= g_clip_x1) break;
        draw_char_alpha(cx, y, *p, fg, 0, false, 255U);
        draw_char_alpha(cx + 1, y, *p, fg, 0, false, 130U);
        p++;
        cx += 8;
    }
}

void gfx_draw_text_scale(int x, int y, const char *s, uint32_t fg, int scale) {
    if (!g_active || !s || scale <= 1) { gfx_draw_text(x, y, s, fg); return; }
    while (*s) {
        uint8_t uc = (uint8_t)*s++;
        if (g_font_style == 3) {
            uint8_t tmp[16];
            const uint8_t *glyph = glyph_of(uc, tmp);
            for (int row = 0; row < 16; row++) {
                uint8_t bits = glyph[row];
                for (int col = 0; col < 8; col++) {
                    if (bits & (0x80U >> col)) {
                        gfx_fill_rect(x + col * scale, y + row * scale, scale, scale, fg);
                    }
                }
            }
        } else {
            uint8_t cov[16][8];
            unpack_aa_glyph(uc, cov);
            for (int row = 0; row < 16; row++) {
                for (int col = 0; col < 8; col++) {
                    uint8_t v = cov[row][col];
                    if (v != 0U) {
                        gfx_fill_rect_alpha(x + col * scale, y + row * scale, scale, scale, fg, (uint8_t)((uint32_t)v * 17U));
                    }
                }
            }
        }
        x += 8 * scale;
    }
}

static void fb_put_hw(int x, int y, uint32_t rgb) {
    if (x < 0 || x >= g_w || y < 0 || y >= g_h) return;
    uint32_t c = pack_hw_pixel(rgb);
    if (g_bpp == 32) {
        volatile uint32_t *p = (volatile uint32_t *)(g_fb + (uint32_t)y * g_pitch + (uint32_t)x * 4U);
        *p = c;
    } else {
        volatile uint8_t *p = g_fb + (uint32_t)y * g_pitch + (uint32_t)x * 3U;
        p[0] = (uint8_t)(c & 0xFFU);
        p[1] = (uint8_t)((c >> 8) & 0xFFU);
        p[2] = (uint8_t)((c >> 16) & 0xFFU);
    }
}

static void blit_span_to_fb(int y, int x0, int cw, bool sync_shadow) {
    const uint32_t *src = g_backbuf + (uint32_t)y * (uint32_t)g_w + x0;
    if (sync_shadow && g_fb_shadow && g_shadow_valid) {
        uint32_t *shd = g_fb_shadow + (uint32_t)y * (uint32_t)g_w + x0;
        memcpy(shd, src, (size_t)cw * 4U);
    }
    if (g_bpp == 32 && g_std_xrgb) {
        volatile uint32_t *dst = (volatile uint32_t *)(g_fb + (uint32_t)y * g_pitch + (uint32_t)x0 * 4U);
        uint32_t cnt = (uint32_t)cw;
        const uint32_t *s = src;
        volatile uint32_t *d = dst;
        asm volatile("rep movsl" : "+D"(d), "+S"(s), "+c"(cnt) : : "memory");
    } else if (g_bpp == 32) {
        volatile uint32_t *dst = (volatile uint32_t *)(g_fb + (uint32_t)y * g_pitch + (uint32_t)x0 * 4U);
        for (int i = 0; i < cw; i++) dst[i] = pack_hw_pixel(src[i]);
    } else {
        volatile uint8_t *dst = g_fb + (uint32_t)y * g_pitch + (uint32_t)x0 * 3U;
        for (int i = 0; i < cw; i++) {
            uint32_t c = pack_hw_pixel(src[i]);
            dst[i * 3 + 0] = (uint8_t)(c & 0xFFU);
            dst[i * 3 + 1] = (uint8_t)((c >> 8) & 0xFFU);
            dst[i * 3 + 2] = (uint8_t)((c >> 16) & 0xFFU);
        }
    }
}

static void blit_rect_to_fb(int rx, int ry, int rw, int rh, bool sync_shadow) {
    int x0 = rx < 0 ? 0 : rx;
    int y0 = ry < 0 ? 0 : ry;
    int x1 = (rx + rw) > g_w ? g_w : (rx + rw);
    int y1 = (ry + rh) > g_h ? g_h : (ry + rh);
    if (x0 >= x1 || y0 >= y1) return;

    int cw = x1 - x0;
    for (int y = y0; y < y1; y++) {
        blit_span_to_fb(y, x0, cw, sync_shadow);
    }
}

static void blit_diff_rect_to_fb(int rx, int ry, int rw, int rh) {
    if (!g_fb_shadow) {
        blit_rect_to_fb(rx, ry, rw, rh, false);
        return;
    }
    if (!g_shadow_valid) {
        blit_rect_to_fb(0, 0, g_w, g_h, false);
        memcpy(g_fb_shadow, g_backbuf, (size_t)g_w * (size_t)g_h * 4U);
        g_shadow_valid = true;
        return;
    }
    int x0 = rx < 0 ? 0 : rx;
    int y0 = ry < 0 ? 0 : ry;
    int x1 = (rx + rw) > g_w ? g_w : (rx + rw);
    int y1 = (ry + rh) > g_h ? g_h : (ry + rh);
    if (x0 >= x1 || y0 >= y1) return;

    for (int y = y0; y < y1; y++) {
        const uint32_t *src = g_backbuf + (uint32_t)y * (uint32_t)g_w;
        uint32_t       *shd = g_fb_shadow + (uint32_t)y * (uint32_t)g_w;
        int x = x0;
        while (x < x1) {
            while (x < x1 && src[x] == shd[x]) x++;
            if (x >= x1) break;
            int span_start = x;
            int clean = 0;
            x++;
            while (x < x1) {
                if (src[x] != shd[x]) {
                    clean = 0;
                } else {
                    clean++;
                    if (clean >= 8) break;
                }
                x++;
            }
            int span_end = (clean >= 8) ? (x - clean + 1) : x;
            blit_span_to_fb(y, span_start, span_end - span_start, true);
        }
    }
}

static void draw_cursor_fb(int cx, int cy, cursor_style_t style) {
    if (style == CURSOR_IBEAM) {
        for (int dy = -7; dy <= 7; dy++) {
            fb_put_hw(cx, cy + dy, RGB(15, 23, 42));
            fb_put_hw(cx + 1, cy + dy, RGB(255, 255, 255));
        }
        for (int dx = -3; dx <= 3; dx++) {
            fb_put_hw(cx + dx, cy - 7, RGB(15, 23, 42));
            fb_put_hw(cx + dx, cy + 7, RGB(15, 23, 42));
        }
        return;
    }

    if (style == CURSOR_RESIZE_H) {
        for (int dx = -7; dx <= 7; dx++) {
            fb_put_hw(cx + dx, cy - 1, RGB(15, 23, 42));
            fb_put_hw(cx + dx, cy, RGB(255, 255, 255));
            fb_put_hw(cx + dx, cy + 1, RGB(15, 23, 42));
        }
        for (int k = 1; k <= 4; k++) {
            fb_put_hw(cx - 7 + k, cy - k, RGB(15, 23, 42));
            fb_put_hw(cx - 7 + k, cy + k, RGB(15, 23, 42));
            fb_put_hw(cx + 7 - k, cy - k, RGB(15, 23, 42));
            fb_put_hw(cx + 7 - k, cy + k, RGB(15, 23, 42));
        }
        return;
    }

    if (style == CURSOR_RESIZE_V) {
        for (int dy = -7; dy <= 7; dy++) {
            fb_put_hw(cx - 1, cy + dy, RGB(15, 23, 42));
            fb_put_hw(cx, cy + dy, RGB(255, 255, 255));
            fb_put_hw(cx + 1, cy + dy, RGB(15, 23, 42));
        }
        for (int k = 1; k <= 4; k++) {
            fb_put_hw(cx - k, cy - 7 + k, RGB(15, 23, 42));
            fb_put_hw(cx + k, cy - 7 + k, RGB(15, 23, 42));
            fb_put_hw(cx - k, cy + 7 - k, RGB(15, 23, 42));
            fb_put_hw(cx + k, cy + 7 - k, RGB(15, 23, 42));
        }
        return;
    }

    if (style == CURSOR_RESIZE_DIAG) {
        for (int d = -6; d <= 6; d++) {
            fb_put_hw(cx + d - 1, cy + d, RGB(15, 23, 42));
            fb_put_hw(cx + d, cy + d, RGB(255, 255, 255));
            fb_put_hw(cx + d + 1, cy + d, RGB(15, 23, 42));
        }
        for (int k = 0; k <= 4; k++) {
            fb_put_hw(cx - 6 + k, cy - 6, RGB(15, 23, 42));
            fb_put_hw(cx - 6, cy - 6 + k, RGB(15, 23, 42));
            fb_put_hw(cx + 6 - k, cy + 6, RGB(15, 23, 42));
            fb_put_hw(cx + 6, cy + 6 - k, RGB(15, 23, 42));
        }
        return;
    }

    if (style == CURSOR_HAND) {
        int hx = cx - 4;
        for (int r = 0; r < 19; r++) {
            const char *row = g_hand_bmp[r];
            for (int c = 0; c < 14; c++) {
                if (row[c] == '#') fb_put_hw(hx + c, cy + r, RGB(15, 23, 42));
                else if (row[c] == 'W') fb_put_hw(hx + c, cy + r, RGB(255, 255, 255));
            }
        }
        return;
    }

    for (int r = 0; r < 19; r++) {
        const char *row = g_arrow_bmp[r];
        for (int c = 0; c < 12; c++) {
            if (row[c] == '#') fb_put_hw(cx + c, cy + r, RGB(15, 23, 42));
            else if (row[c] == 'W') fb_put_hw(cx + c, cy + r, RGB(255, 255, 255));
        }
    }
}

static void erase_old_cursor(void) {
    if (!g_cur_drawn) return;
    blit_rect_to_fb(g_cur_x - 12, g_cur_y - 12, 36, 36, true);
    g_cur_drawn = false;
}

void gfx_set_cursor_hidden(bool hidden) {
    if (g_cur_hidden == hidden) return;
    g_cur_hidden = hidden;
    if (hidden && g_cur_drawn) {
        erase_old_cursor();
    }
}

bool gfx_is_cursor_hidden(void) {
    return g_cur_hidden;
}

void gfx_present_full(int cursor_x, int cursor_y, cursor_style_t style) {
    if (!g_active) return;
    erase_old_cursor();
    blit_diff_rect_to_fb(0, 0, g_w, g_h);
    if (!g_cur_hidden) {
        draw_cursor_fb(cursor_x, cursor_y, style);
        g_cur_x     = cursor_x;
        g_cur_y     = cursor_y;
        g_cur_style = style;
        g_cur_drawn = true;
    }
}

void gfx_present_rect(int x, int y, int w, int h, int cursor_x, int cursor_y, cursor_style_t style) {
    if (!g_active) return;
    erase_old_cursor();
    blit_diff_rect_to_fb(x, y, w, h);
    if (!g_cur_hidden) {
        draw_cursor_fb(cursor_x, cursor_y, style);
        g_cur_x     = cursor_x;
        g_cur_y     = cursor_y;
        g_cur_style = style;
        g_cur_drawn = true;
    }
}

void gfx_update_cursor_only(int old_x, int old_y, int new_x, int new_y, cursor_style_t style) {
    if (!g_active) return;
    if (g_cur_hidden) {
        if (g_cur_drawn) erase_old_cursor();
        return;
    }
    if (g_cur_drawn && g_cur_x == new_x && g_cur_y == new_y && g_cur_style == style) return;
    if (g_cur_drawn) {
        erase_old_cursor();
    } else {
        blit_rect_to_fb(old_x - 12, old_y - 12, 36, 36, true);
    }
    draw_cursor_fb(new_x, new_y, style);
    g_cur_x     = new_x;
    g_cur_y     = new_y;
    g_cur_style = style;
    g_cur_drawn = true;
}
