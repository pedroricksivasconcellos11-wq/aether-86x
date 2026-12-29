/*
 * Aether-x86 OS v3.13 - External Calculator Application (CALC.AEX)
 * Compiled COMPLETELY OUTSIDE kernel.bin (linked at 0x10000000 via aex.ld).
 * Loaded dynamically from FAT32 /APPS/CALC.AEX or BIOS pendrive APKG bundle.
 */
#include "aex_abi.h"
#include "keyboard.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))
#define CALC_ONE 10000
#define CALC_MAX 999999999999LL

static const aex_api_t *g_api = NULL;
static char      g_calc_disp[24];
static char      g_calc_expr[32];
static int64_t   g_calc_acc = 0;
static int64_t   g_calc_mem = 0;
static char      g_calc_op  = 0;
static bool      g_calc_new = true;

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr);

__attribute__((section(".aex_hdr"), used))
const aex_hdr_t g_aex_hdr = {
    .magic       = AEX_MAGIC,
    .abi_ver     = AEX_ABI_VER,
    .flags       = 0,
    .load_vaddr  = AEX_LOAD_VADDR,
    .entry_vaddr = (uint32_t)(uintptr_t)aex_main,
    .file_size   = 0,
    .bss_size    = AEX_BSS_PAD,
    .win_w       = 296,
    .win_h       = 358,
    .title       = "Calculadora",
    .reserved    = { 0, 0 },
};

static uint64_t calc_udiv(uint64_t n, uint64_t d, uint64_t *rem) {
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1ULL);
        if (r >= d) { r -= d; q |= 1ULL << i; }
    }
    if (rem) *rem = r;
    return q;
}

static int64_t calc_sdiv(int64_t a, int64_t b) {
    bool neg = (a < 0) != (b < 0);
    uint64_t q = calc_udiv((uint64_t)(a < 0 ? -a : a), (uint64_t)(b < 0 ? -b : b), NULL);
    return neg ? -(int64_t)q : (int64_t)q;
}

static int64_t calc_parse(const char *s) {
    bool neg = *s == '-';
    if (neg) s++;
    int64_t v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    v *= CALC_ONE;
    if (*s == '.') {
        int64_t f = CALC_ONE / 10;
        for (s++; *s >= '0' && *s <= '9' && f; s++, f = calc_sdiv(f, 10)) v += (*s - '0') * f;
    }
    return neg ? -v : v;
}

static void calc_show(int64_t v) {
    if (v > CALC_MAX || v < -CALC_MAX) {
        g_api->k_strcpy(g_calc_disp, "Erro");
        g_calc_op = 0;
        g_calc_new = true;
        return;
    }
    char *o = g_calc_disp;
    if (v < 0) { *o++ = '-'; v = -v; }
    uint64_t frac = 0;
    uint64_t ip = calc_udiv((uint64_t)v, CALC_ONE, &frac);
    g_api->k_utoa((uint32_t)ip, o, 10);
    o += g_api->k_strlen(o);
    if (frac) {
        *o++ = '.';
        for (uint32_t d = 1000, f = (uint32_t)frac; f; f %= d, d /= 10) {
            *o++ = (char)('0' + f / d);
        }
        *o = 0;
    }
}

static int64_t calc_mul(int64_t a, int64_t b) {
    int64_t p;
    if (__builtin_mul_overflow(a, b, &p)) return CALC_MAX + 1;
    return calc_sdiv(p, CALC_ONE);
}

