/*
 * Aether-x86 OS v3.11 - Extended Games & Ported Programs Suite
 * 100% Pure 32-bit Freestanding C. Zero external dependencies.
 * Games:    Snake Pro, 2048, Breakout, Pong Classic.
 * Programs: Inspetor Hex, Calendario RTC, Fractais 32-bit, Benchmark CPU/RAM.
 */
#include "more_apps.h"
#include "gfx.h"
#include "hda.h"
#include "timer.h"
#include "keyboard.h"
#include "string.h"
#include "ata.h"
#include "ramfs.h"
#include "fat32.h"
#include "cpu.h"
#include "kheap.h"

#ifdef AEX_APP
#include "aex_sdk.h"
#endif

static uint32_t g_rng_state = 0xA37E5111U;

static uint32_t m_rand(void) {
    g_rng_state ^= timer_get_ticks() * 2654435761U;
    g_rng_state = g_rng_state * 1664525U + 1013904223U;
    return g_rng_state;
}

static void draw_btn(int x, int y, int w, int h, uint32_t bg, const char *label, uint32_t fg) {
    gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    gfx_rect(x, y, w, h, RGB(255, 255, 255));
    int tw = (int)k_strlen(label) * 8;
    gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, label, fg);
}

/* ========================================================================== */
/* 1. SNAKE PRO                                                               */
/* ========================================================================== */
#define SNK_COLS 20
#define SNK_ROWS 15
#define SNK_MAX  (SNK_COLS * SNK_ROWS)

static int8_t   g_snk_x[SNK_MAX], g_snk_y[SNK_MAX];
static int      g_snk_len = 4, g_snk_dir = 0, g_snk_ndir = 0; /* 0=R 1=D 2=L 3=U */
static int      g_snk_fx = 12, g_snk_fy = 7;
static int      g_snk_gx = -1, g_snk_gy = -1, g_snk_gtimer = 0;
static int      g_snk_score = 0, g_snk_best = 0;
static bool     g_snk_init = false, g_snk_over = false, g_snk_paused = false, g_snk_wrap = true;
static uint32_t g_snk_tick = 0;

static void snk_place_food(int *fx, int *fy) {
    for (int tries = 0; tries < 80; tries++) {
        int tx = (int)(m_rand() % SNK_COLS);
        int ty = (int)(m_rand() % SNK_ROWS);
        bool ok = true;
        for (int i = 0; i < g_snk_len; i++) {
            if (g_snk_x[i] == tx && g_snk_y[i] == ty) { ok = false; break; }
        }
        if (ok) { *fx = tx; *fy = ty; return; }
    }
    *fx = 0; *fy = 0;
}

static void snk_reset(void) {
    g_snk_init = true; g_snk_over = false; g_snk_paused = false;
    g_snk_len = 4; g_snk_dir = 0; g_snk_ndir = 0;
    g_snk_score = 0;
    g_snk_gx = -1; g_snk_gy = -1; g_snk_gtimer = 0;
    for (int i = 0; i < g_snk_len; i++) { g_snk_x[i] = (int8_t)(8 - i); g_snk_y[i] = 7; }
    snk_place_food(&g_snk_fx, &g_snk_fy);
    g_snk_tick = timer_get_ms();
}

static void snk_step(void) {
    g_snk_dir = g_snk_ndir;
    int nx = g_snk_x[0] + (g_snk_dir == 0 ? 1 : (g_snk_dir == 2 ? -1 : 0));
    int ny = g_snk_y[0] + (g_snk_dir == 1 ? 1 : (g_snk_dir == 3 ? -1 : 0));
    if (g_snk_wrap) {
        if (nx < 0) nx = SNK_COLS - 1;
        if (nx >= SNK_COLS) nx = 0;
        if (ny < 0) ny = SNK_ROWS - 1;
        if (ny >= SNK_ROWS) ny = 0;
    } else if (nx < 0 || nx >= SNK_COLS || ny < 0 || ny >= SNK_ROWS) {
        g_snk_over = true;
        hda_play_sfx(170, 130);
        return;
    }
    for (int i = 0; i < g_snk_len - 1; i++) {
        if (g_snk_x[i] == nx && g_snk_y[i] == ny) {
            g_snk_over = true;
            hda_play_sfx(170, 130);
            return;
        }
    }
    bool ate = (nx == g_snk_fx && ny == g_snk_fy);
    bool ate_gold = (g_snk_gx >= 0 && nx == g_snk_gx && ny == g_snk_gy);
    int new_len = g_snk_len + ((ate && g_snk_len < SNK_MAX) ? 1 : 0);
    for (int i = new_len - 1; i > 0; i--) {
        g_snk_x[i] = g_snk_x[i - 1];
        g_snk_y[i] = g_snk_y[i - 1];
    }
    g_snk_x[0] = (int8_t)nx;
    g_snk_y[0] = (int8_t)ny;
    g_snk_len = new_len;

    if (ate) {
        g_snk_score += 10;
        if (g_snk_score > g_snk_best) g_snk_best = g_snk_score;
        hda_play_sfx(740, 35);
        snk_place_food(&g_snk_fx, &g_snk_fy);
        if (g_snk_gx < 0 && (m_rand() % 4U) == 0U) {
            snk_place_food(&g_snk_gx, &g_snk_gy);
            g_snk_gtimer = 38;
        }
    }
    if (ate_gold) {
        g_snk_score += 35;
        if (g_snk_score > g_snk_best) g_snk_best = g_snk_score;
        g_snk_gx = -1; g_snk_gtimer = 0;
        hda_play_sfx(1046, 70);
    }
    if (g_snk_gx >= 0) {
        g_snk_gtimer--;
        if (g_snk_gtimer <= 0) g_snk_gx = -1;
    }
}

/* ========================================================================== */
/* 2. 2048 PUZZLE                                                             */
/* ========================================================================== */
static uint16_t g_2048[4][4];
static uint16_t g_2048_prev[4][4];
static int      g_2048_score = 0, g_2048_best = 0, g_2048_prev_score = 0;
static bool     g_2048_init = false, g_2048_over = false, g_2048_won = false, g_2048_can_undo = false;

static void t48_spawn(void) {
    int ex[16], ey[16], cnt = 0;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            if (g_2048[r][c] == 0) { ex[cnt] = c; ey[cnt] = r; cnt++; }
        }
    }
    if (cnt == 0) return;
    int pick = (int)(m_rand() % (uint32_t)cnt);
    g_2048[ey[pick]][ex[pick]] = ((m_rand() % 10U) == 0U) ? 4 : 2;
}

static bool t48_can_move(void) {
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            uint16_t v = g_2048[r][c];
            if (v == 0) return true;
            if (c < 3 && g_2048[r][c + 1] == v) return true;
            if (r < 3 && g_2048[r + 1][c] == v) return true;
        }
    }
    return false;
}

static void t48_reset(void) {
    memset(g_2048, 0, sizeof(g_2048));
    g_2048_score = 0; g_2048_over = false; g_2048_won = false;
    g_2048_init = true; g_2048_can_undo = false;
    t48_spawn();
    t48_spawn();
}

static bool t48_slide_line(uint16_t line[4], int *score_add) {
    uint16_t out[4] = { 0, 0, 0, 0 };
    int pos = 0;
    bool moved = false;
    uint16_t tmp[4] = { 0, 0, 0, 0 };
    int n = 0;
    for (int i = 0; i < 4; i++) if (line[i]) tmp[n++] = line[i];
    for (int i = 0; i < n; i++) {
        if (i + 1 < n && tmp[i] == tmp[i + 1]) {
            uint16_t m = (uint16_t)(tmp[i] * 2);
            out[pos++] = m;
            *score_add += (int)m;
            if (m == 2048) g_2048_won = true;
            i++;
        } else {
            out[pos++] = tmp[i];
        }
    }
    for (int i = 0; i < 4; i++) {
        if (out[i] != line[i]) moved = true;
        line[i] = out[i];
    }
    return moved;
}

static bool t48_move(int dir) { /* 0=L 1=R 2=U 3=D */
    if (!g_2048_init) t48_reset();
    if (g_2048_over) return false;
    uint16_t bak[4][4];
    memcpy(bak, g_2048, sizeof(bak));
    int bak_score = g_2048_score;
    int add = 0;
    bool moved = false;
    for (int i = 0; i < 4; i++) {
        uint16_t ln[4];
        for (int j = 0; j < 4; j++) {
            if (dir == 0) ln[j] = g_2048[i][j];
            else if (dir == 1) ln[j] = g_2048[i][3 - j];
            else if (dir == 2) ln[j] = g_2048[j][i];
            else ln[j] = g_2048[3 - j][i];
        }
        if (t48_slide_line(ln, &add)) moved = true;
        for (int j = 0; j < 4; j++) {
            if (dir == 0) g_2048[i][j] = ln[j];
            else if (dir == 1) g_2048[i][3 - j] = ln[j];
            else if (dir == 2) g_2048[j][i] = ln[j];
            else g_2048[3 - j][i] = ln[j];
        }
    }
    if (!moved) return false;
    memcpy(g_2048_prev, bak, sizeof(bak));
    g_2048_prev_score = bak_score;
    g_2048_can_undo = true;
    g_2048_score += add;
    if (g_2048_score > g_2048_best) g_2048_best = g_2048_score;
    t48_spawn();
    if (!t48_can_move()) { g_2048_over = true; hda_play_sfx(180, 120); }
    else hda_play_sfx(add > 0 ? 660 : 320, 22);
    return true;
}

static uint32_t t48_bg(uint16_t v) {
    switch (v) {
        case 0:    return RGB(51, 65, 85);
        case 2:    return RGB(241, 245, 249);
        case 4:    return RGB(226, 232, 200);
        case 8:    return RGB(251, 146, 60);
        case 16:   return RGB(249, 115, 22);
        case 32:   return RGB(239, 68, 68);
        case 64:   return RGB(220, 38, 38);
        case 128:  return RGB(250, 204, 21);
        case 256:  return RGB(234, 179, 8);
        case 512:  return RGB(56, 189, 248);
        case 1024: return RGB(37, 99, 235);
        default:   return RGB(168, 85, 247);
    }
}

/* ========================================================================== */
/* 3. BREAKOUT (Arkanoid)                                                     */
/* ========================================================================== */
#define BRK_ROWS 5
#define BRK_COLS 8
#define BRK_W    360
#define BRK_H    300

static uint8_t  g_brk_grid[BRK_ROWS][BRK_COLS];
static int      g_brk_px = 148, g_brk_bx = 180, g_brk_by = 220;
static int      g_brk_vx = 3, g_brk_vy = -4;
static int      g_brk_score = 0, g_brk_best = 0, g_brk_lives = 3, g_brk_level = 1;
static bool     g_brk_init = false, g_brk_over = false, g_brk_paused = false;
static uint32_t g_brk_tick = 0;

static void brk_load_level(void) {
    for (int r = 0; r < BRK_ROWS; r++) {
        for (int c = 0; c < BRK_COLS; c++) {
            g_brk_grid[r][c] = (uint8_t)((g_brk_level >= 2 && r == 0) ? 2 : 1);
        }
    }
    g_brk_px = 148;
    g_brk_bx = 180; g_brk_by = 224;
    g_brk_vx = 3; g_brk_vy = -4;
}

static void brk_reset(void) {
    g_brk_init = true; g_brk_over = false; g_brk_paused = false;
    g_brk_score = 0; g_brk_lives = 3; g_brk_level = 1;
    brk_load_level();
    g_brk_tick = timer_get_ms();
}

/* ========================================================================== */
/* 4. PONG CLASSIC (CPU AI / 2 Jogadores)                                     */
/* ========================================================================== */
static int      g_png_py = 100, g_png_ay = 100;
static int      g_png_bx = 180, g_png_by = 120, g_png_vx = 4, g_png_vy = 2;
static int      g_png_sp = 0, g_png_sa = 0;
static int      g_png_mode = 1; /* 0=Facil 1=Normal 2=Dificil 3=2P */
static bool     g_png_init = false, g_png_over = false;
static uint32_t g_png_tick = 0;

static void png_serve(int dir) {
    g_png_bx = 180; g_png_by = 120;
    g_png_vx = dir * 4;
    g_png_vy = ((m_rand() & 1U) ? 2 : -2);
}

static void png_reset(void) {
    g_png_init = true; g_png_over = false;
    g_png_py = 96; g_png_ay = 96;
    g_png_sp = 0; g_png_sa = 0;
    png_serve(1);
    g_png_tick = timer_get_ms();
}

/* ========================================================================== */
/* 5. INSPETOR HEX (MBR LBA0 / VBE / Kernel / RAMFS)                          */
/* ========================================================================== */
static int      g_hex_src = 0; /* 0=MBR LBA0, 1=VBE Info, 2=Kernel 64K, 3=RAMFS[0] */
static uint32_t g_hex_off = 0;
static uint8_t  g_hex_buf[512];
static bool     g_hex_loaded = false;
static char     g_hex_status[48];

static void hex_load(void) {
    memset(g_hex_buf, 0, sizeof(g_hex_buf));
    g_hex_loaded = true;
    g_hex_off = 0;
    if (g_hex_src == 0) {
        if (ata_drive_count() > 0 && ata_read_sectors(0, 0, 1, g_hex_buf)) {
            k_strcpy(g_hex_status, "MBR LBA 0 (512 bytes) - Disco 0");
        } else {
            k_strcpy(g_hex_status, "Sem disco ATA LBA 0 disponivel");
        }
    } else if (g_hex_src == 1) {
        memcpy(g_hex_buf, (const void *)(uintptr_t)0x00000900U, 256);
        k_strcpy(g_hex_status, "VBE Info Block @ 0x00000900");
    } else if (g_hex_src == 2) {
        memcpy(g_hex_buf, (const void *)(uintptr_t)0x00A00000U, 512);
        k_strcpy(g_hex_status, "Kernel Entry @ 0x00A00000");
    } else {
        const ramfs_file_t *rf = NULL;
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            const ramfs_file_t *f = ramfs_get(i);
            if (f && f->used) { rf = f; break; }
        }
        if (rf) {
            uint32_t n = rf->size > 512 ? 512 : rf->size;
            memcpy(g_hex_buf, rf->data, n);
            k_strcpy(g_hex_status, "RAMFS: ");
            k_strcat(g_hex_status, rf->name);
        } else {
            k_strcpy(g_hex_status, "RAMFS vazio");
        }
    }
}

/* ========================================================================== */
/* 6. CALENDARIO RTC                                                          */
/* ========================================================================== */
static int  g_cal_month = 0, g_cal_year = 0, g_cal_today_d = 1, g_cal_today_m = 1, g_cal_today_y = 2026;
static int  g_cal_sel = 1;
static bool g_cal_init = false;
static char g_cal_notes[32][24];