static void calc_press_label(const char *lbl) {
    if (g_api->k_strcmp(g_calc_disp, "Erro") == 0) {
        g_api->k_strcpy(g_calc_disp, "0");
        g_calc_new = true;
    }
    int64_t cur = calc_parse(g_calc_disp);
    int len = (int)g_api->k_strlen(g_calc_disp);
    char ch = lbl[0];

    if (ch >= '0' && ch <= '9') {
        if (g_calc_new || g_api->k_strcmp(g_calc_disp, "0") == 0) {
            g_calc_disp[0] = ch; g_calc_disp[1] = 0;
        } else if (len < 13) {
            g_calc_disp[len] = ch; g_calc_disp[len + 1] = 0;
        }
        g_calc_new = false;
        return;
    }
    if (ch == '.') {
        if (g_calc_new) { g_api->k_strcpy(g_calc_disp, "0."); g_calc_new = false; return; }
        for (int i = 0; i < len; i++) if (g_calc_disp[i] == '.') return;
        if (len < 13) { g_calc_disp[len] = '.'; g_calc_disp[len + 1] = 0; }
        return;
    }
    if (g_api->k_strcmp(lbl, "MC") == 0) { g_calc_mem = 0; return; }
    if (g_api->k_strcmp(lbl, "MR") == 0) { calc_show(g_calc_mem); g_calc_new = true; return; }
    if (g_api->k_strcmp(lbl, "M+") == 0) { g_calc_mem += cur; g_calc_new = true; return; }
    if (g_api->k_strcmp(lbl, "C") == 0) {
        g_api->k_strcpy(g_calc_disp, "0");
        g_calc_expr[0] = 0; g_calc_acc = 0; g_calc_op = 0; g_calc_new = true;
        return;
    }
    if (g_api->k_strcmp(lbl, "<-") == 0) {
        if (!g_calc_new) {
            if (len > 1) g_calc_disp[len - 1] = 0;
            else g_api->k_strcpy(g_calc_disp, "0");
        }
        return;
    }
    if (g_api->k_strcmp(lbl, "+/-") == 0) { calc_show(-cur); return; }
    if (g_api->k_strcmp(lbl, "x2") == 0) { calc_show(calc_mul(cur, cur)); g_calc_new = true; return; }
    if (g_api->k_strcmp(lbl, "v") == 0) {
        if (cur < 0) { g_api->k_strcpy(g_calc_disp, "Erro"); g_calc_new = true; return; }
        uint64_t n = (uint64_t)cur * CALC_ONE, r = 0;
        for (uint64_t bit = 1ULL << 62; bit; bit >>= 2) {
            if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; }
            else r >>= 1;
        }
        calc_show((int64_t)r);
        g_calc_new = true;
        return;
    }
    if (ch == '%') {
        calc_show(calc_sdiv(g_calc_op ? calc_mul(g_calc_acc, cur) : cur, 100));
        return;
    }
    if (ch != '+' && ch != '-' && ch != '*' && ch != '/' && ch != '=') return;

    if (g_calc_op && !(g_calc_new && ch != '=')) {
        if (g_calc_op == '+') g_calc_acc += cur;
        else if (g_calc_op == '-') g_calc_acc -= cur;
        else if (g_calc_op == '*') g_calc_acc = calc_mul(g_calc_acc, cur);
        else if (cur == 0) {
            g_api->k_strcpy(g_calc_disp, "Erro"); g_calc_op = 0; g_calc_expr[0] = 0; g_calc_new = true;
            return;
        } else {
            g_calc_acc = calc_sdiv(g_calc_acc * CALC_ONE, cur);
        }
        calc_show(g_calc_acc);
        if (g_api->k_strcmp(g_calc_disp, "Erro") == 0) { g_calc_expr[0] = 0; return; }
    } else if (!g_calc_op) {
        g_calc_acc = cur;
    }
    g_calc_expr[0] = 0;
    g_calc_op = 0;
    if (ch != '=') {
        g_calc_op = ch;
        char keep[24];
        g_api->k_strcpy(keep, g_calc_disp);
        calc_show(g_calc_acc);
        g_api->k_strcpy(g_calc_expr, g_calc_disp);
        g_api->k_strcpy(g_calc_disp, keep);
        int el = (int)g_api->k_strlen(g_calc_expr);
        g_calc_expr[el] = ' '; g_calc_expr[el + 1] = ch; g_calc_expr[el + 2] = 0;
    }
    g_calc_new = true;
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_fill_grad_v_alpha(x + 1, y + 1, w - 2, h / 2, RGB(255, 255, 255), bg, 65);
    g_api->gfx_rect(x, y, w, h, RGB(130, 148, 168));
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text(x + (w - tw) / 2, y + (h - 16) / 2, lbl, fg);
}

static const char *const g_calc_keys[25] = {
    "MC", "MR", "M+", ".", "C",
    "7",  "8",  "9",  "/",  "<-",
    "4",  "5",  "6",  "*",  "%",
    "1",  "2",  "3",  "-",  "x2",
    "+/-","0",  "v",  "+",  "="
};

static void calc_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(226, 232, 240));
    g_api->gfx_fill_rect(cx + 10, cy + 8, cw - 20, 54, RGB(240, 253, 244));
    g_api->gfx_rect(cx + 10, cy + 8, cw - 20, 54, RGB(100, 116, 139));
    g_api->gfx_draw_text(cx + 16, cy + 12, g_calc_mem ? "M .AEX" : "EXT .AEX", RGB(22, 163, 74));

    if (g_calc_expr[0]) {
        int ew = (int)g_api->k_strlen(g_calc_expr) * 8;
        int ex = cx + cw - 18 - ew;
        if (ex < cx + 88) ex = cx + 88;
        g_api->gfx_draw_text(ex, cy + 12, g_calc_expr, RGB(100, 116, 139));
    }
    int tw = (int)g_api->k_strlen(g_calc_disp) * 8;
    g_api->gfx_draw_text_bold(cx + cw - 18 - tw, cy + 36, g_calc_disp, RGB(15, 23, 42));

    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 5; c++) {
            int bx = cx + 10 + c * 54;
            int by = cy + 70 + r * 50;
            const char *lbl = g_calc_keys[r * 5 + c];
            uint32_t bg = RGB(248, 250, 252);
            if (r == 0) bg = (c >= 3) ? RGB(254, 226, 226) : RGB(224, 231, 255);
            else if (c == 3) bg = RGB(219, 234, 254);
            else if (c == 4 && r == 4) bg = RGB(187, 247, 208);
            else if (c == 4) bg = RGB(241, 245, 249);
            draw_btn(bx, by, 50, 44, lbl, bg, RGB(15, 23, 42));
        }
    }
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    if (op == AEX_OP_INIT) {
        g_api->k_strcpy(g_calc_disp, "0");
        g_calc_expr[0] = 0;
        g_calc_acc = 0;
        g_calc_mem = 0;
        g_calc_op  = 0;
        g_calc_new = true;
        return 0;
    }
    if (op == AEX_OP_DRAW) {
        calc_draw(a, b, c, d);
        return 1;
    }
    if (op == AEX_OP_MOUSE) {
        const aex_mouse_t *ms = (const aex_mouse_t *)ptr;
        if (!ms || !ms->left_pressed) return 0;
        for (int r = 0; r < 5; r++) {
            for (int col = 0; col < 5; col++) {
                int bx = a + 10 + col * 54, by = b + 70 + r * 50;
                if (ms->x >= bx && ms->x < bx + 50 && ms->y >= by && ms->y < by + 44) {
                    calc_press_label(g_calc_keys[r * 5 + col]);
                    return 1;
                }
            }
        }
        return 0;
    }
    if (op == AEX_OP_KEY) {
        uint8_t k = (uint8_t)a;
        if (k == ',') k = '.';
        if ((k >= '0' && k <= '9') || k == '.' || k == '+' || k == '-' ||
            k == '*' || k == '/' || k == '%') {
            char s[2] = { (char)k, 0 };
            calc_press_label(s);
            return 1;
        }
        if (k == 'c' || k == 'C' || k == KEY_ESC) { calc_press_label("C"); return 1; }
        if (k == '\b') { calc_press_label("<-"); return 1; }
        if (k == '\n' || k == '=') { calc_press_label("="); return 1; }
        return 0;
    }
    if (op == AEX_OP_LABEL && ptr) {
        calc_press_label((const char *)ptr);
        return 1;
    }
    return 0;
}