static bool cal_leap(int y) { return ((y % 4 == 0) && (y % 100 != 0)) || (y % 400 == 0); }

static int cal_days_in_month(int m, int y) {
    static const uint8_t DM[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
    if (m == 2 && cal_leap(y)) return 29;
    return (m >= 1 && m <= 12) ? (int)DM[m - 1] : 30;
}

/* Sakamoto weekday algorithm: 0=Dom..6=Sab */
static int cal_weekday(int y, int m, int d) {
    static const int T[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + T[m - 1] + d) % 7;
}

static void cal_init_now(void) {
    rtc_time_t rt;
    rtc_read(&rt);
    g_cal_today_d = rt.day ? rt.day : 1;
    g_cal_today_m = (rt.month >= 1 && rt.month <= 12) ? rt.month : 1;
    g_cal_today_y = (rt.year >= 2000 && rt.year <= 2099) ? rt.year : 2026;
    g_cal_month = g_cal_today_m;
    g_cal_year  = g_cal_today_y;
    g_cal_sel   = g_cal_today_d;
    memset(g_cal_notes, 0, sizeof(g_cal_notes));
    g_cal_init = true;
}

/* ========================================================================== */
/* 7. FRACTAIS 32-BIT (Mandelbrot & Julia Fixed-Point Q12)                    */
/* ========================================================================== */
#define FR_W 320
#define FR_H 200

static uint8_t *g_fr_iter = NULL; /* FR_H * FR_W allocated lazily on heap */
static bool     g_fr_dirty = true;
static bool     g_fr_julia = false;
static int      g_fr_pal   = 0; /* 0=Aurora 1=Fogo 2=Oceano 3=Mono */
static int32_t  g_fr_cx = -2048; /* Q12: -0.5 */
static int32_t  g_fr_cy = 0;
static int32_t  g_fr_scale = 26; /* step per px in Q12 (320*26=8320 => ~2.03 width) */

static void fr_reset_view(void) {
    g_fr_cx = g_fr_julia ? 0 : -2048;
    g_fr_cy = 0;
    g_fr_scale = g_fr_julia ? 34 : 34;
    g_fr_dirty = true;
}

static void fr_render(void) {
    if (!g_fr_iter) g_fr_iter = (uint8_t *)kmalloc(FR_W * FR_H);
    if (!g_fr_iter) { g_fr_dirty = false; return; }
    int max_it = 36;
    for (int py = 0; py < FR_H; py++) {
        int32_t y0 = g_fr_cy + (py - FR_H / 2) * g_fr_scale;
        for (int px = 0; px < FR_W; px++) {
            int32_t x0 = g_fr_cx + (px - FR_W / 2) * g_fr_scale;
            int32_t zx = g_fr_julia ? x0 : 0;
            int32_t zy = g_fr_julia ? y0 : 0;
            int32_t cx = g_fr_julia ? -2867 : x0; /* Julia c = -0.7 + 0.27015i */
            int32_t cy = g_fr_julia ? 1106  : y0;
            int it = 0;
            while (it < max_it) {
                int32_t zx2 = (zx * zx) >> 12;
                int32_t zy2 = (zy * zy) >> 12;
                if (zx2 + zy2 > 16384) break; /* 4.0 in Q12 */
                int32_t nxt = zx2 - zy2 + cx;
                zy = ((zx * zy) >> 11) + cy;
                zx = nxt;
                it++;
            }
            g_fr_iter[py * FR_W + px] = (uint8_t)it;
        }
    }
    g_fr_dirty = false;
}

static uint32_t fr_color(uint8_t it) {
    if (it >= 36) return RGB(8, 12, 24);
    int v = (int)it * 7;
    if (g_fr_pal == 0) return RGB((v * 2) & 255, 60 + (v * 3) % 190, 140 + (v % 115));
    if (g_fr_pal == 1) return RGB(v > 255 ? 255 : v, (v > 120 ? (v - 120) * 2 : 0) & 255, it * 2);
    if (g_fr_pal == 2) return RGB(it * 2, 70 + (v % 175), 140 + (v > 110 ? 110 : v));
    return RGB(v & 255, v & 255, v & 255);
}

/* ========================================================================== */
/* 8. BENCHMARK CPU / RAM / GFX                                               */
/* ========================================================================== */
static bool     g_bch_done = false;
static uint32_t g_bch_alu_ms = 0, g_bch_mem_ms = 0, g_bch_gfx_ms = 0;
static uint32_t g_bch_score = 0;
static uint8_t *g_bch_buf_a = NULL;
static uint8_t *g_bch_buf_b = NULL;

static void bch_run(void) {
    if (!g_bch_buf_a) g_bch_buf_a = (uint8_t *)kmalloc(32768);
    if (!g_bch_buf_b) g_bch_buf_b = (uint8_t *)kmalloc(32768);

    /* 1. ALU integer benchmark */
    uint32_t t0 = timer_get_ms();
    volatile uint32_t acc = 0x12345678U;
    for (uint32_t i = 0; i < 400000U; i++) {
        acc = (acc * 1664525U + 1013904223U) ^ (i >> 1);
    }
    uint32_t t1 = timer_get_ms();
    g_bch_alu_ms = (t1 - t0) ? (t1 - t0) : 1U;

    /* 2. Memory memcpy bandwidth (64 x 32 KB = 2 MB) */
    t0 = timer_get_ms();
    if (g_bch_buf_a && g_bch_buf_b) {
        for (int i = 0; i < 64; i++) memcpy(g_bch_buf_b, g_bch_buf_a, 32768);
    }
    t1 = timer_get_ms();
    g_bch_mem_ms = (t1 - t0) ? (t1 - t0) : 1U;

    /* 3. Pixel fillrate benchmark (32-bit writes to scratch buffer) */
    t0 = timer_get_ms();
    if (g_bch_buf_b) {
        volatile uint32_t *bb = (volatile uint32_t *)g_bch_buf_b;
        for (int pass = 0; pass < 64; pass++) {
            uint32_t c = RGB(pass * 3, 64, 180);
            for (uint32_t j = 0; j < 8192U; j++) bb[j] = c;
        }
    }
    t1 = timer_get_ms();
    g_bch_gfx_ms = (t1 - t0) ? (t1 - t0) : 1U;

    (void)acc;
    g_bch_score = 10000U / (g_bch_alu_ms + g_bch_mem_ms + g_bch_gfx_ms + 1U);
    if (g_bch_score < 10U) g_bch_score = 10U;
    g_bch_done = true;
}

/* ========================================================================== */
/* PUBLIC DISPATCHERS                                                         */
/* ========================================================================== */
void more_app_get_meta(win_app_t app, char *title, int *w, int *h) {
    switch (app) {
        case WIN_SNAKE:    k_strcpy(title, "Snake Pro"); *w = 344; *h = 356; break;
        case WIN_2048:     k_strcpy(title, "2048 Puzzle"); *w = 320; *h = 382; break;
        case WIN_BREAKOUT: k_strcpy(title, "Breakout Arcade"); *w = 384; *h = 346; break;
        case WIN_PONG:     k_strcpy(title, "Pong Classic"); *w = 384; *h = 312; break;
        case WIN_HEXVIEW:  k_strcpy(title, "Inspetor Hexadecimal"); *w = 560; *h = 352; break;
        case WIN_CALENDAR: k_strcpy(title, "Calendario RTC"); *w = 368; *h = 342; break;
        case WIN_FRACTAL:  k_strcpy(title, "Fractais 32-bit"); *w = 344; *h = 332; break;
        case WIN_BENCH:    k_strcpy(title, "Benchmark CPU / RAM"); *w = 408; *h = 286; break;
        default:           k_strcpy(title, "Programa"); *w = 320; *h = 220; break;
    }
}

bool more_app_tick(win_app_t app, uint32_t now_ms) {
    if (app == WIN_SNAKE) {
        if (!g_snk_init) snk_reset();
        if (g_snk_over || g_snk_paused) return false;
        uint32_t spd = g_snk_score >= 120 ? 95U : (g_snk_score >= 60 ? 120U : 150U);
        if (now_ms - g_snk_tick >= spd) {
            g_snk_tick = now_ms;
            snk_step();
            return true;
        }
    } else if (app == WIN_BREAKOUT) {
        if (!g_brk_init) brk_reset();
        if (g_brk_over || g_brk_paused) return false;
        if (now_ms - g_brk_tick >= 24U) {
            g_brk_tick = now_ms;
            g_brk_bx += g_brk_vx;
            g_brk_by += g_brk_vy;
            if (g_brk_bx <= 6 || g_brk_bx >= BRK_W - 6) { g_brk_vx = -g_brk_vx; hda_play_sfx(420, 12); }
            if (g_brk_by <= 6) { g_brk_vy = -g_brk_vy; hda_play_sfx(420, 12); }
            /* Paddle collision */
            if (g_brk_vy > 0 && g_brk_by >= 266 && g_brk_by <= 278 && g_brk_bx >= g_brk_px - 4 && g_brk_bx <= g_brk_px + 68) {
                g_brk_vy = -4;
                int hit = g_brk_bx - (g_brk_px + 32);
                g_brk_vx = hit / 9;
                if (g_brk_vx == 0) g_brk_vx = (hit >= 0 ? 1 : -1);
                if (g_brk_vx > 5) g_brk_vx = 5;
                if (g_brk_vx < -5) g_brk_vx = -5;
                hda_play_sfx(520, 16);
            }
            /* Brick collision */
            int left_cnt = 0;
            for (int r = 0; r < BRK_ROWS; r++) {
                for (int c = 0; c < BRK_COLS; c++) {
                    if (!g_brk_grid[r][c]) continue;
                    left_cnt++;
                    int bx = 12 + c * 42, by = 32 + r * 18;
                    if (g_brk_bx + 5 >= bx && g_brk_bx - 5 <= bx + 38 && g_brk_by + 5 >= by && g_brk_by - 5 <= by + 14) {
                        g_brk_grid[r][c]--;
                        g_brk_vy = -g_brk_vy;
                        g_brk_score += 20;
                        if (g_brk_score > g_brk_best) g_brk_best = g_brk_score;
                        hda_play_sfx(680 + r * 60, 18);
                        r = BRK_ROWS;
                        break;
                    }
                }
            }
            if (left_cnt == 0) {
                g_brk_level++;
                brk_load_level();
                hda_play_sfx(880, 90);
            }
            if (g_brk_by > BRK_H) {
                g_brk_lives--;
                if (g_brk_lives <= 0) { g_brk_over = true; hda_play_sfx(170, 130); }
                else { g_brk_bx = 180; g_brk_by = 220; g_brk_vx = 3; g_brk_vy = -4; hda_play_sfx(240, 80); }
            }
            return true;
        }
    } else if (app == WIN_PONG) {
        if (!g_png_init) png_reset();
        if (g_png_over) return false;
        if (now_ms - g_png_tick >= 24U) {
            g_png_tick = now_ms;
            g_png_bx += g_png_vx;
            g_png_by += g_png_vy;
            if (g_png_by <= 8 || g_png_by >= 232) { g_png_vy = -g_png_vy; hda_play_sfx(400, 12); }
            /* CPU AI when mode < 3 */
            if (g_png_mode < 3) {
                int spd = (g_png_mode == 0) ? 2 : (g_png_mode == 1 ? 3 : 4);
                int target = g_png_by - 24;
                if (g_png_ay < target - 4) g_png_ay += spd;
                else if (g_png_ay > target + 4) g_png_ay -= spd;
                if (g_png_ay < 6) g_png_ay = 6;
                if (g_png_ay > 186) g_png_ay = 186;
            }
            /* Left paddle */
            if (g_png_vx < 0 && g_png_bx <= 24 && g_png_bx >= 12 && g_png_by >= g_png_py - 4 && g_png_by <= g_png_py + 52) {
                g_png_vx = -g_png_vx;
                if (g_png_vx < 7) g_png_vx++;
                g_png_vy = (g_png_by - (g_png_py + 24)) / 6;
                hda_play_sfx(560, 18);
            }
            /* Right paddle */
            if (g_png_vx > 0 && g_png_bx >= 336 && g_png_bx <= 348 && g_png_by >= g_png_ay - 4 && g_png_by <= g_png_ay + 52) {
                g_png_vx = -g_png_vx;
                if (g_png_vx > -7) g_png_vx--;
                g_png_vy = (g_png_by - (g_png_ay + 24)) / 6;
                hda_play_sfx(490, 18);
            }
            if (g_png_bx < 0) {
                g_png_sa++;
                if (g_png_sa >= 7) { g_png_over = true; hda_play_sfx(190, 140); }
                else png_serve(1);
            } else if (g_png_bx > 360) {
                g_png_sp++;
                if (g_png_sp >= 7) { g_png_over = true; hda_play_sfx(880, 140); }
                else png_serve(-1);
            }
            return true;
        }
    }
    return false;
}

bool more_app_handle_key(win_app_t app, uint8_t k) {
    if (app == WIN_SNAKE) {
        if (!g_snk_init || g_snk_over) { if (k == ' ' || k == '\n') { snk_reset(); return true; } return false; }
        if (k == 'p' || k == 'P') { g_snk_paused = !g_snk_paused; g_snk_tick = timer_get_ms(); return true; }
        if ((k == 'd' || k == 'D' || k == KEY_RIGHT) && g_snk_dir != 2) { g_snk_ndir = 0; return true; }
        if ((k == 's' || k == 'S' || k == KEY_DOWN)  && g_snk_dir != 3) { g_snk_ndir = 1; return true; }
        if ((k == 'a' || k == 'A' || k == KEY_LEFT)  && g_snk_dir != 0) { g_snk_ndir = 2; return true; }
        if ((k == 'w' || k == 'W' || k == KEY_UP)    && g_snk_dir != 1) { g_snk_ndir = 3; return true; }
    } else if (app == WIN_2048) {
        if (k == 'a' || k == 'A' || k == KEY_LEFT)  return t48_move(0);
        if (k == 'd' || k == 'D' || k == KEY_RIGHT) return t48_move(1);
        if (k == 'w' || k == 'W' || k == KEY_UP)    return t48_move(2);
        if (k == 's' || k == 'S' || k == KEY_DOWN)  return t48_move(3);
        if (k == 'u' || k == 'U' || k == 'z' || k == 'Z') {
            if (g_2048_can_undo) {
                memcpy(g_2048, g_2048_prev, sizeof(g_2048));
                g_2048_score = g_2048_prev_score;
                g_2048_can_undo = false;
                g_2048_over = false;
                return true;
            }
        }
        if (k == 'r' || k == 'R') { t48_reset(); return true; }
    } else if (app == WIN_BREAKOUT) {
        if (g_brk_over && (k == ' ' || k == '\n')) { brk_reset(); return true; }
        if (k == 'p' || k == 'P') { g_brk_paused = !g_brk_paused; return true; }
        if (k == 'a' || k == 'A' || k == KEY_LEFT)  { g_brk_px -= 24; if (g_brk_px < 4) g_brk_px = 4; return true; }
        if (k == 'd' || k == 'D' || k == KEY_RIGHT) { g_brk_px += 24; if (g_brk_px > BRK_W - 68) g_brk_px = BRK_W - 68; return true; }
    } else if (app == WIN_PONG) {
        if (g_png_over && (k == ' ' || k == '\n')) { png_reset(); return true; }
        if (k == 'w' || k == 'W') { g_png_py -= 18; if (g_png_py < 6) g_png_py = 6; return true; }
        if (k == 's' || k == 'S') { g_png_py += 18; if (g_png_py > 186) g_png_py = 186; return true; }
        if (k == KEY_UP)   { if (g_png_mode == 3) { g_png_ay -= 18; if (g_png_ay < 6) g_png_ay = 6; } else { g_png_py -= 18; if (g_png_py < 6) g_png_py = 6; } return true; }
        if (k == KEY_DOWN) { if (g_png_mode == 3) { g_png_ay += 18; if (g_png_ay > 186) g_png_ay = 186; } else { g_png_py += 18; if (g_png_py > 186) g_png_py = 186; } return true; }
    } else if (app == WIN_HEXVIEW) {
        if (k == KEY_DOWN || k == ' ') { if (g_hex_off + 128U < 512U) g_hex_off += 128U; return true; }
        if (k == KEY_UP) { g_hex_off = g_hex_off >= 128U ? g_hex_off - 128U : 0; return true; }
    } else if (app == WIN_CALENDAR) {
        if (!g_cal_init) cal_init_now();
        char *note = g_cal_notes[g_cal_sel];
        int len = (int)k_strlen(note);
        if (k == '\b') { if (len > 0) { note[len - 1] = '\0'; return true; } }
        else if (k >= 32 && k < 127 && len < 22) { note[len] = (char)k; note[len + 1] = '\0'; return true; }
    }
    return false;
}

bool more_app_handle_mouse(win_app_t app, int x, int y, int w, int h, const mouse_state_t *ms) {
    /* Smooth mouse paddle control for Breakout and Pong */
    if (app == WIN_BREAKOUT && ms->y >= y + 10 && ms->y < y + h - 30 && ms->x >= x + 12 && ms->x < x + 12 + BRK_W) {
        int np = ms->x - (x + 12) - 32;
        if (np < 4) np = 4;
        if (np > BRK_W - 68) np = BRK_W - 68;
        if (np != g_brk_px) { g_brk_px = np; if (!ms->left_pressed) return true; }
    }
    if (app == WIN_PONG && ms->y >= y + 8 && ms->y < y + 250 && ms->x >= x + 12 && ms->x < x + 190) {
        int np = ms->y - (y + 12) - 24;
        if (np < 6) np = 6;
        if (np > 186) np = 186;
        if (np != g_png_py) { g_png_py = np; if (!ms->left_pressed) return true; }
    }

    if (!ms->left_pressed) return false;

    if (app == WIN_SNAKE) {
        int by = y + h - 34;
        if (ms->y >= by && ms->y < by + 26) {
            if (ms->x >= x + 12 && ms->x < x + 106) { snk_reset(); return true; }
            if (ms->x >= x + 114 && ms->x < x + 216) { g_snk_paused = !g_snk_paused; g_snk_tick = timer_get_ms(); return true; }
            if (ms->x >= x + 224 && ms->x < x + 332) { g_snk_wrap = !g_snk_wrap; return true; }
        }
    } else if (app == WIN_2048) {
        int by = y + h - 42;
        if (ms->y >= by && ms->y < by + 28) {
            if (ms->x >= x + 16 && ms->x < x + 108) { t48_reset(); return true; }
            if (ms->x >= x + 116 && ms->x < x + 206 && g_2048_can_undo) {
                memcpy(g_2048, g_2048_prev, sizeof(g_2048));
                g_2048_score = g_2048_prev_score;
                g_2048_can_undo = false;
                g_2048_over = false;
                return true;
            }
        }
    } else if (app == WIN_BREAKOUT) {
        int by = y + h - 34;
        if (ms->y >= by && ms->y < by + 26) {
            if (ms->x >= x + 12 && ms->x < x + 120) { brk_reset(); return true; }
            if (ms->x >= x + 130 && ms->x < x + 230) { g_brk_paused = !g_brk_paused; return true; }
        }
    } else if (app == WIN_PONG) {
        int by = y + h - 38;
        if (ms->y >= by && ms->y < by + 28) {
            if (ms->x >= x + 12 && ms->x < x + 116) { png_reset(); return true; }
            if (ms->x >= x + 126 && ms->x < x + 368) { g_png_mode = (g_png_mode + 1) % 4; png_reset(); return true; }
        }
    } else if (app == WIN_HEXVIEW) {
        if (ms->y >= y + 8 && ms->y < y + 32) {
            if (ms->x >= x + 12 && ms->x < x + 118) { g_hex_src = 0; hex_load(); return true; }
            if (ms->x >= x + 124 && ms->x < x + 228) { g_hex_src = 1; hex_load(); return true; }
            if (ms->x >= x + 234 && ms->x < x + 344) { g_hex_src = 2; hex_load(); return true; }
            if (ms->x >= x + 350 && ms->x < x + 458) { g_hex_src = 3; hex_load(); return true; }
        }
        int by = y + h - 34;
        if (ms->y >= by && ms->y < by + 26) {
            if (ms->x >= x + 12 && ms->x < x + 90) { g_hex_off = 0; return true; }
            if (ms->x >= x + 98 && ms->x < x + 172) { g_hex_off = g_hex_off >= 128U ? g_hex_off - 128U : 0; return true; }
            if (ms->x >= x + 180 && ms->x < x + 254) { if (g_hex_off + 128U < 512U) g_hex_off += 128U; return true; }
            if (ms->x >= x + 262 && ms->x < x + 350) { hex_load(); return true; }
        }
    } else if (app == WIN_CALENDAR) {
        if (!g_cal_init) cal_init_now();
        if (ms->y >= y + 10 && ms->y < y + 36) {
            if (ms->x >= x + 12 && ms->x < x + 64) {
                g_cal_month--;
                if (g_cal_month < 1) { g_cal_month = 12; g_cal_year--; }
                return true;
            }
            if (ms->x >= x + w - 64 && ms->x < x + w - 12) {
                g_cal_month++;
                if (g_cal_month > 12) { g_cal_month = 1; g_cal_year++; }
                return true;
            }
        }
        int gx = x + 16, gy = y + 66, cw = 48, ch = 30;
        if (ms->x >= gx && ms->x < gx + 7 * cw && ms->y >= gy && ms->y < gy + 6 * ch) {
            int col = (ms->x - gx) / cw;
            int row = (ms->y - gy) / ch;
            int first = cal_weekday(g_cal_year, g_cal_month, 1);
            int d = row * 7 + col - first + 1;
            int dim = cal_days_in_month(g_cal_month, g_cal_year);
            if (d >= 1 && d <= dim) { g_cal_sel = d; return true; }
        }
    } else if (app == WIN_FRACTAL) {
        int fx = x + 12, fy = y + 38;
        if (ms->x >= fx && ms->x < fx + FR_W && ms->y >= fy && ms->y < fy + FR_H) {
            int rx = ms->x - fx;
            int ry = ms->y - fy;
            g_fr_cx += (rx - FR_W / 2) * g_fr_scale;
            g_fr_cy += (ry - FR_H / 2) * g_fr_scale;
            if (g_fr_scale > 2) g_fr_scale = g_fr_scale / 2;
            g_fr_dirty = true;
            return true;
        }
        if (ms->y >= y + 8 && ms->y < y + 32) {
            if (ms->x >= x + 12 && ms->x < x + 120) { g_fr_julia = !g_fr_julia; fr_reset_view(); return true; }
            if (ms->x >= x + 128 && ms->x < x + 228) { g_fr_pal = (g_fr_pal + 1) % 4; return true; }
            if (ms->x >= x + 236 && ms->x < x + 332) { fr_reset_view(); return true; }
        }
    } else if (app == WIN_BENCH) {
        if (ms->y >= y + h - 42 && ms->y < y + h - 12 && ms->x >= x + 16 && ms->x < x + 210) {
            bch_run();
            hda_play_sfx(784, 60);
            return true;
        }
    }
    return false;
}

void more_app_draw(win_app_t app, int x, int y, int w, int h) {
    char b[32], line[64];

    if (app == WIN_SNAKE) {
        if (!g_snk_init) snk_reset();
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        k_strcpy(line, "Pts: "); k_itoa(g_snk_score, b); k_strcat(line, b);
        k_strcat(line, "  Rec: "); k_itoa(g_snk_best, b); k_strcat(line, b);
        gfx_draw_text_bold(x + 12, y + 10, line, RGB(250, 204, 21));
        gfx_draw_text(x + 216, y + 10, g_snk_wrap ? "Modo:Livre" : "Modo:Muro", RGB(147, 197, 253));

        int ox = x + 12, oy = y + 32, cs = 16;
        gfx_fill_rect(ox, oy, SNK_COLS * cs, SNK_ROWS * cs, RGB(17, 24, 39));
        for (int r = 0; r < SNK_ROWS; r++) {
            for (int c = 0; c < SNK_COLS; c++) {
                if ((r + c) & 1) gfx_fill_rect(ox + c * cs, oy + r * cs, cs, cs, RGB(22, 32, 48));
            }
        }
        gfx_rect(ox - 1, oy - 1, SNK_COLS * cs + 2, SNK_ROWS * cs + 2, RGB(34, 197, 94));
        gfx_fill_circle(ox + g_snk_fx * cs + 8, oy + g_snk_fy * cs + 8, 6, RGB(239, 68, 68));
        if (g_snk_gx >= 0) {
            gfx_fill_circle(ox + g_snk_gx * cs + 8, oy + g_snk_gy * cs + 8, 6, RGB(250, 204, 21));
        }
        for (int i = g_snk_len - 1; i >= 0; i--) {
            uint32_t col = (i == 0) ? RGB(74, 222, 128) : RGB(22, 163, 74);
            gfx_fill_rounded_rect(ox + g_snk_x[i] * cs + 1, oy + g_snk_y[i] * cs + 1, cs - 2, cs - 2, 3, col);
        }
        if (g_snk_over) {
            gfx_fill_rect(ox + 70, oy + 98, 180, 44, RGB(15, 23, 42));
            gfx_rect(ox + 70, oy + 98, 180, 44, RGB(239, 68, 68));
            gfx_draw_text_bold(ox + 108, oy + 106, "FIM DE JOGO", RGB(248, 113, 113));
            gfx_draw_text(ox + 92, oy + 122, "Espaco p/ reiniciar", RGB(226, 232, 240));
        } else if (g_snk_paused) {
            gfx_draw_text_bold(ox + 126, oy + 112, "PAUSADO", RGB(250, 204, 21));
        }
        draw_btn(x + 12, y + h - 34, 94, 26, RGB(21, 128, 61), "Novo", RGB(255, 255, 255));
        draw_btn(x + 114, y + h - 34, 102, 26, RGB(37, 99, 235), g_snk_paused ? "Voltar" : "Pausar", RGB(255, 255, 255));
        draw_btn(x + 224, y + h - 34, 108, 26, RGB(100, 116, 139), g_snk_wrap ? "Paredes:N" : "Paredes:S", RGB(255, 255, 255));
    } else if (app == WIN_2048) {
        if (!g_2048_init) t48_reset();
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        gfx_draw_text_bold(x + 16, y + 12, "2048", RGB(250, 204, 21));
        k_strcpy(line, "Pts: "); k_itoa(g_2048_score, b); k_strcat(line, b);
        k_strcat(line, "  Rec: "); k_itoa(g_2048_best, b); k_strcat(line, b);
        gfx_draw_text_bold(x + 74, y + 12, line, RGB(226, 232, 240));

        int ox = x + 16, oy = y + 38, ts = 68, gap = 6;
        gfx_fill_rounded_rect(ox - 6, oy - 6, 4 * ts + 3 * gap + 12, 4 * ts + 3 * gap + 12, 4, RGB(30, 41, 59));
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                uint16_t v = g_2048[r][c];
                int tx = ox + c * (ts + gap), ty = oy + r * (ts + gap);
                gfx_fill_rounded_rect(tx, ty, ts, ts, 4, t48_bg(v));
                if (v) {
                    k_utoa(v, b, 10);
                    int tw = (int)k_strlen(b) * 8;
                    gfx_draw_text_bold(tx + (ts - tw) / 2, ty + (ts - 16) / 2, b, v <= 4 ? RGB(15, 23, 42) : RGB(255, 255, 255));
                }
            }
        }
        gfx_draw_text(x + 16, y + h - 62, g_2048_over ? "Sem movimentos! Reinicie." : (g_2048_won ? "2048 atingido! Continue!" : "Use Setas / WASD (U=Desfazer)"), g_2048_over ? RGB(248, 113, 113) : RGB(148, 163, 184));
        draw_btn(x + 16, y + h - 42, 92, 28, RGB(21, 128, 61), "Novo", RGB(255, 255, 255));
        draw_btn(x + 116, y + h - 42, 90, 28, g_2048_can_undo ? RGB(37, 99, 235) : RGB(71, 85, 105), "Desfazer", RGB(255, 255, 255));
    } else if (app == WIN_BREAKOUT) {
        if (!g_brk_init) brk_reset();
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        int ox = x + 12, oy = y + 10;
        gfx_fill_rect(ox, oy, BRK_W, BRK_H, RGB(10, 15, 28));
        gfx_rect(ox, oy, BRK_W, BRK_H, RGB(59, 130, 246));
        k_strcpy(line, "Pts:"); k_itoa(g_brk_score, b); k_strcat(line, b);
        k_strcat(line, " Nv:"); k_itoa(g_brk_level, b); k_strcat(line, b);
        k_strcat(line, " Vidas:"); k_itoa(g_brk_lives, b); k_strcat(line, b);
        k_strcat(line, " Rec:"); k_itoa(g_brk_best, b); k_strcat(line, b);
        gfx_draw_text(ox + 8, oy + 6, line, RGB(226, 232, 240));
        static const uint32_t RCOLS[5] = { RGB(239,68,68), RGB(249,115,22), RGB(250,204,21), RGB(34,197,94), RGB(56,189,248) };
        for (int r = 0; r < BRK_ROWS; r++) {
            for (int c = 0; c < BRK_COLS; c++) {
                if (!g_brk_grid[r][c]) continue;
                uint32_t col = g_brk_grid[r][c] > 1 ? RGB(226, 232, 240) : RCOLS[r];
                gfx_fill_rect(ox + 12 + c * 42, oy + 32 + r * 18, 38, 14, col);
            }
        }
        gfx_fill_rounded_rect(ox + g_brk_px, oy + 270, 64, 10, 3, RGB(56, 189, 248));
        gfx_fill_circle(ox + g_brk_bx, oy + g_brk_by, 5, RGB(250, 204, 21));
        if (g_brk_over) gfx_draw_text_bold(ox + 132, oy + 160, "GAME OVER", RGB(248, 113, 113));
        draw_btn(x + 12, y + h - 34, 108, 26, RGB(21, 128, 61), "Reiniciar", RGB(255, 255, 255));
        draw_btn(x + 130, y + h - 34, 100, 26, RGB(37, 99, 235), g_brk_paused ? "Voltar" : "Pausar", RGB(255, 255, 255));
        gfx_draw_text(x + 244, y + h - 28, "Mouse/A/D", RGB(148, 163, 184));
    } else if (app == WIN_PONG) {
        if (!g_png_init) png_reset();
        static const char *MODES[4] = { "CPU Facil", "CPU Normal", "CPU Dificil", "2 Jogadores" };
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        int ox = x + 12, oy = y + 12;
        gfx_fill_rect(ox, oy, 360, 240, RGB(8, 14, 26));
        gfx_rect(ox, oy, 360, 240, RGB(59, 130, 246));
        for (int dy = 10; dy < 235; dy += 18) gfx_fill_rect(ox + 179, oy + dy, 2, 10, RGB(51, 65, 85));
        k_itoa(g_png_sp, b); gfx_draw_text_scale(ox + 120, oy + 16, b, RGB(74, 222, 128), 2);
        k_itoa(g_png_sa, b); gfx_draw_text_scale(ox + 220, oy + 16, b, RGB(248, 113, 113), 2);
        gfx_fill_rect(ox + 14, oy + g_png_py, 10, 48, RGB(56, 189, 248));
        gfx_fill_rect(ox + 336, oy + g_png_ay, 10, 48, RGB(248, 113, 113));
        gfx_fill_circle(ox + g_png_bx, oy + g_png_by, 6, RGB(255, 255, 255));
        if (g_png_over) {
            gfx_draw_text_bold(ox + 116, oy + 112, g_png_sp >= 7 ? "VOCE VENCEU!" : "VITORIA P2/CPU", RGB(250, 204, 21));
        }
        draw_btn(x + 12, y + h - 38, 104, 28, RGB(21, 128, 61), "Reiniciar", RGB(255, 255, 255));
        draw_btn(x + 126, y + h - 38, 242, 28, RGB(37, 99, 235), MODES[g_png_mode], RGB(255, 255, 255));
    } else if (app == WIN_HEXVIEW) {
        if (!g_hex_loaded) hex_load();
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        draw_btn(x + 12, y + 8, 106, 24, g_hex_src == 0 ? RGB(37, 99, 235) : RGB(51, 65, 85), "MBR LBA0", RGB(255, 255, 255));
        draw_btn(x + 124, y + 8, 104, 24, g_hex_src == 1 ? RGB(37, 99, 235) : RGB(51, 65, 85), "VBE Info", RGB(255, 255, 255));
        draw_btn(x + 234, y + 8, 110, 24, g_hex_src == 2 ? RGB(37, 99, 235) : RGB(51, 65, 85), "Kernel", RGB(255, 255, 255));
        draw_btn(x + 350, y + 8, 108, 24, g_hex_src == 3 ? RGB(37, 99, 235) : RGB(51, 65, 85), "RAMFS", RGB(255, 255, 255));
        gfx_draw_text(x + 14, y + 38, g_hex_status, RGB(147, 197, 253));
        gfx_fill_rect(x + 12, y + 56, w - 24, 252, RGB(7, 12, 22));
        gfx_rect(x + 12, y + 56, w - 24, 252, RGB(51, 65, 85));
        static const char HEX[] = "0123456789ABCDEF";
        for (int row = 0; row < 15; row++) {
            uint32_t off = g_hex_off + (uint32_t)row * 16U;
            if (off >= 512U) break;
            char rb[84];
            rb[0] = HEX[(off >> 12) & 15];
            rb[1] = HEX[(off >> 8) & 15];
            rb[2] = HEX[(off >> 4) & 15];
            rb[3] = HEX[off & 15];
            rb[4] = ':'; rb[5] = ' ';
            int p = 6;
            for (int c = 0; c < 16; c++) {
                uint8_t val = g_hex_buf[off + c];
                rb[p++] = HEX[(val >> 4) & 15];
                rb[p++] = HEX[val & 15];
                rb[p++] = ' ';
            }
            rb[p++] = ' ';
            for (int c = 0; c < 16; c++) {
                uint8_t val = g_hex_buf[off + c];
                rb[p++] = (val >= 32 && val < 127) ? (char)val : '.';
            }
            rb[p] = '\0';
            gfx_draw_text(x + 18, y + 62 + row * 16, rb, RGB(203, 213, 225));
        }
        draw_btn(x + 12, y + h - 34, 78, 26, RGB(51, 65, 85), "Inicio", RGB(255, 255, 255));
        draw_btn(x + 98, y + h - 34, 74, 26, RGB(51, 65, 85), "-128B", RGB(255, 255, 255));
        draw_btn(x + 180, y + h - 34, 74, 26, RGB(51, 65, 85), "+128B", RGB(255, 255, 255));
        draw_btn(x + 262, y + h - 34, 88, 26, RGB(21, 128, 61), "Atualizar", RGB(255, 255, 255));
    } else if (app == WIN_CALENDAR) {
        if (!g_cal_init) cal_init_now();
        static const char *MONTHS[12] = { "Janeiro","Fevereiro","Marco","Abril","Maio","Junho","Julho","Agosto","Setembro","Outubro","Novembro","Dezembro" };
        static const char *WDAYS[7]   = { "Dom","Seg","Ter","Qua","Qui","Sex","Sab" };
        gfx_fill_rect(x, y, w, h, RGB(241, 245, 249));
        draw_btn(x + 12, y + 10, 52, 26, RGB(37, 99, 235), "<", RGB(255, 255, 255));
        draw_btn(x + w - 64, y + 10, 52, 26, RGB(37, 99, 235), ">", RGB(255, 255, 255));
        k_strcpy(line, MONTHS[g_cal_month - 1]); k_strcat(line, " ");
        k_itoa(g_cal_year, b); k_strcat(line, b);
        int tw = (int)k_strlen(line) * 8;
        gfx_draw_text_bold(x + (w - tw) / 2, y + 15, line, RGB(15, 23, 42));
        int gx = x + 16, gy = y + 66, cw = 48, ch = 30;
        for (int i = 0; i < 7; i++) {
            gfx_draw_text_bold(gx + i * cw + 12, y + 46, WDAYS[i], i == 0 ? RGB(185, 28, 28) : RGB(51, 65, 85));
        }
        int first = cal_weekday(g_cal_year, g_cal_month, 1);
        int dim = cal_days_in_month(g_cal_month, g_cal_year);
        for (int d = 1; d <= dim; d++) {
            int idx = first + d - 1;
            int col = idx % 7, row = idx / 7;
            int cx = gx + col * cw, cy = gy + row * ch;
            bool is_today = (d == g_cal_today_d && g_cal_month == g_cal_today_m && g_cal_year == g_cal_today_y);
            bool is_sel = (d == g_cal_sel);
            uint32_t bg = is_today ? RGB(37, 99, 235) : (is_sel ? RGB(191, 219, 254) : RGB(255, 255, 255));
            gfx_fill_rounded_rect(cx + 2, cy + 2, cw - 4, ch - 4, 3, bg);
            gfx_rect(cx + 2, cy + 2, cw - 4, ch - 4, g_cal_notes[d][0] ? RGB(217, 119, 6) : RGB(203, 213, 225));
            k_itoa(d, b);
            gfx_draw_text_bold(cx + 14, cy + 7, b, is_today ? RGB(255, 255, 255) : RGB(15, 23, 42));
        }
        gfx_fill_rect(x + 16, y + 256, w - 32, 68, RGB(255, 255, 255));
        gfx_rect(x + 16, y + 256, w - 32, 68, RGB(148, 163, 184));
        k_strcpy(line, "Nota do dia "); k_itoa(g_cal_sel, b); k_strcat(line, b); k_strcat(line, ":");
        gfx_draw_text_bold(x + 24, y + 264, line, RGB(30, 58, 138));
        gfx_draw_text(x + 24, y + 284, g_cal_notes[g_cal_sel][0] ? g_cal_notes[g_cal_sel] : "(digite p/ anotar)", g_cal_notes[g_cal_sel][0] ? RGB(15, 23, 42) : RGB(148, 163, 184));
        gfx_draw_text(x + 24, y + 302, "Fonte: Relogio Real CMOS RTC", RGB(100, 116, 139));
    } else if (app == WIN_FRACTAL) {
        if (g_fr_dirty) fr_render();
        static const char *PALS[4] = { "Aurora", "Fogo", "Oceano", "Mono" };
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        draw_btn(x + 12, y + 8, 108, 24, RGB(37, 99, 235), g_fr_julia ? "Julia Set" : "Mandelbrot", RGB(255, 255, 255));
        draw_btn(x + 128, y + 8, 100, 24, RGB(124, 58, 237), PALS[g_fr_pal], RGB(255, 255, 255));
        draw_btn(x + 236, y + 8, 96, 24, RGB(51, 65, 85), "Resetar", RGB(255, 255, 255));
        int fx = x + 12, fy = y + 38;
        if (g_fr_iter) {
            for (int py = 0; py < FR_H; py++) {
                for (int px = 0; px < FR_W; px++) {
                    gfx_putpixel(fx + px, fy + py, fr_color(g_fr_iter[py * FR_W + px]));
                }
            }
        }
        gfx_rect(fx - 1, fy - 1, FR_W + 2, FR_H + 2, RGB(59, 130, 246));
        gfx_draw_text(x + 14, y + 246, "Clique na imagem p/ zoom 2x (Q12 32-bit)", RGB(147, 197, 253));
        gfx_draw_text(x + 14, y + 266, "Zero ponto flutuante - render nativo x86", RGB(148, 163, 184));
    } else if (app == WIN_BENCH) {
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        gfx_draw_text_bold(x + 16, y + 14, "Benchmark Bare-Metal x86", RGB(250, 204, 21));
        const cpu_info_t *ci = cpu_get_info();
        gfx_draw_text(x + 16, y + 34, ci->brand[0] ? ci->brand : "x86 CPU", RGB(147, 197, 253));
        if (!g_bch_done) {
            gfx_draw_text(x + 16, y + 86, "Clique abaixo para executar testes reais:", RGB(226, 232, 240));
            gfx_draw_text(x + 16, y + 106, "- ALU: 400 mil iteracoes inteiras 32-bit", RGB(148, 163, 184));
            gfx_draw_text(x + 16, y + 124, "- RAM: 2 MB memcpy em blocos de 32 KB", RGB(148, 163, 184));
            gfx_draw_text(x + 16, y + 142, "- GFX: 16 passes de fillrate 320x200x32", RGB(148, 163, 184));
        } else {
            k_strcpy(line, "ALU (400k ops):  "); k_utoa(g_bch_alu_ms, b, 10); k_strcat(line, b); k_strcat(line, " ms");
            gfx_draw_text_bold(x + 16, y + 68, line, RGB(74, 222, 128));
            int bw1 = (int)(2600U / (g_bch_alu_ms + 5U)); if (bw1 > 340) bw1 = 340;
            gfx_fill_rect(x + 16, y + 86, 340, 12, RGB(30, 41, 59));
            gfx_fill_rect(x + 16, y + 86, bw1, 12, RGB(34, 197, 94));

            k_strcpy(line, "RAM (2 MB copy): "); k_utoa(g_bch_mem_ms, b, 10); k_strcat(line, b); k_strcat(line, " ms");
            gfx_draw_text_bold(x + 16, y + 112, line, RGB(56, 189, 248));
            int bw2 = (int)(2600U / (g_bch_mem_ms + 5U)); if (bw2 > 340) bw2 = 340;
            gfx_fill_rect(x + 16, y + 130, 340, 12, RGB(30, 41, 59));
            gfx_fill_rect(x + 16, y + 130, bw2, 12, RGB(56, 189, 248));

            k_strcpy(line, "GFX (16x fill):  "); k_utoa(g_bch_gfx_ms, b, 10); k_strcat(line, b); k_strcat(line, " ms");
            gfx_draw_text_bold(x + 16, y + 156, line, RGB(192, 132, 252));
            int bw3 = (int)(2600U / (g_bch_gfx_ms + 5U)); if (bw3 > 340) bw3 = 340;
            gfx_fill_rect(x + 16, y + 174, 340, 12, RGB(30, 41, 59));
            gfx_fill_rect(x + 16, y + 174, bw3, 12, RGB(168, 85, 247));

            k_strcpy(line, "Indice Aether: "); k_utoa(g_bch_score, b, 10); k_strcat(line, b); k_strcat(line, " pts");
            gfx_draw_text_bold(x + 16, y + 202, line, RGB(250, 204, 21));
        }
        draw_btn(x + 16, y + h - 42, 194, 30, RGB(21, 128, 61), g_bch_done ? "Rodar Novamente" : "Executar Benchmark", RGB(255, 255, 255));
    }
}

#ifdef AEX_APP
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
    .win_w       = 420,
    .win_h       = 360,
    .title       = "Jogos & Ferramentas",
    .reserved    = { 0, 0 },
};

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_aex_api = api;
    const aex_call_t *call = (const aex_call_t *)ptr;
    switch (op) {
        case AEX_OP_INIT:
            return 1;
        case AEX_OP_META:
            if (!call) return 0;
            more_app_get_meta((win_app_t)call->id, (char *)call->out_ptr, call->out_w, call->out_h);
            return 1;
        case AEX_OP_DRAW:
            if (!call) return 0;
            more_app_draw((win_app_t)call->id, a, b, c, d);
            return 1;
        case AEX_OP_MOUSE:
            if (!call) return 0;
            return more_app_handle_mouse((win_app_t)call->id, a, b, c, d, (const mouse_state_t *)call->ptr) ? 1 : 0;
        case AEX_OP_KEY:
            return more_app_handle_key((win_app_t)(call ? call->id : b), (uint8_t)a) ? 1 : 0;
        case AEX_OP_TICK:
            return more_app_tick((win_app_t)(call ? call->id : b), (uint32_t)a) ? 1 : 0;
        default:
            return 0;
    }
}
#endif
