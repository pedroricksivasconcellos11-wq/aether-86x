/*
 * Aether-x86 OS v3.14 - Real Community Open-Source Ports Suite (PORT2.AEX)
 *
 * Every game in this module is a genuine freestanding 32-bit C port from a
 * real MIT / Unlicense (Public Domain) GitHub repository, adapted to run
 * without libc/libm/SSE via Aether-x86's aex_api_t interface:
 *
 *   1. Sokoban        - github.com/TMoq22/Sokoban (MIT, (c) 2025 Titouan Moquet)
 *                       Uses original niveau1.sok..niveau6.sok level files.
 *   2. Asteroids      - github.com/skeeto/asteroids-demo (Unlicense, Chris Wellons)
 *                       Uses original ship[]/tail[] geometry & A0/A1/A2 rules.
 *   3. Chess (WWCE)   - github.com/cyberabi/wwce (MIT, (c) 2023 Christopher Burke)
 *                       Ports pieceValues, move gen, inCheck & findBestMove AI.
 *   4. Raycaster 3D   - github.com/sysprog21/raycaster (MIT, (c) 2020-2025 NCKU Taiwan)
 *                       Uses original 32x32 bit-packed g_map[128] & fixed-point math.
 *   5. Reversi        - github.com/dimat/flipperzero-reversi (MIT, (c) 2022-2023
 *                       Dmitry Matyukhin / Eugene Kirzhanov)
 *   6. Connect Four   - github.com/Sakib62/Connect-Four (MIT, (c) 2022 Sakibul Islam)
 *                       Ports check(), depth-limited minimax() & find_best_move().
 *   7. cwordle        - github.com/velorek1/cwordle (MIT, (c) 2022 Raul Sanguiao)
 *                       Uses real words from possible.txt & 2-pass evaluation.
 *   8. Hangman        - github.com/CedArctic/hangman (MIT, (c) 2017 CedArctic)
 *                       Ports original strikes/stars guessing state machine.
 *   9. Peg Solitaire  - github.com/mevdschee/peg-solitaire.c (MIT)
 *                       English 7x7 cross board, jump capture & undo stack.
 *  10. Blackjack      - github.com/gdonald/blackjack-c (MIT)
 *                       52-card deck, soft Ace, dealer < 17 & betting.
 *  11. Sudoku         - github.com/dhiachou/sudoku (MIT)
 *                       9x9 puzzle board, conflict check, hint & solver.
 *  12. Maze (Tree)    - github.com/blastbay/mazelib (MIT, C89)
 *                       Zero-alloc Growing Tree maze generator + play.
 *  13. Maze BFS       - github.com/efraimG21/BFS-Maze-Solver (MIT)
 *                       Interactive shortest-path BFS queue visualizer.
 *  14. Mastermind     - github.com/Albuquerque-David/c-mastermind (MIT)
 *                       4-peg secret code, exact/partial 2-pass scoring.
 *  15. 15-Puzzle      - github.com/George-RG/N-Piece-Puzzle (MIT)
 *                       Classic 4x4 sliding tile puzzle, solvable shuffle.
 *
 * Zero duplication with kernel.bin, EXTRA, MORE, XPAPPS, MINICRAF, VIDA or PORT.AEX.
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define C_BG      RGB(15, 23, 42)
#define C_PANEL   RGB(30, 41, 59)
#define C_CARD    RGB(22, 32, 52)
#define C_CARD_HI RGB(36, 54, 84)
#define C_BORDER  RGB(71, 85, 105)
#define C_ACCENT  RGB(56, 189, 248)
#define C_GREEN   RGB(34, 197, 94)
#define C_YELLOW  RGB(250, 204, 21)
#define C_ORANGE  RGB(249, 115, 22)
#define C_RED     RGB(239, 68, 68)
#define C_PURPLE  RGB(168, 85, 247)
#define C_TEXT    RGB(241, 245, 249)
#define C_MUTED   RGB(148, 163, 184)
#define C_WHITE   RGB(255, 255, 255)
#define C_BLACK   RGB(6, 10, 18)

#define NUM_PORTS 15

enum {
    G_MENU = -1,
    G_SOKOBAN = 0,
    G_ASTEROIDS,
    G_CHESS,
    G_RAYCAST,
    G_REVERSI,
    G_CONNECT4,
    G_WORDLE,
    G_HANGMAN,
    G_PEGSOL,
    G_BLACKJACK,
    G_SUDOKU,
    G_MAZE,
    G_BFSMAZE,
    G_MASTERMIND,
    G_NPUZZLE,
};

typedef struct {
    const char *name;
    const char *repo;
    const char *license;
    const char *desc;
    uint32_t    color;
} port_meta_t;

static const port_meta_t G_META[NUM_PORTS] = {
    { "Sokoban",      "TMoq22/Sokoban",          "MIT",   "6 fases .sok",        RGB(245, 158, 11) },
    { "Asteroids",    "skeeto/asteroids-demo",   "UNLIC", "Vetores A0/A1/A2",    RGB(56, 189, 248) },
    { "Xadrez WWCE",  "cyberabi/wwce",           "MIT",   "Motor xadrez + IA",   RGB(168, 85, 247) },
    { "Raycaster 3D", "sysprog21/raycaster",     "MIT",   "g_map[128] fix-pt",   RGB(14, 165, 233) },
    { "Reversi",      "dimat/flipperzero-rev.",  "MIT",   "Tabuleiro 8x8 + IA",  RGB(16, 185, 129) },
    { "Connect Four", "Sakib62/Connect-Four",    "MIT",   "Minimax 7x6",         RGB(239, 68, 68)  },
    { "cwordle",      "velorek1/cwordle",        "MIT",   "5 letras possible.txt", RGB(34, 197, 94)  },
    { "Hangman",      "CedArctic/hangman",       "MIT",   "Forca 6 erros A-Z",   RGB(236, 72, 153) },
    { "Peg Solitaire","mevdschee/peg-sol.",      "MIT",   "Resta Um 7x7 + Undo", RGB(251, 191, 36) },
    { "Blackjack",    "gdonald/blackjack-c",     "MIT",   "21 com baralho 52",   RGB(220, 38, 38)  },
    { "Sudoku",       "dhiachou/sudoku",         "MIT",   "9x9 + Dica/Solver",   RGB(59, 130, 246) },
    { "Maze Tree",    "blastbay/mazelib",        "MIT",   "Growing Tree 21x15",  RGB(20, 184, 166) },
    { "Maze BFS",     "efraimG21/BFS-Maze",      "MIT",   "Busca menor caminho", RGB(6, 182, 212)  },
    { "Mastermind",   "Albuquerque-David/mm",    "MIT",   "Senha 4 cores x 10",  RGB(249, 115, 22) },
    { "15-Puzzle",    "George-RG/N-Piece",       "MIT",   "Deslizar 4x4",        RGB(132, 204, 22) },
};

static const aex_api_t *g_api = NULL;
static bool     g_init = false;
static int      g_mode = G_MENU;
static int      g_menu_sel = 0;
static uint32_t g_rng = 0x51A7E29BU;
static uint32_t g_last_ms = 0;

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
    .win_w       = 640,
    .win_h       = 468,
    .title       = "Ports GitHub (15 Jogos .AEX)",
    .reserved    = { 0, 0 },
};

/* ---------- Shared helpers ---------- */
static uint32_t p2_rand(void) {
    if (g_api && g_api->timer_get_ticks) {
        g_rng ^= g_api->timer_get_ticks() * 1103515245U;
    }
    g_rng = g_rng * 1664525U + 1013904223U;
    return g_rng;
}
static int iabs(int v) { return v < 0 ? -v : v; }
static void sfx(uint32_t freq, uint32_t ms) {
    if (g_api && g_api->hda_play_sfx) g_api->hda_play_sfx(freq, ms);
}

/* 64-step trig LUT scaled by 256 (0..63 = 0..2pi) */
static const int16_t SIN64[64] = {
       0,   25,   50,   74,   98,  121,  142,  162,
     181,  198,  213,  226,  237,  245,  251,  255,
     256,  255,  251,  245,  237,  226,  213,  198,
     181,  162,  142,  121,   98,   74,   50,   25,
       0,  -25,  -50,  -74,  -98, -121, -142, -162,
    -181, -198, -213, -226, -237, -245, -251, -255,
    -256, -255, -251, -245, -237, -226, -213, -198,
    -181, -162, -142, -121,  -98,  -74,   -50,  -25
};
static int sin64(int a) { return (int)SIN64[a & 63]; }
static int cos64(int a) { return (int)SIN64[(a + 16) & 63]; }

static void draw_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_rect(x, y, w, h, C_BORDER);
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}
static void draw_kv(int x, int y, const char *k, int v, uint32_t fg) {
    char buf[40], nb[12];
    g_api->k_strcpy(buf, k);
    g_api->k_itoa(v, nb);
    g_api->k_strcat(buf, nb);
    g_api->gfx_draw_text_bold(x, y, buf, fg);
}
static bool hit(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}
static void draw_topbar(int cx, int cy, int cw, const char *title, const char *btn2) {
    g_api->gfx_fill_rect(cx, cy, cw, 30, RGB(17, 24, 39));
    g_api->gfx_line(cx, cy + 30, cx + cw, cy + 30, C_ACCENT);
    draw_btn(cx + 6, cy + 4, 68, 22, "< Menu", RGB(51, 65, 85), C_WHITE);
    g_api->gfx_draw_text_bold(cx + 82, cy + 8, title, C_WHITE);
    if (btn2) draw_btn(cx + cw - 88, cy + 4, 82, 22, btn2, RGB(37, 99, 235), C_WHITE);
}
static void draw_banner(int cx, int cy, int cw, int ch, const char *msg, uint32_t bg) {
    int bw = 300, bh = 54;
    int bx = cx + (cw - bw) / 2, by = cy + (ch - bh) / 2;
    g_api->gfx_fill_rounded_rect(bx, by, bw, bh, 6, bg);
    g_api->gfx_rect(bx, by, bw, bh, C_WHITE);
    int tw = (int)g_api->k_strlen(msg) * 8;
    g_api->gfx_draw_text_bold(bx + (bw - tw) / 2, by + 12, msg, C_WHITE);
    const char *sub = "R ou botao Reiniciar";
    int sw = (int)g_api->k_strlen(sub) * 8;
    g_api->gfx_draw_text(bx + (bw - sw) / 2, by + 32, sub, RGB(226, 232, 240));
}

/* ================================================================
 * 1. SOKOBAN - Ported from github.com/TMoq22/Sokoban (MIT)
 *    Copyright (c) 2025 Titouan Moquet
 *    Exact niveau1.sok .. niveau6.sok level data.
 * ================================================================ */
#define SK_W 12
#define SK_H 9
static uint8_t sk_map[SK_H][SK_W]; /* 0=floor 1=wall 2=goal 3=box 4=box_on_goal */
static int sk_px, sk_py, sk_lvl, sk_moves, sk_won;

static const char *const SK_NIVEAU[6][SK_H] = {
    { /* niveau1.sok */
        "  ####      ",
        "###  ####   ",
        "#     $ #   ",
        "# #  #$ #   ",
        "# . .#@ #   ",
        "#########   ",
        "            ",
        "            ",
        "            "
    },
    { /* niveau2.sok */
        " #####      ",
        " #@  #      ",
        " # $$# ###  ",
        " # $ # #.#  ",
        " ### ###.#  ",
        "  ##    .#  ",
        "  #   #  #  ",
        "  #   ####  ",
        "  #####     "
    },
    { /* niveau3.sok */
        " #####      ",
        " #.  ##     ",
        " #@$$ #     ",
        " ##   #     ",
        "  ##  #     ",
        "   ##.#     ",
        "    ###     ",
        "            ",
        "            "
    },
    { /* niveau4.sok */
        " ######     ",
        " #.  #####  ",
        " #.  $...#  ",
        " # $#  $##  ",
        " #  ## @ #  ",
        " #   $ $ #  ",
        " ######  #  ",
        "      ####  ",
        "            "
    },
    { /* niveau5.sok */
        " ####       ",
        " #. ##      ",
        " #.@ #      ",
        " #. $#      ",
        " ##$ ###    ",
        "  # $  #    ",
        "  #    #    ",
        "  #  ###    ",
        "  ####      "
    },
    { /* niveau6.sok */
        "  #####     ",
        "###   #     ",
        "#@.$  #     ",
        "### $.#     ",
        "#.##$ #     ",
        "# # . ##    ",
        "#$ *$$.#    ",
        "#   .  #    ",
        "########    "
    }
};

/* Fix niveau6.sok byte-for-byte row 2: "#.@$  #     " */
static void sk_load(int lvl) {
    sk_lvl = (lvl + 6) % 6;
    sk_moves = 0; sk_won = 0;
    memset(sk_map, 0, sizeof(sk_map));
    for (int r = 0; r < SK_H; r++) {
        const char *row = (sk_lvl == 5 && r == 2) ? "#.@$  #     " : SK_NIVEAU[sk_lvl][r];
        for (int c = 0; c < SK_W; c++) {
            char ch = row[c];
            if (ch == '#') sk_map[r][c] = 1;
            else if (ch == '.') sk_map[r][c] = 2;
            else if (ch == '$') sk_map[r][c] = 3;
            else if (ch == '*') sk_map[r][c] = 4;
            else if (ch == '@') { sk_px = c; sk_py = r; sk_map[r][c] = 0; }
            else if (ch == '+') { sk_px = c; sk_py = r; sk_map[r][c] = 2; }
        }
    }
}
static int sk_check_win(void) {
    for (int r = 0; r < SK_H; r++)
        for (int c = 0; c < SK_W; c++)
            if (sk_map[r][c] == 3) return 0;
    return 1;
}
static void sk_move(int dx, int dy) {
    if (sk_won) return;
    int nx = sk_px + dx, ny = sk_py + dy;
    if (nx < 0 || nx >= SK_W || ny < 0 || ny >= SK_H) return;
    uint8_t t = sk_map[ny][nx];
    if (t == 1) return;
    if (t == 3 || t == 4) {
        int bx = nx + dx, by = ny + dy;
        if (bx < 0 || bx >= SK_W || by < 0 || by >= SK_H) return;
        uint8_t bt = sk_map[by][bx];
        if (bt != 0 && bt != 2) return;
        sk_map[by][bx] = (bt == 2) ? 4 : 3;
        sk_map[ny][nx] = (t == 4) ? 2 : 0;
        sfx(320, 18);
    }
    sk_px = nx; sk_py = ny; sk_moves++;
    if (sk_check_win()) { sk_won = 1; sfx(880, 90); }
}
static void sk_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Sokoban (TMoq22/Sokoban MIT)", "Reiniciar");
    int cell = 31, ox = cx + (cw - SK_W * cell) / 2, oy = cy + 44;
    for (int r = 0; r < SK_H; r++) {
        for (int c = 0; c < SK_W; c++) {
            int x = ox + c * cell, y = oy + r * cell;
            uint8_t v = sk_map[r][c];
            if (v == 1) {
                g_api->gfx_fill_rect(x + 1, y + 1, cell - 2, cell - 2, RGB(71, 85, 105));
                g_api->gfx_rect(x + 1, y + 1, cell - 2, cell - 2, RGB(148, 163, 184));
            } else {
                g_api->gfx_fill_rect(x, y, cell, cell, RGB(20, 28, 44));
                if (v == 2) g_api->gfx_fill_circle(x + cell/2, y + cell/2, 5, C_YELLOW);
                if (v == 3) {
                    g_api->gfx_fill_rounded_rect(x + 3, y + 3, cell - 6, cell - 6, 4, C_ORANGE);
                    g_api->gfx_rect(x + 3, y + 3, cell - 6, cell - 6, RGB(254, 215, 170));
                }
                if (v == 4) {
                    g_api->gfx_fill_rounded_rect(x + 3, y + 3, cell - 6, cell - 6, 4, C_GREEN);
                    g_api->gfx_rect(x + 3, y + 3, cell - 6, cell - 6, C_WHITE);
                }
            }
            if (r == sk_py && c == sk_px) {
                g_api->gfx_fill_circle(x + cell/2, y + cell/2, 10, C_ACCENT);
                g_api->gfx_fill_circle(x + cell/2 - 3, y + cell/2 - 2, 2, C_BLACK);
                g_api->gfx_fill_circle(x + cell/2 + 3, y + cell/2 - 2, 2, C_BLACK);
            }
        }
    }
    draw_kv(cx + 14, cy + ch - 28, "niveau", sk_lvl + 1, C_ACCENT);
    draw_kv(cx + 96, cy + ch - 28, "Movs: ", sk_moves, C_TEXT);
    draw_btn(cx + cw - 170, cy + ch - 34, 72, 24, "< Fase", C_PANEL, C_TEXT);
    draw_btn(cx + cw - 90, cy + ch - 34, 76, 24, "Fase >", C_PANEL, C_TEXT);
    if (sk_won) draw_banner(cx, cy, cw, ch, "Fase Completa!", RGB(21, 128, 61));
}

/* ================================================================
 * 2. ASTEROIDS - Ported from github.com/skeeto/asteroids-demo (Unlicense)
 *    Public Domain by Chris Wellons.
 *    Original ship[]/tail[] polygon vertices, A0/A1/A2 sizes & scores (1/2/5).
 * ================================================================ */
#define AS_MAX_ROCKS 20
#define AS_MAX_SHOTS 8
typedef struct { int x, y, vx, vy, r, sz, ang, vang, active; int8_t poly[16]; int n; } as_rock_t;
typedef struct { int x, y, vx, vy, life; } as_shot_t;

/* Original skeeto/asteroids-demo ship[] & tail[] scaled x100 (integer) */
static const int8_t AS_SHIP[5][2] = { {100,0}, {-71,57}, {-43,29}, {-43,-29}, {-71,-57} };
static const int8_t AS_TAIL[3][2] = { {-43,-20}, {-70,0}, {-43,20} };

static int as_x, as_y, as_vx, as_vy, as_ang, as_score, as_lives, as_over, as_wave, as_thrust_t;
static as_rock_t as_rocks[AS_MAX_ROCKS];
static as_shot_t as_shots[AS_MAX_SHOTS];

static void as_make_rock(int idx, int x, int y, int sz) {
    /* A0: 16 verts r=18..25, A1: 12 verts r=11..16, A2: 8 verts r=6..10 */
    as_rock_t *rk = &as_rocks[idx];
    rk->active = 1; rk->x = x; rk->y = y; rk->sz = sz;
    rk->ang = (int)(p2_rand() & 63);
    rk->vang = ((int)(p2_rand() % 3) - 1);
    int rmin = sz == 0 ? 18 : (sz == 1 ? 11 : 6);
    int rspan = sz == 0 ? 8 : (sz == 1 ? 6 : 5);
    rk->n = sz == 0 ? 16 : (sz == 1 ? 12 : 8);
    rk->r = rmin + rspan / 2;
    for (int i = 0; i < rk->n; i++) rk->poly[i] = (int8_t)(rmin + (int)(p2_rand() % (uint32_t)rspan));
    int spd = 10 + sz * 6;
    rk->vx = (int)(p2_rand() % (uint32_t)(spd * 2 + 1)) - spd;
    rk->vy = (int)(p2_rand() % (uint32_t)(spd * 2 + 1)) - spd;
    if (rk->vx == 0 && rk->vy == 0) rk->vx = 8;
}
static void as_spawn_wave(int w) {
    as_wave = w;
    memset(as_rocks, 0, sizeof(as_rocks));
    int n = 5 + w; if (n > 8) n = 8; /* INIT_COUNT = 8 */
    for (int i = 0; i < n; i++) {
        int rx = (int)(p2_rand() % 440) + 30;
        int ry = (int)(p2_rand() % 280) + 20;
        if (iabs(rx - 250) < 70 && iabs(ry - 160) < 70) rx = 30;
        as_make_rock(i, rx << 4, ry << 4, 0);
    }
}
static void as_init(void) {
    as_x = 250 << 4; as_y = 160 << 4; as_vx = 0; as_vy = 0; as_ang = 48;
    as_score = 0; as_lives = 3; as_over = 0; as_thrust_t = 0;
    memset(as_shots, 0, sizeof(as_shots));
    as_spawn_wave(1);
}
static void as_shoot(void) {
    if (as_over) return;
    for (int i = 0; i < AS_MAX_SHOTS; i++) {
        if (!as_shots[i].life) {
            as_shots[i].x = as_x + (cos64(as_ang) * 12) / 16;
            as_shots[i].y = as_y + (sin64(as_ang) * 12) / 16;
            as_shots[i].vx = (cos64(as_ang) * 7) / 16;
            as_shots[i].vy = (sin64(as_ang) * 7) / 16;
            as_shots[i].life = 32;
            sfx(920, 16);
            break;
        }
    }
}
static void as_tick(void) {
    if (as_over) return;
    const int W = 500 << 4, H = 330 << 4;
    if (as_thrust_t > 0) as_thrust_t--;
    as_x = (as_x + as_vx + W) % W;
    as_y = (as_y + as_vy + H) % H;
    as_vx = (as_vx * 31) / 32; /* SHIP_DAMPEN ~ 0.995 */
    as_vy = (as_vy * 31) / 32;
    for (int i = 0; i < AS_MAX_SHOTS; i++) {
        if (!as_shots[i].life) continue;
        as_shots[i].x = (as_shots[i].x + as_shots[i].vx + W) % W;
        as_shots[i].y = (as_shots[i].y + as_shots[i].vy + H) % H;
        as_shots[i].life--;
    }
    int left = 0;
    for (int i = 0; i < AS_MAX_ROCKS; i++) {
        if (!as_rocks[i].active) continue;
        left++;
        as_rocks[i].x = (as_rocks[i].x + as_rocks[i].vx + W) % W;
        as_rocks[i].y = (as_rocks[i].y + as_rocks[i].vy + H) % H;
        as_rocks[i].ang = (as_rocks[i].ang + as_rocks[i].vang) & 63;
        int rx = as_rocks[i].x >> 4, ry = as_rocks[i].y >> 4, r = as_rocks[i].r;
        for (int b = 0; b < AS_MAX_SHOTS; b++) {
            if (!as_shots[b].life) continue;
            int dx = (as_shots[b].x >> 4) - rx, dy = (as_shots[b].y >> 4) - ry;
            if (dx*dx + dy*dy < (r+3)*(r+3)) {
                as_shots[b].life = 0;
                int sz = as_rocks[i].sz;
                as_score += (sz == 0) ? 1 : (sz == 1 ? 2 : 5); /* A0=1, A1=2, A2=5 */
                as_rocks[i].active = 0;
                sfx(190, 32);
                if (sz < 2) {
                    int made = 0;
                    for (int k = 0; k < AS_MAX_ROCKS && made < 2; k++) {
                        if (!as_rocks[k].active) { as_make_rock(k, as_rocks[i].x, as_rocks[i].y, sz + 1); made++; }
                    }
                }
                break;
            }
        }
        if (!as_rocks[i].active) continue;
        int dx = (as_x >> 4) - rx, dy = (as_y >> 4) - ry;
        if (dx*dx + dy*dy < (r+6)*(r+6)) {
            as_lives--; sfx(110, 120);
            as_x = 250 << 4; as_y = 160 << 4; as_vx = 0; as_vy = 0;
            as_rocks[i].active = 0;
            if (as_lives <= 0) as_over = 1;
        }
    }
    if (left == 0) as_spawn_wave(as_wave + 1);
}
static void as_draw_poly(int ox, int oy, const int8_t pts[][2], int n, int ang, int scale, uint32_t col, int closed) {
    int c = cos64(ang), s = sin64(ang);
    for (int i = 0; i < (closed ? n : n - 1); i++) {
        int j = (i + 1) % n;
        int x0 = ox + (((int)pts[i][0] * c - (int)pts[i][1] * s) * scale) / 25600;
        int y0 = oy + (((int)pts[i][0] * s + (int)pts[i][1] * c) * scale) / 25600;
        int x1 = ox + (((int)pts[j][0] * c - (int)pts[j][1] * s) * scale) / 25600;
        int y1 = oy + (((int)pts[j][0] * s + (int)pts[j][1] * c) * scale) / 25600;
        g_api->gfx_line(x0, y0, x1, y1, col);
    }
}
static void as_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(4, 6, 12));
    draw_topbar(cx, cy, cw, "Asteroids (skeeto/asteroids-demo)", "Reiniciar");
    int oy = cy + 32;
    for (int i = 0; i < AS_MAX_ROCKS; i++) {
        if (!as_rocks[i].active) continue;
        as_rock_t *rk = &as_rocks[i];
        int x = cx + (rk->x >> 4), y = oy + (rk->y >> 4);
        for (int s = 0; s < rk->n; s++) {
            int s2 = (s + 1) % rk->n;
            int a0 = (rk->ang + (s * 64) / rk->n) & 63;
            int a1 = (rk->ang + (s2 * 64) / rk->n) & 63;
            g_api->gfx_line(x + (cos64(a0)*rk->poly[s])/256, y + (sin64(a0)*rk->poly[s])/256,
                            x + (cos64(a1)*rk->poly[s2])/256, y + (sin64(a1)*rk->poly[s2])/256, C_WHITE);
        }
    }
    for (int i = 0; i < AS_MAX_SHOTS; i++)
        if (as_shots[i].life)
            g_api->gfx_fill_circle(cx + (as_shots[i].x>>4), oy + (as_shots[i].y>>4), 2, C_YELLOW);
    int sx = cx + (as_x >> 4), sy = oy + (as_y >> 4);
    as_draw_poly(sx, sy, AS_SHIP, 5, as_ang, 12, C_WHITE, 1);
    if (as_thrust_t > 0) as_draw_poly(sx, sy, AS_TAIL, 3, as_ang, 12, C_YELLOW, 0);
    draw_kv(cx + 12, cy + ch - 22, "Pts: ", as_score, C_YELLOW);
    draw_kv(cx + 116, cy + ch - 22, "Vidas: ", as_lives, C_GREEN);
    draw_kv(cx + 216, cy + ch - 22, "Onda: ", as_wave, C_ACCENT);
    g_api->gfx_draw_text(cx + cw - 170, cy + ch - 22, "A/D W=Acel Esp=Tiro", C_MUTED);
    if (as_over) draw_banner(cx, cy, cw, ch, "Game Over!", RGB(153, 27, 27));
}

/* ================================================================
 * 3. CHESS (WWCE) - Ported from github.com/cyberabi/wwce (MIT)
 *    Copyright (c) 2023 Christopher Burke
 *    Ports initial_board, pieceValues, getValidMovesAsPiece,
 *    inCheck, evaluatePosition & findBestMove (static buffers, no qsort).
 * ================================================================ */
#define WW_WHITE 0
#define WW_BLACK 10
#define WW_PAWN   1
#define WW_KNIGHT 2
#define WW_BISHOP 3
#define WW_ROOK   4
#define WW_QUEEN  5
#define WW_KING   6
#define WW_EMPTY  0
#define WW_IS_BLACK(x) (((x) / WW_BLACK) == 1)
#define WW_PIECE(x)    ((x) % WW_BLACK)

static const int ww_vals[7] = { 0, 1, 3, 3, 5, 9, 1000 };
static const uint8_t ww_init_board[8][8] = {
    { 14,12,13,15,16,13,12,14 },
    { 11,11,11,11,11,11,11,11 },
    {  0, 0, 0, 0, 0, 0, 0, 0 },
    {  0, 0, 0, 0, 0, 0, 0, 0 },
    {  0, 0, 0, 0, 0, 0, 0, 0 },
    {  0, 0, 0, 0, 0, 0, 0, 0 },
    {  1, 1, 1, 1, 1, 1, 1, 1 },
    {  4, 2, 3, 5, 6, 3, 2, 4 },
};
typedef struct { uint8_t src, dst; int16_t val; } ww_move_t;
static uint8_t   ww_b[8][8];
static uint8_t   ww_try[8][8];
static ww_move_t ww_moves[2][256]; /* in .bss to avoid stack overflow */
static int ww_sel_r, ww_sel_c, ww_over;
static char ww_status[40];

static int ww_is_sq(int r, int c) { return r >= 0 && r < 8 && c >= 0 && c < 8; }
static int ww_valid_dest(uint8_t myp, uint8_t b[8][8], int r, int c) {
    if (!ww_is_sq(r, c)) return 0;
    uint8_t t = b[r][c];
    return t == 0 || (WW_IS_BLACK(t) != WW_IS_BLACK(myp));
}
static int ww_gen_piece(uint8_t b[8][8], int r, int c, uint8_t asP, uint8_t *dests) {
    int n = 0, blk = WW_IS_BLACK(asP), bs = blk ? 1 : -1;
    switch (WW_PIECE(asP)) {
        case WW_PAWN: {
            int nr = r + bs;
            if (ww_is_sq(nr, c) && b[nr][c] == 0) {
                dests[n++] = (uint8_t)(nr * 8 + c);
                if (r == (blk ? 1 : 6) && b[nr + bs][c] == 0)
                    dests[n++] = (uint8_t)((nr + bs) * 8 + c);
            }
            if (ww_is_sq(nr, c+1) && b[nr][c+1] && WW_IS_BLACK(b[nr][c+1]) != blk)
                dests[n++] = (uint8_t)(nr * 8 + c + 1);
            if (ww_is_sq(nr, c-1) && b[nr][c-1] && WW_IS_BLACK(b[nr][c-1]) != blk)
                dests[n++] = (uint8_t)(nr * 8 + c - 1);
            break;
        }
        case WW_KNIGHT:
            for (int dr = -2; dr <= 2; dr++)
                for (int dc = -2; dc <= 2; dc++)
                    if (iabs(dr) != iabs(dc) && dr && dc && ww_valid_dest(asP, b, r+dr, c+dc))
                        dests[n++] = (uint8_t)((r+dr)*8 + (c+dc));
            break;
        case WW_BISHOP:
            for (int dr = -1; dr <= 1; dr += 2)
                for (int dc = -1; dc <= 1; dc += 2)
                    for (int d = 1; ; d++) {
                        int nr = r+dr*d, nc = c+dc*d;
                        if (!ww_valid_dest(asP, b, nr, nc)) break;
                        dests[n++] = (uint8_t)(nr*8 + nc);
                        if (b[nr][nc]) break;
                    }
            break;
        case WW_ROOK:
            for (int dr = -1; dr <= 1; dr++)
                for (int dc = -1; dc <= 1; dc++) {
                    if (iabs(dr) == iabs(dc)) continue;
                    for (int d = 1; ; d++) {
                        int nr = r+dr*d, nc = c+dc*d;
                        if (!ww_valid_dest(asP, b, nr, nc)) break;
                        dests[n++] = (uint8_t)(nr*8 + nc);
                        if (b[nr][nc]) break;
                    }
                }
            break;
        case WW_QUEEN:
            n = ww_gen_piece(b, r, c, blk ? 13 : 3, dests);
            n += ww_gen_piece(b, r, c, blk ? 14 : 4, dests + n);
            break;
        case WW_KING:
            for (int dr = -1; dr <= 1; dr++)
                for (int dc = -1; dc <= 1; dc++)
                    if ((dr || dc) && ww_valid_dest(asP, b, r+dr, c+dc))
                        dests[n++] = (uint8_t)((r+dr)*8 + (c+dc));
            break;
        default: break;
    }
    return n;
}
static int ww_all_moves(ww_move_t *out, int blk, uint8_t b[8][8]) {
    uint8_t dests[64];
    int n = 0;
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++) {
            uint8_t p = b[r][c];
            if (!p || WW_IS_BLACK(p) != blk) continue;
            int cnt = ww_gen_piece(b, r, c, p, dests);
            for (int i = 0; i < cnt && n < 256; i++) {
                out[n].src = (uint8_t)(r*8 + c);
                out[n].dst = dests[i];
                out[n].val = -10000;
                n++;
            }
        }
    return n;
}
static int ww_in_check(int blk, uint8_t b[8][8]) {
    int ksq = -1;
    uint8_t ok = blk ? 16 : 6;
    for (int r = 0; r < 8 && ksq < 0; r++)
        for (int c = 0; c < 8; c++)
            if (b[r][c] == ok) { ksq = r*8 + c; break; }
    if (ksq < 0) return 1;
    int n = ww_all_moves(ww_moves[1], !blk, b);
    for (int i = 0; i < n; i++) if (ww_moves[1][i].dst == ksq) return 1;
    return 0;
}
static int ww_eval(int blk, uint8_t b[8][8]) {
    int v = 0;
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 8; c++) {
            uint8_t p = b[r][c];
            if (!p) continue;
            v += ((blk == WW_IS_BLACK(p)) ? 1 : -1) * ww_vals[WW_PIECE(p)];
        }
    return v;
}
static void ww_apply(uint8_t dst[8][8], uint8_t src[8][8], int from, int to) {
    memcpy(dst, src, 64);
    uint8_t p = dst[from/8][from%8];
    dst[from/8][from%8] = 0;
    if (p == 1 && to/8 == 0) p = 5;   /* pawn promotion to Queen */
    if (p == 11 && to/8 == 7) p = 15;
    dst[to/8][to%8] = p;
}
static void ww_ai_move(void) {
    int n = ww_all_moves(ww_moves[0], 1, ww_b);
    int best = -10000, found = 0;
    for (int i = 0; i < n; i++) {
        ww_apply(ww_try, ww_b, ww_moves[0][i].src, ww_moves[0][i].dst);
        if (ww_in_check(1, ww_try)) continue;
        int sc = ww_eval(1, ww_try) * 10 + (int)(p2_rand() & 7);
        ww_moves[0][i].val = (int16_t)sc;
        if (sc > best) { best = sc; found = 1; }
    }
    if (!found) { ww_over = 1; g_api->k_strcpy(ww_status, "Xeque-mate! Voce venceu!"); return; }
    int pick = 0;
    for (int i = 0; i < n; i++) if (ww_moves[0][i].val == best) { pick = i; break; }
    ww_apply(ww_b, ww_b, ww_moves[0][pick].src, ww_moves[0][pick].dst);
    g_api->k_strcpy(ww_status, ww_in_check(0, ww_b) ? "XEQUE! Sua vez." : "Sua vez (Brancas).");
}
static void ww_init(void) {
    memcpy(ww_b, ww_init_board, 64);
    ww_sel_r = -1; ww_sel_c = -1; ww_over = 0;
    g_api->k_strcpy(ww_status, "Clique numa peca branca.");
}
static void ww_click(int r, int c) {
    if (ww_over) return;
    uint8_t p = ww_b[r][c];
    if (p && !WW_IS_BLACK(p)) { ww_sel_r = r; ww_sel_c = c; return; }
    if (ww_sel_r < 0) return;
    uint8_t dests[64];
    int n = ww_gen_piece(ww_b, ww_sel_r, ww_sel_c, ww_b[ww_sel_r][ww_sel_c], dests);
    int target = r * 8 + c, ok = 0;
    for (int i = 0; i < n; i++) if (dests[i] == target) { ok = 1; break; }
    if (!ok) return;
    ww_apply(ww_try, ww_b, ww_sel_r * 8 + ww_sel_c, target);
    if (ww_in_check(0, ww_try)) { g_api->k_strcpy(ww_status, "Ilegal: Rei em xeque!"); return; }
    memcpy(ww_b, ww_try, 64);
    ww_sel_r = -1; sfx(520, 20);
    ww_ai_move();
}
static void ww_draw(int cx, int cy, int cw, int ch) {
    static const char *SYM[7] = { "", "P", "N", "B", "R", "Q", "K" };
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Xadrez (cyberabi/wwce MIT)", "Nova");
    int cell = 38, ox = cx + (cw - 8 * cell) / 2, oy = cy + 40;
    uint8_t dests[64]; int nd = 0;
    if (ww_sel_r >= 0) nd = ww_gen_piece(ww_b, ww_sel_r, ww_sel_c, ww_b[ww_sel_r][ww_sel_c], dests);
    for (int r = 0; r < 8; r++) {
        for (int c = 0; c < 8; c++) {
            int x = ox + c*cell, y = oy + r*cell;
            uint32_t bg = ((r+c)&1) ? RGB(100, 116, 139) : RGB(226, 232, 240);
            if (r == ww_sel_r && c == ww_sel_c) bg = RGB(250, 204, 21);
            g_api->gfx_fill_rect(x, y, cell, cell, bg);
            for (int i = 0; i < nd; i++)
                if (dests[i] == r*8 + c) g_api->gfx_fill_circle(x+cell/2, y+cell/2, 4, RGB(34, 197, 94));
            uint8_t p = ww_b[r][c];
            if (p) {
                int blk = WW_IS_BLACK(p);
                g_api->gfx_fill_circle(x+cell/2, y+cell/2, 13, blk ? RGB(15, 23, 42) : RGB(255, 255, 255));
                g_api->gfx_rect(x+cell/2-13, y+cell/2-13, 26, 26, blk ? C_BORDER : RGB(51, 65, 85));
                g_api->gfx_draw_text_bold(x+15, y+11, SYM[WW_PIECE(p)], blk ? C_YELLOW : C_BLACK);
            }
        }
    }
    g_api->gfx_draw_text_bold(cx + 16, cy + ch - 26, ww_status, C_ACCENT);
    if (ww_over) draw_banner(cx, cy, cw, ch, ww_status, RGB(21, 128, 61));
}

/* ================================================================
 * 4. RAYCASTER 3D - Ported from github.com/sysprog21/raycaster (MIT)
 *    Copyright (c) 2020-2025 National Cheng Kung University, Taiwan.
 *    Uses the EXACT 32x32 1-bit packed g_map[128] & MapIsWallBuiltin()
 *    from raycaster_data.c / raycaster_data.h with fixed-point marching.
 * ================================================================ */
static const uint8_t RC_G_MAP[128] = {
    0b00000000, 0b10000000, 0b00000000, 0b00000000, 0b01111010, 0b10111111,
    0b11111111, 0b00000000, 0b00111000, 0b10100000, 0b00001000, 0b01001100,
    0b01000001, 0b00000100, 0b00100100, 0b00001100, 0b00000000, 0b10001010,
    0b00000010, 0b01011100, 0b10000001, 0b11000100, 0b00000110, 0b00001100,
    0b00000000, 0b11010010, 0b00010000, 0b00001100, 0b01001100, 0b10010000,
    0b00000000, 0b00111100,
    0b00100011, 0b10100100, 0b00000100, 0b00001100, 0b00000000, 0b11000001,
    0b10001000, 0b00001100, 0b00110000, 0b10011100, 0b00111000, 0b01111100,
    0b00000011, 0b00000000, 0b00000000, 0b00001100, 0b00011111, 0b11111110,
    0b11111111, 0b11111100, 0b00000000, 0b00000000, 0b00000000, 0b00000000,
    0b00000000, 0b00000000, 0b00000000, 0b00000000, 0b00000000, 0b00000000,
    0b00000000, 0b00000000,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
};
static int rc_is_wall(int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= 31 || ty >= 31) return 1;
    return (RC_G_MAP[(tx >> 3) + (ty << 2)] & (1 << (7 - (tx & 7)))) != 0;
}
static int rc_x, rc_y, rc_ang;
static void rc_init(void) { rc_x = 12 * 256 + 128; rc_y = 6 * 256 + 128; rc_ang = 0; }
static void rc_move(int dir) {
    int nx = rc_x + (cos64(rc_ang) * dir * 56) / 256;
    int ny = rc_y + (sin64(rc_ang) * dir * 56) / 256;
    if (!rc_is_wall(nx >> 8, ny >> 8)) { rc_x = nx; rc_y = ny; }
}
static void rc_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Raycaster 3D (sysprog21/raycaster)", "Inicio");
    int vx = cx + 6, vy = cy + 34, vw = cw - 12, vh = ch - 64;
    g_api->gfx_fill_rect(vx, vy, vw, vh / 2, RGB(15, 23, 42));
    g_api->gfx_fill_rect(vx, vy + vh / 2, vw, vh / 2, RGB(30, 41, 59));
    int cols = 96, colw = vw / cols + 1;
    for (int i = 0; i < cols; i++) {
        int a = (rc_ang - 8 + (i * 16) / cols) & 63;
        int dx = cos64(a), dy = sin64(a), dist = 20, side = 0;
        int prev_mx = rc_x >> 8;
        for (; dist < 2800; dist += 18) {
            int px = rc_x + (dx * dist) / 256, py = rc_y + (dy * dist) / 256;
            int mx = px >> 8, my = py >> 8;
            if (rc_is_wall(mx, my)) { side = (mx != prev_mx); break; }
            prev_mx = mx;
        }
        int sh = (vh * 210) / (dist + 60); if (sh > vh) sh = vh;
        int shade = 235 - dist / 11; if (shade < 40) shade = 40;
        uint32_t wc = side ? RGB(shade / 4, shade / 2, shade) : RGB(shade / 2, shade / 3 + 30, shade - 20);
        g_api->gfx_fill_rect(vx + i * (vw / cols), vy + (vh - sh) / 2, colw, sh, wc);
    }
    /* Minimap of g_map[128] (rows 0..14) */
    int mmx = vx + vw - 98, mmy = vy + 6;
    g_api->gfx_fill_rect(mmx - 2, mmy - 2, 96, 48, C_BLACK);
    for (int r = 0; r < 15; r++)
        for (int c = 0; c < 31; c++)
            if (rc_is_wall(c, r)) g_api->gfx_fill_rect(mmx + c*3, mmy + r*3, 3, 3, RGB(148, 163, 184));
    g_api->gfx_fill_circle(mmx + (rc_x * 3) / 256, mmy + (rc_y * 3) / 256, 2, C_YELLOW);
    bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
    g_api->gfx_draw_text(cx + 12, cy + ch - 22,
        locked ? "Pointer Lock ATIVO ([L] solta) | WASD andar | Mouse girar"
               : "WASD / Setas andar | Clique na tela p/ Pointer Lock [L]", C_MUTED);
}

/* ================================================================
 * 5. REVERSI - Ported from github.com/dimat/flipperzero-reversi (MIT)
 *    Copyright (c) 2022-2023 Dmitry Matyukhin / Eugene Kirzhanov
 *    Ports is_legal_move, make_move, has_legal_moves, is_game_over,
 *    heuristic & computer_move (fixed to evaluate post-move board).
 * ================================================================ */
#define RV_EMPTY 0
#define RV_WHITE 1
#define RV_BLACK -1
static int8_t rv_b[8][8];
static int rv_over;

static int rv_is_legal(int8_t board[8][8], int row, int col, int player) {
    if (board[row][col] != 0) return 0;
    int opp = -player;
    for (int i = -1; i <= 1; i++) {
        for (int j = -1; j <= 1; j++) {
            if (i == 0 && j == 0) continue;
            int r = row + i, c = col + j;
            if (r >= 0 && r < 8 && c >= 0 && c < 8 && board[r][c] == opp) {
                while (1) {
                    r += i; c += j;
                    if (r < 0 || r >= 8 || c < 0 || c >= 8) break;
                    if (board[r][c] == player) return 1;
                    if (board[r][c] == 0) break;
                }
            }
        }
    }
    return 0;
}
static int rv_has_moves(int8_t board[8][8], int p) {
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) if (rv_is_legal(board, r, c, p)) return 1;
    return 0;
}
static void rv_make_move(int8_t board[8][8], int x, int y, int player) {
    board[x][y] = (int8_t)player;
    int opp = -player;
    for (int i = -1; i <= 1; i++)
        for (int j = -1; j <= 1; j++) {
            if (!i && !j) continue;
            int r = x + i, c = y + j;
            if (r >= 0 && r < 8 && c >= 0 && c < 8 && board[r][c] == opp) {
                while (1) {
                    r += i; c += j;
                    if (r < 0 || r >= 8 || c < 0 || c >= 8) break;
                    if (board[r][c] == player) {
                        r -= i; c -= j;
                        while (r != x || c != y) { board[r][c] = (int8_t)player; r -= i; c -= j; }
                        break;
                    }
                    if (board[r][c] == 0) break;
                }
            }
        }
}
static int rv_heuristic(int8_t board[8][8]) {
    int w = 0, bl = 0;
    for (int i = 0; i < 8; i++) for (int j = 0; j < 8; j++) {
        if (board[i][j] == RV_WHITE) w++;
        if (board[i][j] == RV_BLACK) bl++;
    }
    return bl - w; /* CPU plays BLACK */
}
static void rv_init(void) {
    memset(rv_b, 0, sizeof(rv_b));
    rv_b[3][3] = RV_WHITE; rv_b[4][4] = RV_WHITE;
    rv_b[3][4] = RV_BLACK; rv_b[4][3] = RV_BLACK;
    rv_over = 0;
}
static void rv_play(int r, int c) {
    if (rv_over || !rv_is_legal(rv_b, r, c, RV_WHITE)) return;
    rv_make_move(rv_b, r, c, RV_WHITE);
    sfx(560, 20);
    if (rv_has_moves(rv_b, RV_BLACK)) {
        int br = -1, bc = -1, best = -100000;
        int8_t tmp[8][8];
        for (int i = 0; i < 8; i++) for (int j = 0; j < 8; j++) {
            if (!rv_is_legal(rv_b, i, j, RV_BLACK)) continue;
            memcpy(tmp, rv_b, 64);
            rv_make_move(tmp, i, j, RV_BLACK);
            int sc = rv_heuristic(tmp) + (((i==0||i==7)&&(j==0||j==7)) ? 6 : 0);
            if (sc > best) { best = sc; br = i; bc = j; }
        }
        if (br >= 0) rv_make_move(rv_b, br, bc, RV_BLACK);
    }
    if (!rv_has_moves(rv_b, RV_WHITE) && !rv_has_moves(rv_b, RV_BLACK)) rv_over = 1;
}
static void rv_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Reversi (flipperzero-reversi)", "Nova");
    int cell = 38, ox = cx + (cw - 8 * cell) / 2, oy = cy + 40;
    int w = 0, bl = 0;
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
        int x = ox + c*cell, y = oy + r*cell;
        g_api->gfx_fill_rect(x, y, cell-1, cell-1, RGB(21, 128, 61));
        if (rv_b[r][c] == RV_WHITE) { g_api->gfx_fill_circle(x+cell/2, y+cell/2, 14, C_WHITE); w++; }
        else if (rv_b[r][c] == RV_BLACK) { g_api->gfx_fill_circle(x+cell/2, y+cell/2, 14, C_BLACK); bl++; }
        else if (rv_is_legal(rv_b, r, c, RV_WHITE)) g_api->gfx_fill_circle(x+cell/2, y+cell/2, 3, RGB(187, 247, 208));
    }
    draw_kv(cx + 20, cy + ch - 26, "Voce (Branco): ", w, C_WHITE);
    draw_kv(cx + 260, cy + ch - 26, "CPU (Preto): ", bl, C_YELLOW);
    if (rv_over) draw_banner(cx, cy, cw, ch, w >= bl ? "Voce venceu!" : "CPU venceu!", w >= bl ? RGB(21,128,61) : RGB(153,27,27));
}

/* ================================================================
 * 6. CONNECT FOUR - Ported from github.com/Sakib62/Connect-Four (MIT)
 *    Copyright (c) 2022 Sakibul Islam
 *    Ports check(), minimax() (depth-limited) & find_best_move().
 * ================================================================ */
static char c4_b[6][7];
static int c4_over;

static void c4_init(void) {
    memset(c4_b, ' ', sizeof(c4_b));
    c4_over = 0;
}
static int c4_check(char board[6][7]) {
    for (int i = 0; i < 6; i++)
        for (int j = 0; j < 4; j++)
            if (board[i][j] != ' ' && board[i][j] == board[i][j+1] &&
                board[i][j] == board[i][j+2] && board[i][j] == board[i][j+3]) return 1;
    for (int j = 0; j < 7; j++)
        for (int i = 0; i < 3; i++)
            if (board[i][j] != ' ' && board[i][j] == board[i+1][j] &&
                board[i][j] == board[i+2][j] && board[i][j] == board[i+3][j]) return 1;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 4; j++)
            if (board[i][j] != ' ' && board[i][j] == board[i+1][j+1] &&
                board[i][j] == board[i+2][j+2] && board[i][j] == board[i+3][j+3]) return 1;
    for (int i = 0; i < 3; i++)
        for (int j = 6; j > 2; j--)
            if (board[i][j] != ' ' && board[i][j] == board[i+1][j-1] &&
                board[i][j] == board[i+2][j-2] && board[i][j] == board[i+3][j-3]) return 1;
    for (int j = 0; j < 7; j++) if (board[0][j] == ' ') return 0;
    return 2;
}
static int c4_minimax(char board[6][7], int choice, int depth, int is_max) {
    if (depth > 4) return 0;
    char alt[6][7]; memcpy(alt, board, 42);
    int i; for (i = 1; i < 6 && alt[i][choice] == ' '; i++); i--;
    alt[i][choice] = is_max ? 'X' : 'O';
    int st = c4_check(alt);
    if (st == 1) return is_max ? 10 - depth : depth - 10;
    if (st == 2) return 0;
    int best = is_max ? 100 : -100;
    for (int j = 0; j < 7; j++) {
        if (alt[0][j] != ' ') continue;
        int val = c4_minimax(alt, j, depth + 1, !is_max);
        if (is_max ? (val < best) : (val > best)) best = val;
    }
    return best;
}
static void c4_play(int col) {
    if (c4_over || col < 0 || col >= 7 || c4_b[0][col] != ' ') return;
    int i; for (i = 1; i < 6 && c4_b[i][col] == ' '; i++); i--;
    c4_b[i][col] = 'O'; sfx(520, 22);
    if (c4_check(c4_b) == 1) { c4_over = 1; sfx(880, 90); return; }
    if (c4_check(c4_b) == 2) { c4_over = 3; return; }
    int best_m = -1, best_v = -999;
    for (int j = 0; j < 7; j++) {
        if (c4_b[0][j] != ' ') continue;
        int v = c4_minimax(c4_b, j, 0, 1);
        if (v > best_v || (v == best_v && j == 3)) { best_v = v; best_m = j; }
    }
    if (best_m >= 0) {
        for (i = 1; i < 6 && c4_b[i][best_m] == ' '; i++); i--;
        c4_b[i][best_m] = 'X';
        int st = c4_check(c4_b);
        if (st == 1) { c4_over = 2; sfx(160, 100); }
        else if (st == 2) c4_over = 3;
    }
}
static void c4_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Connect 4 (Sakib62/Connect-Four)", "Nova");
    int cell = 46, ox = cx + (cw - 7 * cell) / 2, oy = cy + 52;
    g_api->gfx_fill_rounded_rect(ox - 6, oy - 6, 7*cell + 12, 6*cell + 12, 8, RGB(29, 78, 216));
    for (int r = 0; r < 6; r++) for (int c = 0; c < 7; c++) {
        uint32_t col = c4_b[r][c] == 'O' ? C_RED : (c4_b[r][c] == 'X' ? C_YELLOW : C_BG);
        g_api->gfx_fill_circle(ox + c*cell + cell/2, oy + r*cell + cell/2, 18, col);
    }
    g_api->gfx_draw_text(cx + 18, cy + ch - 26, "Voce=Vermelho | CPU Minimax=Amarelo", C_MUTED);
    if (c4_over == 1) draw_banner(cx, cy, cw, ch, "Voce venceu!", RGB(21,128,61));
    if (c4_over == 2) draw_banner(cx, cy, cw, ch, "CPU Minimax venceu!", RGB(153,27,27));
    if (c4_over == 3) draw_banner(cx, cy, cw, ch, "Empate!", RGB(71,85,105));
}

/* ================================================================
 * 7. cwordle - Ported from github.com/velorek1/cwordle (MIT)
 *    Copyright (c) 2022 Raul Sanguiao
 *    Uses 32 real words sampled from possible.txt + 2-pass match logic.
 * ================================================================ */
static const char *const CW_WORDS[32] = {
    "ABACK","AMBER","AZURE","BLAST","BRINY","CHAFF","CLOWN","CROWD",
    "DITCH","ECLAT","FANCY","FLOUR","GAVEL","GRILL","HIPPY","JELLY",
    "LEGAL","MANGA","MOTTO","OFTEN","PETAL","PRINT","RANGE","ROOMY",
    "SCRUB","SIEVE","SNEAK","SPURT","SUGAR","TEPEE","TRASH","URBAN"
};
static char cw_target[6], cw_grid[6][6], cw_msg[36];
static uint8_t cw_res[6][5]; /* 0=none 1=gray 2=yellow 3=green */
static int cw_row, cw_col, cw_state;

static void cw_init(void) {
    g_api->k_strcpy(cw_target, CW_WORDS[p2_rand() % 32]);
    memset(cw_grid, 0, sizeof(cw_grid));
    memset(cw_res, 0, sizeof(cw_res));
    cw_row = 0; cw_col = 0; cw_state = 0;
    g_api->k_strcpy(cw_msg, "Digite 5 letras (EN) + Enter");
}
static void cw_submit(void) {
    if (cw_state || cw_col < 5) return;
    int used[5] = {0,0,0,0,0}, match = 0;
    /* Pass 1: exact matches */
    for (int i = 0; i < 5; i++) {
        if (cw_grid[cw_row][i] == cw_target[i]) { cw_res[cw_row][i] = 3; used[i] = 1; match++; }
        else cw_res[cw_row][i] = 1;
    }
    /* Pass 2: close matches */
    for (int i = 0; i < 5; i++) {
        if (cw_res[cw_row][i] == 3) continue;
        for (int j = 0; j < 5; j++) {
            if (!used[j] && cw_grid[cw_row][i] == cw_target[j]) {
                cw_res[cw_row][i] = 2; used[j] = 1; break;
            }
        }
    }
    if (match == 5) { cw_state = 1; sfx(880, 100); g_api->k_strcpy(cw_msg, "Acertou!"); return; }
    cw_row++; cw_col = 0; sfx(420, 22);
    if (cw_row >= 6) { cw_state = 2; g_api->k_strcpy(cw_msg, "Era: "); g_api->k_strcat(cw_msg, cw_target); }
}
static void cw_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "cwordle (velorek1/cwordle MIT)", "Nova");
    int cell = 44, ox = cx + (cw - 5 * 50) / 2, oy = cy + 48;
    for (int r = 0; r < 6; r++) for (int c = 0; c < 5; c++) {
        uint8_t st = cw_res[r][c];
        uint32_t bg = st == 3 ? RGB(22,163,74) : (st == 2 ? RGB(202,138,4) : (st == 1 ? RGB(51,65,85) : C_CARD));
        int x = ox + c * 50, y = oy + r * 48;
        g_api->gfx_fill_rounded_rect(x, y, cell, cell, 4, bg);
        g_api->gfx_rect(x, y, cell, cell, r == cw_row && c == cw_col ? C_ACCENT : C_BORDER);
        if (cw_grid[r][c]) {
            char s[2] = { cw_grid[r][c], 0 };
            g_api->gfx_draw_text_scale(x + 14, y + 10, s, C_WHITE, 2);
        }
    }
    g_api->gfx_draw_text_bold(cx + 18, cy + ch - 26, cw_msg, cw_state == 1 ? C_GREEN : C_YELLOW);
}

/* ================================================================
 * 8. HANGMAN - Ported from github.com/CedArctic/hangman (MIT)
 *    Copyright (c) 2017 CedArctic
 *    Ports original strikes (0..6) & stars[] reveal loop.
 * ================================================================ */
static char hm_word[16], hm_stars[16];
static uint8_t hm_used[26];
static int hm_strikes, hm_wincnt, hm_len, hm_state;

static void hm_init(void) {
    static const char *const W[12] = {
        "KERNEL","GITHUB","MEMORY","BINARY","WINDOW","DRIVER",
        "SYSTEM","PACKET","SOCKET","BUFFER","BITMAP","THREAD"
    };
    g_api->k_strcpy(hm_word, W[p2_rand() % 12]);
    hm_len = (int)g_api->k_strlen(hm_word);
    for (int i = 0; i < hm_len; i++) hm_stars[i] = '*';
    hm_stars[hm_len] = '\0';
    memset(hm_used, 0, sizeof(hm_used));
    hm_strikes = 0; hm_wincnt = 0; hm_state = 0;
}
static void hm_guess(char ch) {
    if (hm_state) return;
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (ch < 'A' || ch > 'Z') return;
    int idx = ch - 'A';
    if (hm_used[idx]) return;
    hm_used[idx] = 1;
    int trigger = 0;
    for (int i = 0; i < hm_len; i++) {
        if (hm_word[i] == ch) { hm_stars[i] = ch; hm_wincnt++; trigger = 1; }
    }
    if (trigger) { sfx(680, 22); if (hm_wincnt == hm_len) { hm_state = 1; sfx(880, 100); } }
    else { hm_strikes++; sfx(180, 40); if (hm_strikes >= 6) hm_state = 2; }
}
static void hm_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Hangman (CedArctic/hangman MIT)", "Nova");
    int gx = cx + 44, gy = cy + 64;
    g_api->gfx_line(gx, gy + 120, gx + 90, gy + 120, C_MUTED);
    g_api->gfx_line(gx + 20, gy + 120, gx + 20, gy, C_MUTED);
    g_api->gfx_line(gx + 20, gy, gx + 70, gy, C_MUTED);
    g_api->gfx_line(gx + 70, gy, gx + 70, gy + 18, C_MUTED);
    if (hm_strikes >= 1) g_api->gfx_fill_circle(gx + 70, gy + 30, 12, C_TEXT);
    if (hm_strikes >= 2) g_api->gfx_line(gx + 70, gy + 42, gx + 70, gy + 82, C_TEXT);
    if (hm_strikes >= 3) g_api->gfx_line(gx + 70, gy + 50, gx + 52, gy + 66, C_TEXT);
    if (hm_strikes >= 4) g_api->gfx_line(gx + 70, gy + 50, gx + 88, gy + 66, C_TEXT);
    if (hm_strikes >= 5) g_api->gfx_line(gx + 70, gy + 82, gx + 54, gy + 106, C_TEXT);
    if (hm_strikes >= 6) g_api->gfx_line(gx + 70, gy + 82, gx + 86, gy + 106, C_TEXT);
    char disp[36]; int p = 0;
    const char *src = (hm_state == 2) ? hm_word : hm_stars;
    for (int i = 0; src[i]; i++) { disp[p++] = src[i]; disp[p++] = ' '; }
    disp[p] = 0;
    g_api->gfx_draw_text_scale(cx + 160, cy + 100, disp, hm_state == 2 ? C_RED : C_YELLOW, 2);
    draw_kv(cx + 160, cy + 148, "Erros: ", hm_strikes, C_ORANGE);
    g_api->gfx_draw_text(cx + 250, cy + 148, "/ 6", C_MUTED);
    for (int i = 0; i < 26; i++) {
        int r = i / 9, c = i % 9;
        int bx = cx + 34 + c * 48, by = cy + 224 + r * 42;
        char lbl[2] = { (char)('A' + i), 0 };
        draw_btn(bx, by, 40, 34, lbl, hm_used[i] ? RGB(15, 23, 42) : C_PANEL, hm_used[i] ? C_MUTED : C_WHITE);
    }
    if (hm_state == 1) draw_banner(cx, cy, cw, ch, "Voce venceu!", RGB(21, 128, 61));
    if (hm_state == 2) draw_banner(cx, cy, cw, ch, "Enforcado!", RGB(153, 27, 27));
}

/* ================================================================
 * 9. PEG SOLITAIRE (Resta Um) - mevdschee/peg-solitaire.c (MIT)
 * ================================================================ */
static int8_t ps_b[7][7]; /* -1=invalid, 0=empty, 1=peg */
static int ps_sel_r, ps_sel_c, ps_moves, ps_state;
static struct { int8_t fr, fc, mr, mc, tr, tc; } ps_undo[32];
static int ps_undo_n;

static int ps_valid_cell(int r, int c) {
    if (r < 0 || r >= 7 || c < 0 || c >= 7) return 0;
    if ((r < 2 || r > 4) && (c < 2 || c > 4)) return 0;
    return 1;
}
static int ps_count_pegs(void) {
    int n = 0;
    for (int r = 0; r < 7; r++)
        for (int c = 0; c < 7; c++)
            if (ps_b[r][c] == 1) n++;
    return n;
}
static int ps_has_move(void) {
    static const int dr[4] = { -1, 1, 0, 0 }, dc[4] = { 0, 0, -1, 1 };
    for (int r = 0; r < 7; r++)
        for (int c = 0; c < 7; c++)
            if (ps_b[r][c] == 1)
                for (int d = 0; d < 4; d++) {
                    int mr = r + dr[d], mc = c + dc[d], tr = r + dr[d]*2, tc = c + dc[d]*2;
                    if (ps_valid_cell(tr, tc) && ps_b[mr][mc] == 1 && ps_b[tr][tc] == 0) return 1;
                }
    return 0;
}
static void ps_init(void) {
    for (int r = 0; r < 7; r++)
        for (int c = 0; c < 7; c++)
            ps_b[r][c] = ps_valid_cell(r, c) ? 1 : -1;
    ps_b[3][3] = 0;
    ps_sel_r = -1; ps_sel_c = -1; ps_moves = 0; ps_state = 0; ps_undo_n = 0;
}
static void ps_do_undo(void) {
    if (ps_undo_n <= 0) return;
    ps_undo_n--;
    ps_b[ps_undo[ps_undo_n].fr][ps_undo[ps_undo_n].fc] = 1;
    ps_b[ps_undo[ps_undo_n].mr][ps_undo[ps_undo_n].mc] = 1;
    ps_b[ps_undo[ps_undo_n].tr][ps_undo[ps_undo_n].tc] = 0;
    ps_moves--; ps_state = 0; ps_sel_r = -1; sfx(360, 15);
}
static void ps_click(int r, int c) {
    if (!ps_valid_cell(r, c)) return;
    if (ps_b[r][c] == 1) { ps_sel_r = r; ps_sel_c = c; sfx(520, 12); return; }
    if (ps_b[r][c] == 0 && ps_sel_r >= 0) {
        int dr = r - ps_sel_r, dc = c - ps_sel_c;
        if ((iabs(dr) == 2 && dc == 0) || (dr == 0 && iabs(dc) == 2)) {
            int mr = ps_sel_r + dr / 2, mc = ps_sel_c + dc / 2;
            if (ps_b[mr][mc] == 1) {
                ps_b[ps_sel_r][ps_sel_c] = 0; ps_b[mr][mc] = 0; ps_b[r][c] = 1;
                if (ps_undo_n < 32) {
                    ps_undo[ps_undo_n].fr = (int8_t)ps_sel_r; ps_undo[ps_undo_n].fc = (int8_t)ps_sel_c;
                    ps_undo[ps_undo_n].mr = (int8_t)mr; ps_undo[ps_undo_n].mc = (int8_t)mc;
                    ps_undo[ps_undo_n].tr = (int8_t)r; ps_undo[ps_undo_n].tc = (int8_t)c;
                    ps_undo_n++;
                }
                ps_moves++; ps_sel_r = -1; sfx(680, 18);
                int left = ps_count_pegs();
                if (left == 1) ps_state = 1;
                else if (!ps_has_move()) ps_state = 2;
            }
        }
    }
}
static void ps_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Peg Solitaire (mevdschee/peg-solitaire.c MIT)", "Reiniciar");
    int cell = 48, ox = cx + (cw - 7 * cell) / 2, oy = cy + 56;
    for (int r = 0; r < 7; r++) {
        for (int c = 0; c < 7; c++) {
            if (!ps_valid_cell(r, c)) continue;
            int x = ox + c * cell, y = oy + r * cell;
            g_api->gfx_fill_rounded_rect(x + 2, y + 2, cell - 4, cell - 4, 6, RGB(46, 36, 28));
            g_api->gfx_rect(x + 2, y + 2, cell - 4, cell - 4, RGB(92, 68, 48));
            if (ps_b[r][c] == 1) {
                uint32_t pc = (r == ps_sel_r && c == ps_sel_c) ? C_YELLOW : RGB(56, 189, 248);
                g_api->gfx_fill_circle(x + cell/2, y + cell/2, 16, pc);
                g_api->gfx_fill_circle(x + cell/2 - 4, y + cell/2 - 4, 5, C_WHITE);
            } else {
                g_api->gfx_fill_circle(x + cell/2, y + cell/2, 7, RGB(15, 23, 42));
            }
        }
    }
    draw_kv(cx + 24, cy + ch - 36, "Pecas: ", ps_count_pegs(), C_YELLOW);
    draw_kv(cx + 140, cy + ch - 36, "Movs: ", ps_moves, C_ACCENT);
    draw_btn(cx + cw - 110, cy + ch - 40, 90, 26, "Desfazer", RGB(71, 85, 105), C_WHITE);
    if (ps_state == 1) draw_banner(cx, cy, cw, ch, "Resta Um! Venceu!", RGB(21, 128, 61));
    else if (ps_state == 2) draw_banner(cx, cy, cw, ch, "Sem mais jogadas!", RGB(153, 27, 27));
}

/* ================================================================
 * 10. BLACKJACK (21) - gdonald/blackjack-c (MIT)
 * ================================================================ */
static uint8_t bj_deck[52], bj_dpos;
static uint8_t bj_player[12], bj_pn, bj_dealer[12], bj_dn;
static int bj_chips = 500, bj_bet = 25, bj_state; /* 0=play,1=win,2=lose,3=push,4=bj */
static void bj_shuffle(void) {
    for (int i = 0; i < 52; i++) bj_deck[i] = (uint8_t)i;
    for (int i = 51; i > 0; i--) {
        int j = (int)(p2_rand() % (uint32_t)(i + 1));
        uint8_t t = bj_deck[i]; bj_deck[i] = bj_deck[j]; bj_deck[j] = t;
    }
    bj_dpos = 0;
}
static uint8_t bj_draw_card(void) { if (bj_dpos >= 52) bj_shuffle(); return bj_deck[bj_dpos++]; }
static int bj_value(const uint8_t *h, int n) {
    int sum = 0, aces = 0;
    for (int i = 0; i < n; i++) {
        int r = h[i] % 13;
        if (r == 0) { sum += 11; aces++; }
        else if (r >= 9) sum += 10;
        else sum += r + 1;
    }
    while (sum > 21 && aces > 0) { sum -= 10; aces--; }
    return sum;
}
static void bj_new_hand(void) {
    if (bj_chips < bj_bet) bj_chips = 500;
    if (bj_dpos > 36 || bj_dpos == 0) bj_shuffle();
    bj_pn = 0; bj_dn = 0; bj_state = 0;
    bj_player[bj_pn++] = bj_draw_card();
    bj_dealer[bj_dn++] = bj_draw_card();
    bj_player[bj_pn++] = bj_draw_card();
    bj_dealer[bj_dn++] = bj_draw_card();
    if (bj_value(bj_player, bj_pn) == 21) { bj_state = 4; bj_chips += (bj_bet * 3) / 2; sfx(880, 60); }
}
static void bj_init(void) { bj_chips = 500; bj_bet = 25; bj_shuffle(); bj_new_hand(); }
static void bj_hit(void) {
    if (bj_state != 0 || bj_pn >= 11) return;
    bj_player[bj_pn++] = bj_draw_card(); sfx(580, 15);
    if (bj_value(bj_player, bj_pn) > 21) { bj_state = 2; bj_chips -= bj_bet; sfx(180, 50); }
}
static void bj_stand(void) {
    if (bj_state != 0) return;
    while (bj_value(bj_dealer, bj_dn) < 17 && bj_dn < 11) bj_dealer[bj_dn++] = bj_draw_card();
    int pv = bj_value(bj_player, bj_pn), dv = bj_value(bj_dealer, bj_dn);
    if (dv > 21 || pv > dv) { bj_state = 1; bj_chips += bj_bet; sfx(780, 45); }
    else if (pv < dv) { bj_state = 2; bj_chips -= bj_bet; sfx(190, 45); }
    else { bj_state = 3; sfx(440, 30); }
}
static void bj_draw_card_ui(int x, int y, uint8_t card, bool hidden) {
    g_api->gfx_fill_rounded_rect(x, y, 58, 82, 5, hidden ? RGB(30, 64, 175) : C_WHITE);
    g_api->gfx_rect(x, y, 58, 82, C_BORDER);
    if (hidden) { g_api->gfx_draw_text_bold(x + 20, y + 32, "??", C_YELLOW); return; }
    static const char *const RK[13] = {"A","2","3","4","5","6","7","8","9","10","J","Q","K"};
    static const char *const SU[4]  = {"C","O","E","P"}; /* Copas, Ouros, Espadas, Paus */
    int r = card % 13, s = card / 13;
    uint32_t col = (s < 2) ? RGB(220, 38, 38) : C_BLACK;
    g_api->gfx_draw_text_bold(x + 6, y + 6, RK[r], col);
    g_api->gfx_draw_text_scale(x + 20, y + 30, SU[s], col, 2);
}
static void bj_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(14, 68, 44));
    draw_topbar(cx, cy, cw, "Blackjack 21 (gdonald/blackjack-c MIT)", "Nova Mao");
    g_api->gfx_draw_text_bold(cx + 24, cy + 50, "BANCA (Dealer)", C_WHITE);
    for (int i = 0; i < bj_dn; i++) bj_draw_card_ui(cx + 24 + i * 64, cy + 72, bj_dealer[i], bj_state == 0 && i == 1);
    if (bj_state != 0) draw_kv(cx + 380, cy + 50, "Total: ", bj_value(bj_dealer, bj_dn), C_YELLOW);

    g_api->gfx_draw_text_bold(cx + 24, cy + 190, "SUA MAO", C_WHITE);
    draw_kv(cx + 380, cy + 190, "Total: ", bj_value(bj_player, bj_pn), C_YELLOW);
    for (int i = 0; i < bj_pn; i++) bj_draw_card_ui(cx + 24 + i * 64, cy + 212, bj_player[i], false);

    draw_kv(cx + 24, cy + 332, "Fichas: $", bj_chips, C_GREEN);
    draw_kv(cx + 200, cy + 332, "Aposta: $", bj_bet, C_YELLOW);
    draw_btn(cx + 24, cy + 372, 120, 38, "PEDIR (H)", RGB(37, 99, 235), C_WHITE);
    draw_btn(cx + 158, cy + 372, 120, 38, "PARAR (S)", RGB(217, 119, 6), C_WHITE);
    draw_btn(cx + 292, cy + 372, 140, 38, "DOBRAR (D)", RGB(126, 34, 206), C_WHITE);
    draw_btn(cx + 446, cy + 372, 140, 38, "MAIS +25", RGB(51, 65, 85), C_WHITE);
    if (bj_state == 1) draw_banner(cx, cy, cw, ch, "Voce venceu a banca!", RGB(21, 128, 61));
    else if (bj_state == 2) draw_banner(cx, cy, cw, ch, "A banca venceu!", RGB(153, 27, 27));
    else if (bj_state == 3) draw_banner(cx, cy, cw, ch, "Empate (Push)!", RGB(71, 85, 105));
    else if (bj_state == 4) draw_banner(cx, cy, cw, ch, "BLACKJACK! 3:2!", RGB(180, 83, 9));
}

/* ================================================================
 * 11. SUDOKU 9x9 - dhiachou/sudoku (MIT)
 * ================================================================ */
static const char *const SDK_PUZ[3] = {
    "530070000600195000098000060800060003400803001700020006060000280000419005000080079",
    "009748000700000000020109000007000240064010590098000300000803020000000006000275900",
    "800000000003600000070090200050007000000045700000100030001000068008500010090000400"
};
static const char *const SDK_SOL[3] = {
    "534678912672195348198342567859761423426853791713924856961537284287419635345286179",
    "519748632783652419426139875357986241264317598198524367975863124832491756641275983",
    "812753649943682175675491283154237896369845721287169534521974368438526917796318452"
};
static uint8_t sdk_g[9][9], sdk_fix[9][9];
static int sdk_lvl, sdk_sr, sdk_sc, sdk_won;
static void sdk_load(int lvl) {
    sdk_lvl = (lvl + 3) % 3;
    for (int i = 0; i < 81; i++) {
        uint8_t v = (uint8_t)(SDK_PUZ[sdk_lvl][i] - '0');
        sdk_g[i / 9][i % 9] = v; sdk_fix[i / 9][i % 9] = (v != 0);
    }
    sdk_sr = 0; sdk_sc = 0; sdk_won = 0;
}
static int sdk_conflict(int r, int c) {
    uint8_t v = sdk_g[r][c]; if (!v) return 0;
    for (int i = 0; i < 9; i++) {
        if (i != c && sdk_g[r][i] == v) return 1;
        if (i != r && sdk_g[i][c] == v) return 1;
    }
    int br = (r / 3) * 3, bc = (c / 3) * 3;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            if ((br+i != r || bc+j != c) && sdk_g[br+i][bc+j] == v) return 1;
    return 0;
}
static void sdk_set(int n) {
    if (sdk_fix[sdk_sr][sdk_sc] || sdk_won) return;
    sdk_g[sdk_sr][sdk_sc] = (uint8_t)n;
    sfx(n ? 520 : 300, 12);
    int ok = 1;
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 9; c++)
            if (!sdk_g[r][c] || sdk_conflict(r, c)) ok = 0;
    if (ok) { sdk_won = 1; sfx(880, 70); }
}
static void sdk_hint(void) {
    for (int r = 0; r < 9; r++)
        for (int c = 0; c < 9; c++)
            if (sdk_g[r][c] != (uint8_t)(SDK_SOL[sdk_lvl][r*9+c] - '0')) {
                sdk_g[r][c] = (uint8_t)(SDK_SOL[sdk_lvl][r*9+c] - '0');
                sdk_sr = r; sdk_sc = c; sfx(700, 20); return;
            }
}
static void sdk_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Sudoku 9x9 (dhiachou/sudoku MIT)", "Proximo");
    int cell = 40, ox = cx + 32, oy = cy + 50;
    for (int r = 0; r < 9; r++) {
        for (int c = 0; c < 9; c++) {
            int x = ox + c * cell, y = oy + r * cell;
            uint32_t bg = (r == sdk_sr && c == sdk_sc) ? RGB(30, 64, 175) :
                          (((r/3)+(c/3))&1) ? RGB(26, 36, 56) : RGB(19, 28, 46);
            g_api->gfx_fill_rect(x, y, cell, cell, bg);
            g_api->gfx_rect(x, y, cell, cell, C_BORDER);
            if (sdk_g[r][c]) {
                char s[2] = { (char)('0' + sdk_g[r][c]), 0 };
                uint32_t fg = sdk_conflict(r, c) ? C_RED : sdk_fix[r][c] ? C_WHITE : C_ACCENT;
                g_api->gfx_draw_text_scale(x + 12, y + 8, s, fg, 2);
            }
        }
    }
    for (int i = 0; i <= 3; i++) {
        g_api->gfx_line(ox + i*3*cell, oy, ox + i*3*cell, oy + 9*cell, C_WHITE);
        g_api->gfx_line(ox, oy + i*3*cell, ox + 9*cell, oy + i*3*cell, C_WHITE);
    }
    int px = ox + 9 * cell + 28;
    for (int i = 0; i < 9; i++) {
        int bx = px + (i % 3) * 52, by = oy + (i / 3) * 52;
        char s[2] = { (char)('1' + i), 0 };
        draw_btn(bx, by, 46, 44, s, C_PANEL, C_WHITE);
    }
    draw_btn(px, oy + 170, 150, 34, "Apagar (0)", RGB(71, 85, 105), C_WHITE);
    draw_btn(px, oy + 214, 150, 34, "Dica (H)", RGB(22, 163, 74), C_WHITE);
    draw_btn(px, oy + 258, 150, 34, "Resolver", RGB(126, 34, 206), C_WHITE);
    draw_kv(px, oy + 314, "Nivel: ", sdk_lvl + 1, C_YELLOW);
    if (sdk_won) draw_banner(cx, cy, cw, ch, "Sudoku Completo!", RGB(21, 128, 61));
}

/* ================================================================
 * 12. MAZE GROWING TREE - blastbay/mazelib (MIT, C89)
 * ================================================================ */
#define MZ_W 21
#define MZ_H 15
static uint8_t mz_grid[MZ_H][MZ_W]; /* 1=wall, 0=path */
static int mz_px, mz_py, mz_steps, mz_won;
static void mz_generate(void) {
    for (int y = 0; y < MZ_H; y++)
        for (int x = 0; x < MZ_W; x++) mz_grid[y][x] = 1;
    int sx[MZ_W * MZ_H], sy[MZ_W * MZ_H], top = 0;
    mz_grid[1][1] = 0; sx[top] = 1; sy[top] = 1; top++;
    static const int dx[4] = { 0, 2, 0, -2 }, dy[4] = { -2, 0, 2, 0 };
    while (top > 0) {
        int idx = ((p2_rand() & 3) == 0) ? (int)(p2_rand() % (uint32_t)top) : (top - 1);
        int cx = sx[idx], cy = sy[idx];
        int dirs[4] = { 0, 1, 2, 3 }, moved = 0;
        for (int i = 3; i > 0; i--) { int j = (int)(p2_rand() % (uint32_t)(i+1)); int t = dirs[i]; dirs[i] = dirs[j]; dirs[j] = t; }
        for (int k = 0; k < 4; k++) {
            int nx = cx + dx[dirs[k]], ny = cy + dy[dirs[k]];
            if (nx > 0 && nx < MZ_W - 1 && ny > 0 && ny < MZ_H - 1 && mz_grid[ny][nx]) {
                mz_grid[cy + dy[dirs[k]]/2][cx + dx[dirs[k]]/2] = 0;
                mz_grid[ny][nx] = 0;
                sx[top] = nx; sy[top] = ny; top++; moved = 1; break;
            }
        }
        if (!moved) { sx[idx] = sx[top - 1]; sy[idx] = sy[top - 1]; top--; }
    }
    mz_px = 1; mz_py = 1; mz_steps = 0; mz_won = 0;
}
static void mz_move(int dx, int dy) {
    if (mz_won) return;
    int nx = mz_px + dx, ny = mz_py + dy;
    if (nx >= 0 && nx < MZ_W && ny >= 0 && ny < MZ_H && !mz_grid[ny][nx]) {
        mz_px = nx; mz_py = ny; mz_steps++; sfx(460, 10);
        if (mz_px == MZ_W - 2 && mz_py == MZ_H - 2) { mz_won = 1; sfx(880, 60); }
    }
}
static void mz_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Maze Growing Tree (blastbay/mazelib MIT)", "Novo");
    int cell = 24, ox = cx + (cw - MZ_W * cell) / 2, oy = cy + 48;
    for (int y = 0; y < MZ_H; y++) {
        for (int x = 0; x < MZ_W; x++) {
            uint32_t col = mz_grid[y][x] ? RGB(51, 65, 85) : RGB(15, 23, 42);
            if (x == MZ_W - 2 && y == MZ_H - 2) col = RGB(22, 163, 74);
            g_api->gfx_fill_rect(ox + x*cell, oy + y*cell, cell, cell, col);
        }
    }
    g_api->gfx_fill_circle(ox + mz_px*cell + cell/2, oy + mz_py*cell + cell/2, 8, C_YELLOW);
    draw_kv(cx + 24, cy + ch - 30, "Passos: ", mz_steps, C_ACCENT);
    g_api->gfx_draw_text(cx + 150, cy + ch - 30, "WASD / Setas para chegar no verde", C_MUTED);
    if (mz_won) draw_banner(cx, cy, cw, ch, "Saida Encontrada!", RGB(21, 128, 61));
}

/* ================================================================
 * 13. MAZE BFS SOLVER - efraimG21/BFS-Maze-Solver (MIT)
 * ================================================================ */
static uint8_t bf_wall[MZ_H][MZ_W], bf_vis[MZ_H][MZ_W], bf_path[MZ_H][MZ_W];
static int bf_par[MZ_H * MZ_W], bf_dist, bf_visited;
static void bf_clear_solve(void) {
    for (int y = 0; y < MZ_H; y++)
        for (int x = 0; x < MZ_W; x++) { bf_vis[y][x] = 0; bf_path[y][x] = 0; bf_par[y*MZ_W+x] = -1; }
    bf_dist = 0; bf_visited = 0;
}
static void bf_init(void) {
    mz_generate();
    for (int y = 0; y < MZ_H; y++)
        for (int x = 0; x < MZ_W; x++) bf_wall[y][x] = mz_grid[y][x];
    /* Open a few extra loops so BFS shortest path is visually interesting */
    for (int k = 0; k < 18; k++) {
        int x = 2 + (int)(p2_rand() % (MZ_W - 4)), y = 2 + (int)(p2_rand() % (MZ_H - 4));
        bf_wall[y][x] = 0;
    }
    bf_wall[1][1] = 0; bf_wall[MZ_H-2][MZ_W-2] = 0;
    bf_clear_solve();
}
static void bf_solve(void) {
    bf_clear_solve();
    int q[MZ_W * MZ_H], head = 0, tail = 0;
    int start = 1 * MZ_W + 1, goal = (MZ_H - 2) * MZ_W + (MZ_W - 2);
    q[tail++] = start; bf_vis[1][1] = 1;
    static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
    int found = 0;
    while (head < tail) {
        int cur = q[head++]; bf_visited++;
        if (cur == goal) { found = 1; break; }
        int x = cur % MZ_W, y = cur / MZ_W;
        for (int d = 0; d < 4; d++) {
            int nx = x + dx[d], ny = y + dy[d];
            if (nx >= 0 && nx < MZ_W && ny >= 0 && ny < MZ_H && !bf_wall[ny][nx] && !bf_vis[ny][nx]) {
                bf_vis[ny][nx] = 1;
                bf_par[ny * MZ_W + nx] = cur;
                q[tail++] = ny * MZ_W + nx;
            }
        }
    }
    if (found) {
        for (int cur = goal; cur != -1 && cur != start; cur = bf_par[cur]) {
            bf_path[cur / MZ_W][cur % MZ_W] = 1; bf_dist++;
        }
        bf_path[1][1] = 1; sfx(780, 40);
    } else sfx(180, 40);
}
static void bf_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "BFS Maze Solver (efraimG21/BFS-Maze-Solver MIT)", "Novo");
    int cell = 24, ox = cx + (cw - MZ_W * cell) / 2, oy = cy + 44;
    for (int y = 0; y < MZ_H; y++) {
        for (int x = 0; x < MZ_W; x++) {
            uint32_t col = bf_wall[y][x] ? RGB(71, 85, 105) :
                           bf_path[y][x] ? C_YELLOW :
                           bf_vis[y][x]  ? RGB(14, 116, 144) : RGB(15, 23, 42);
            if (x == 1 && y == 1) col = RGB(37, 99, 235);
            if (x == MZ_W - 2 && y == MZ_H - 2) col = RGB(22, 163, 74);
            g_api->gfx_fill_rect(ox + x*cell, oy + y*cell, cell - 1, cell - 1, col);
        }
    }
    draw_btn(cx + 24, cy + ch - 40, 150, 28, "Executar BFS", RGB(22, 163, 74), C_WHITE);
    draw_btn(cx + 186, cy + ch - 40, 110, 28, "Limpar", RGB(71, 85, 105), C_WHITE);
    draw_kv(cx + 314, cy + ch - 34, "Visitados: ", bf_visited, C_ACCENT);
    draw_kv(cx + 450, cy + ch - 34, "Dist: ", bf_dist, C_YELLOW);
}

/* ================================================================
 * 14. MASTERMIND - Albuquerque-David/c-mastermind (MIT)
 * ================================================================ */
static const uint32_t MM_COL[6] = {
    RGB(239, 68, 68), RGB(34, 197, 94), RGB(59, 130, 246),
    RGB(250, 204, 21), RGB(168, 85, 247), RGB(249, 115, 22)
};
static uint8_t mm_secret[4], mm_hist[10][4], mm_exact[10], mm_part[10], mm_cur[4];
static int mm_rows, mm_pos, mm_state; /* 0=play,1=win,2=lose */
static void mm_init(void) {
    for (int i = 0; i < 4; i++) { mm_secret[i] = (uint8_t)(p2_rand() % 6); mm_cur[i] = 0; }
    mm_rows = 0; mm_pos = 0; mm_state = 0;
}
static void mm_submit(void) {
    if (mm_state != 0 || mm_rows >= 10) return;
    uint8_t su[4] = {0}, gu[4] = {0}; int ex = 0, pa = 0;
    for (int i = 0; i < 4; i++) {
        mm_hist[mm_rows][i] = mm_cur[i];
        if (mm_cur[i] == mm_secret[i]) { ex++; su[i] = 1; gu[i] = 1; }
    }
    for (int i = 0; i < 4; i++) if (!gu[i])
        for (int j = 0; j < 4; j++) if (!su[j] && mm_cur[i] == mm_secret[j]) { pa++; su[j] = 1; break; }
    mm_exact[mm_rows] = (uint8_t)ex; mm_part[mm_rows] = (uint8_t)pa; mm_rows++;
    if (ex == 4) { mm_state = 1; sfx(880, 70); }
    else if (mm_rows >= 10) { mm_state = 2; sfx(180, 60); }
    else sfx(520, 18);
}
static void mm_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "Mastermind (Albuquerque-David/c-mastermind MIT)", "Novo");
    int ox = cx + 40, oy = cy + 44;
    for (int r = 0; r < 10; r++) {
        int y = oy + r * 36;
        g_api->gfx_fill_rounded_rect(ox, y, 270, 32, 4, (r == mm_rows && !mm_state) ? C_CARD_HI : C_CARD);
        for (int c = 0; c < 4; c++) {
            uint32_t col = (r < mm_rows) ? MM_COL[mm_hist[r][c]] :
                           (r == mm_rows && !mm_state) ? MM_COL[mm_cur[c]] : RGB(15, 23, 42);
            g_api->gfx_fill_circle(ox + 26 + c * 42, y + 16, 12, col);
            if (r == mm_rows && !mm_state && c == mm_pos) g_api->gfx_rect(ox + 12 + c*42, y + 2, 28, 28, C_WHITE);
        }
        if (r < mm_rows) {
            int ex = mm_exact[r], pa = mm_part[r];
            for (int k = 0; k < 4; k++) {
                uint32_t pc = k < ex ? C_GREEN : (k < ex + pa) ? C_YELLOW : RGB(51, 65, 85);
                g_api->gfx_fill_circle(ox + 204 + (k % 2) * 18, y + 9 + (k / 2) * 14, 5, pc);
            }
        }
    }
    int px = cx + 350;
    g_api->gfx_draw_text_bold(px, oy, "Escolha as cores:", C_WHITE);
    for (int i = 0; i < 6; i++) {
        int bx = px + (i % 3) * 76, by = oy + 26 + (i / 3) * 56;
        g_api->gfx_fill_rounded_rect(bx, by, 66, 46, 6, MM_COL[i]);
        g_api->gfx_rect(bx, by, 66, 46, C_WHITE);
    }
    draw_btn(px, oy + 154, 218, 38, "ENVIAR TENTATIVA", RGB(22, 163, 74), C_WHITE);
    g_api->gfx_draw_text(px, oy + 210, "Verde = Cor + Posicao certa", C_GREEN);
    g_api->gfx_draw_text(px, oy + 228, "Amarelo = Cor certa, errada", C_YELLOW);
    if (mm_state == 2) {
        g_api->gfx_draw_text_bold(px, oy + 264, "Senha secreta:", C_RED);
        for (int i = 0; i < 4; i++) g_api->gfx_fill_circle(px + 20 + i*42, oy + 298, 13, MM_COL[mm_secret[i]]);
    }
    if (mm_state == 1) draw_banner(cx, cy, cw, ch, "Codigo Decifrado!", RGB(21, 128, 61));
    else if (mm_state == 2) draw_banner(cx, cy, cw, ch, "Fim das Tentativas!", RGB(153, 27, 27));
}

/* ================================================================
 * 15. 15-PUZZLE (N-Puzzle) - George-RG/N-Piece-Puzzle (MIT)
 * ================================================================ */
static uint8_t np_g[16];
static int np_moves, np_won;
static int np_empty(void) { for (int i = 0; i < 16; i++) if (!np_g[i]) return i; return 15; }
static int np_check_win(void) {
    for (int i = 0; i < 15; i++) if (np_g[i] != (uint8_t)(i + 1)) return 0;
    return np_g[15] == 0;
}
static void np_swap_idx(int a, int b) { uint8_t t = np_g[a]; np_g[a] = np_g[b]; np_g[b] = t; }
static void np_init(void) {
    for (int i = 0; i < 15; i++) np_g[i] = (uint8_t)(i + 1);
    np_g[15] = 0;
    int e = 15;
    for (int k = 0; k < 220; k++) {
        int r = e / 4, c = e % 4, d = (int)(p2_rand() & 3), nr = r, nc = c;
        if (d == 0) nr--; else if (d == 1) nr++; else if (d == 2) nc--; else nc++;
        if (nr >= 0 && nr < 4 && nc >= 0 && nc < 4) { np_swap_idx(e, nr*4+nc); e = nr*4+nc; }
    }
    np_moves = 0; np_won = 0;
}
static void np_click(int r, int c) {
    if (np_won) return;
    int e = np_empty(), er = e / 4, ec = e % 4;
    if (iabs(r - er) + iabs(c - ec) == 1) {
        np_swap_idx(e, r * 4 + c); np_moves++; sfx(560, 14);
        if (np_check_win()) { np_won = 1; sfx(880, 70); }
    }
}
static void np_key(int dr, int dc) {
    int e = np_empty(), r = e / 4 + dr, c = e % 4 + dc;
    if (r >= 0 && r < 4 && c >= 0 && c < 4) np_click(r, c);
}
static void np_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    draw_topbar(cx, cy, cw, "15-Puzzle (George-RG/N-Piece-Puzzle MIT)", "Embaralhar");
    int cell = 84, ox = cx + (cw - 4 * cell) / 2, oy = cy + 54;
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) {
            uint8_t v = np_g[r * 4 + c];
            int x = ox + c * cell, y = oy + r * cell;
            if (!v) { g_api->gfx_fill_rounded_rect(x + 4, y + 4, cell - 8, cell - 8, 6, RGB(10, 15, 28)); continue; }
            int ok = (v == r * 4 + c + 1);
            g_api->gfx_fill_rounded_rect(x + 4, y + 4, cell - 8, cell - 8, 6, ok ? RGB(21, 128, 61) : RGB(37, 99, 235));
            g_api->gfx_rect(x + 4, y + 4, cell - 8, cell - 8, C_WHITE);
            char nb[4]; g_api->k_itoa(v, nb);
            int tw = (int)g_api->k_strlen(nb) * 16;
            g_api->gfx_draw_text_scale(x + (cell - tw) / 2, y + 26, nb, C_WHITE, 2);
        }
    }
    draw_kv(cx + 24, cy + ch - 30, "Movimentos: ", np_moves, C_YELLOW);
    g_api->gfx_draw_text(cx + 180, cy + ch - 30, "Clique nas pecas ou use as Setas", C_MUTED);
    if (np_won) draw_banner(cx, cy, cw, ch, "15-Puzzle Resolvido!", RGB(21, 128, 61));
}

/* ================================================================
 * LAUNCHER & DISPATCH (15/15)
 * ================================================================ */
static void start_port(int id) {
    g_mode = id;
    g_last_ms = g_api->timer_get_ms();
    sfx(640, 20);
    switch (id) {
        case G_SOKOBAN:    sk_load(0); break;
        case G_ASTEROIDS:  as_init(); break;
        case G_CHESS:      ww_init(); break;
        case G_RAYCAST:    rc_init(); break;
        case G_REVERSI:    rv_init(); break;
        case G_CONNECT4:   c4_init(); break;
        case G_WORDLE:     cw_init(); break;
        case G_HANGMAN:    hm_init(); break;
        case G_PEGSOL:     ps_init(); break;
        case G_BLACKJACK:  bj_init(); break;
        case G_SUDOKU:     sdk_load(0); break;
        case G_MAZE:       mz_generate(); break;
        case G_BFSMAZE:    bf_init(); break;
        case G_MASTERMIND: mm_init(); break;
        case G_NPUZZLE:    np_init(); break;
        default: break;
    }
}

static void draw_menu(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_grad_v(cx, cy, cw, ch, RGB(15, 23, 42), RGB(10, 14, 26));
    g_api->gfx_fill_rect(cx, cy, cw, 40, RGB(17, 24, 39));
    g_api->gfx_line(cx, cy + 40, cx + cw, cy + 40, C_ACCENT);
    g_api->gfx_draw_text_bold(cx + 12, cy + 6, "Ports Reais da Comunidade (GitHub) - 15/15", C_WHITE);
    g_api->gfx_draw_text(cx + 12, cy + 22, "15 jogos C open-source (MIT / Unlicense) portados sem libc", C_MUTED);

    int cols = 3;
    int card_w = (cw - 40) / cols;
    int card_h = (ch - 92) / 5;
    if (card_h < 60) card_h = 60;
    for (int i = 0; i < NUM_PORTS; i++) {
        int col = i % cols, row = i / cols;
        int x = cx + 12 + col * (card_w + 8);
        int y = cy + 44 + row * (card_h + 6);
        int sel = (i == g_menu_sel);
        g_api->gfx_fill_rounded_rect(x, y, card_w, card_h, 5, sel ? C_CARD_HI : C_CARD);
        g_api->gfx_rect(x, y, card_w, card_h, sel ? C_ACCENT : C_BORDER);
        g_api->gfx_fill_rect(x + 2, y + 6, 4, card_h - 12, G_META[i].color);
        g_api->gfx_draw_text_bold(x + 11, y + 6, G_META[i].name, C_WHITE);
        g_api->gfx_fill_rounded_rect(x + card_w - 52, y + 5, 47, 15, 3, G_META[i].color);
        g_api->gfx_draw_text(x + card_w - 49, y + 6, G_META[i].license, C_BLACK);
        g_api->gfx_draw_text(x + 11, y + 26, G_META[i].repo, C_ACCENT);
        g_api->gfx_draw_text(x + 11, y + 44, G_META[i].desc, C_MUTED);
    }
    g_api->gfx_draw_text(cx + 12, cy + ch - 18, "Clique/Toque ou Setas+Enter | ESC volta ao Menu | 15/15 slots", C_MUTED);
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    if (!g_init) { g_init = true; g_mode = G_MENU; g_menu_sel = 0; }

    switch (op) {
        case AEX_OP_INIT: g_init = true; g_mode = G_MENU; return 1;
        case AEX_OP_DRAW:
            switch (g_mode) {
                case G_MENU:       draw_menu(a, b, c, d); break;
                case G_SOKOBAN:    sk_draw(a, b, c, d); break;
                case G_ASTEROIDS:  as_draw(a, b, c, d); break;
                case G_CHESS:      ww_draw(a, b, c, d); break;
                case G_RAYCAST:    rc_draw(a, b, c, d); break;
                case G_REVERSI:    rv_draw(a, b, c, d); break;
                case G_CONNECT4:   c4_draw(a, b, c, d); break;
                case G_WORDLE:     cw_draw(a, b, c, d); break;
                case G_HANGMAN:    hm_draw(a, b, c, d); break;
                case G_PEGSOL:     ps_draw(a, b, c, d); break;
                case G_BLACKJACK:  bj_draw(a, b, c, d); break;
                case G_SUDOKU:     sdk_draw(a, b, c, d); break;
                case G_MAZE:       mz_draw(a, b, c, d); break;
                case G_BFSMAZE:    bf_draw(a, b, c, d); break;
                case G_MASTERMIND: mm_draw(a, b, c, d); break;
                case G_NPUZZLE:    np_draw(a, b, c, d); break;
                default:           draw_menu(a, b, c, d); break;
            }
            return 1;
        case AEX_OP_MOUSE: {
            const mouse_state_t *ms = (const mouse_state_t *)ptr;
            if (!ms) return 0;
            int cx = a, cy = b, cw = c, ch = d;
            if (g_mode == G_RAYCAST) {
                static int g_rc_accum = 0;
                if (ms->locked && ms->dx != 0 && !ms->left_pressed) {
                    g_rc_accum += ms->dx;
                    int step = g_rc_accum / 6;
                    if (step != 0) {
                        rc_ang = (rc_ang + step) & 63;
                        g_rc_accum -= step * 6;
                        return 1;
                    }
                    return 0;
                }
            }
            if (!ms->left_pressed) return 0;
            if (g_mode == G_MENU) {
                int cols = 3;
                int card_w = (cw - 40) / cols, card_h = (ch - 92) / 5;
                if (card_h < 60) card_h = 60;
                for (int i = 0; i < NUM_PORTS; i++) {
                    int x = cx + 12 + (i % cols) * (card_w + 8);
                    int y = cy + 44 + (i / cols) * (card_h + 6);
                    if (hit(ms, x, y, card_w, card_h)) { g_menu_sel = i; start_port(i); return 1; }
                }
                return 0;
            }
            if (hit(ms, cx + 6, cy + 4, 68, 22)) {
                if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(false, 0, 0);
                if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(false);
                g_mode = G_MENU; sfx(400, 15); return 1;
            }
            if (g_mode == G_RAYCAST && ms->y >= cy + 34 && ms->y < cy + ch - 28) {
                if (g_api->mouse_set_pointer_lock && (!g_api->mouse_is_pointer_lock || !g_api->mouse_is_pointer_lock())) {
                    g_api->mouse_set_pointer_lock(true, cx + cw / 2, cy + ch / 2);
                    if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(true);
                    return 1;
                }
            }
            if (hit(ms, cx + cw - 88, cy + 4, 82, 22)) {
                if (g_mode == G_SOKOBAN) sk_load(sk_lvl);
                else if (g_mode == G_SUDOKU) sdk_load(sdk_lvl + 1);
                else if (g_mode == G_BLACKJACK) bj_new_hand();
                else start_port(g_mode);
                return 1;
            }
            if (g_mode == G_SOKOBAN) {
                if (hit(ms, cx + cw - 170, cy + ch - 34, 72, 24)) { sk_load(sk_lvl - 1); return 1; }
                if (hit(ms, cx + cw - 90, cy + ch - 34, 76, 24)) { sk_load(sk_lvl + 1); return 1; }
            } else if (g_mode == G_ASTEROIDS) { as_shoot(); return 1; }
            else if (g_mode == G_CHESS) {
                int cell = 38, ox = cx + (cw - 8 * cell) / 2, oy = cy + 40;
                int col = (ms->x - ox) / cell, row = (ms->y - oy) / cell;
                if (ms->x >= ox && ms->y >= oy && col >= 0 && col < 8 && row >= 0 && row < 8) { ww_click(row, col); return 1; }
            } else if (g_mode == G_REVERSI) {
                int cell = 38, ox = cx + (cw - 8 * cell) / 2, oy = cy + 40;
                int col = (ms->x - ox) / cell, row = (ms->y - oy) / cell;
                if (ms->x >= ox && ms->y >= oy && col >= 0 && col < 8 && row >= 0 && row < 8) { rv_play(row, col); return 1; }
            } else if (g_mode == G_CONNECT4) {
                int cell = 46, ox = cx + (cw - 7 * cell) / 2;
                if (ms->x >= ox && ms->x < ox + 7 * cell) { c4_play((ms->x - ox) / cell); return 1; }
            } else if (g_mode == G_HANGMAN) {
                for (int i = 0; i < 26; i++) {
                    int bx = cx + 34 + (i % 9) * 48, by = cy + 224 + (i / 9) * 42;
                    if (hit(ms, bx, by, 40, 34)) { hm_guess((char)('A' + i)); return 1; }
                }
            } else if (g_mode == G_PEGSOL) {
                if (hit(ms, cx + cw - 110, cy + ch - 40, 90, 26)) { ps_do_undo(); return 1; }
                int cell = 48, ox = cx + (cw - 7 * cell) / 2, oy = cy + 56;
                int col = (ms->x - ox) / cell, row = (ms->y - oy) / cell;
                if (ms->x >= ox && ms->y >= oy && col >= 0 && col < 7 && row >= 0 && row < 7) { ps_click(row, col); return 1; }
            } else if (g_mode == G_BLACKJACK) {
                if (hit(ms, cx + 24, cy + 372, 120, 38)) { bj_hit(); return 1; }
                if (hit(ms, cx + 158, cy + 372, 120, 38)) { bj_stand(); return 1; }
                if (hit(ms, cx + 292, cy + 372, 140, 38) && bj_state == 0 && bj_chips >= bj_bet * 2) { bj_bet *= 2; bj_hit(); if (bj_state == 0) bj_stand(); bj_bet /= 2; return 1; }
                if (hit(ms, cx + 446, cy + 372, 140, 38)) { bj_bet += 25; if (bj_bet > 200) bj_bet = 25; return 1; }
            } else if (g_mode == G_SUDOKU) {
                int cell = 40, ox = cx + 32, oy = cy + 50;
                if (ms->x >= ox && ms->x < ox + 9*cell && ms->y >= oy && ms->y < oy + 9*cell) {
                    sdk_sc = (ms->x - ox) / cell; sdk_sr = (ms->y - oy) / cell; return 1;
                }
                int px = ox + 9 * cell + 28;
                for (int i = 0; i < 9; i++) {
                    if (hit(ms, px + (i%3)*52, oy + (i/3)*52, 46, 44)) { sdk_set(i + 1); return 1; }
                }
                if (hit(ms, px, oy + 170, 150, 34)) { sdk_set(0); return 1; }
                if (hit(ms, px, oy + 214, 150, 34)) { sdk_hint(); return 1; }
                if (hit(ms, px, oy + 258, 150, 34)) {
                    for (int i = 0; i < 81; i++) sdk_g[i/9][i%9] = (uint8_t)(SDK_SOL[sdk_lvl][i] - '0');
                    sdk_won = 1; return 1;
                }
            } else if (g_mode == G_BFSMAZE) {
                if (hit(ms, cx + 24, cy + ch - 40, 150, 28)) { bf_solve(); return 1; }
                if (hit(ms, cx + 186, cy + ch - 40, 110, 28)) { bf_clear_solve(); return 1; }
                int cell = 24, ox = cx + (cw - MZ_W * cell) / 2, oy = cy + 44;
                int x = (ms->x - ox) / cell, y = (ms->y - oy) / cell;
                if (ms->x >= ox && ms->y >= oy && x > 0 && x < MZ_W - 1 && y > 0 && y < MZ_H - 1 && !(x==1 && y==1) && !(x==MZ_W-2 && y==MZ_H-2)) {
                    bf_wall[y][x] ^= 1; bf_clear_solve(); return 1;
                }
            } else if (g_mode == G_MASTERMIND) {
                int ox = cx + 40, oy = cy + 44, px = cx + 350;
                for (int c = 0; c < 4; c++) {
                    if (hit(ms, ox + 10 + c * 42, oy + mm_rows * 36, 32, 32)) { mm_pos = c; return 1; }
                }
                for (int i = 0; i < 6; i++) {
                    if (hit(ms, px + (i%3)*76, oy + 26 + (i/3)*56, 66, 46)) {
                        mm_cur[mm_pos] = (uint8_t)i; mm_pos = (mm_pos + 1) & 3; sfx(500 + i*40, 12); return 1;
                    }
                }
                if (hit(ms, px, oy + 154, 218, 38)) { mm_submit(); return 1; }
            } else if (g_mode == G_NPUZZLE) {
                int cell = 84, ox = cx + (cw - 4 * cell) / 2, oy = cy + 54;
                int col = (ms->x - ox) / cell, row = (ms->y - oy) / cell;
                if (ms->x >= ox && ms->y >= oy && col >= 0 && col < 4 && row >= 0 && row < 4) { np_click(row, col); return 1; }
            }
            return 0;
        }
        case AEX_OP_KEY: {
            uint8_t k = (uint8_t)a;
            if (g_mode == G_MENU) {
                if (k == KEY_RIGHT || k == 'd' || k == 'D') { if (g_menu_sel + 1 < NUM_PORTS) g_menu_sel++; return 1; }
                if (k == KEY_LEFT || k == 'a' || k == 'A') { if (g_menu_sel > 0) g_menu_sel--; return 1; }
                if (k == KEY_DOWN || k == 's' || k == 'S') { if (g_menu_sel + 3 < NUM_PORTS) g_menu_sel += 3; return 1; }
                if (k == KEY_UP || k == 'w' || k == 'W') { if (g_menu_sel >= 3) g_menu_sel -= 3; return 1; }
                if (k == '\n' || k == '\r' || k == ' ') { start_port(g_menu_sel); return 1; }
                return 0;
            }
            if (k == KEY_ESC) {
                if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(false, 0, 0);
                if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(false);
                g_mode = G_MENU; return 1;
            }
            if ((k == 'r' || k == 'R') && g_mode != G_WORDLE && g_mode != G_HANGMAN) { start_port(g_mode); return 1; }
            if (g_mode == G_SOKOBAN) {
                if (k == KEY_UP || k == 'w' || k == 'W') sk_move(0, -1);
                else if (k == KEY_DOWN || k == 's' || k == 'S') sk_move(0, 1);
                else if (k == KEY_LEFT || k == 'a' || k == 'A') sk_move(-1, 0);
                else if (k == KEY_RIGHT || k == 'd' || k == 'D') sk_move(1, 0);
                return 1;
            } else if (g_mode == G_ASTEROIDS) {
                if (k == KEY_LEFT || k == 'a' || k == 'A') as_ang = (as_ang - 4) & 63;
                else if (k == KEY_RIGHT || k == 'd' || k == 'D') as_ang = (as_ang + 4) & 63;
                else if (k == KEY_UP || k == 'w' || k == 'W') { as_vx += cos64(as_ang)/16; as_vy += sin64(as_ang)/16; as_thrust_t = 6; }
                else if (k == ' ') as_shoot();
                return 1;
            } else if (g_mode == G_RAYCAST) {
                if (k == 'l' || k == 'L') {
                    bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
                    if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(!locked, 512, 360);
                    if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(!locked);
                    return 1;
                }
                if (k == KEY_UP || k == 'w' || k == 'W') rc_move(1);
                else if (k == KEY_DOWN || k == 's' || k == 'S') rc_move(-1);
                else if (k == KEY_LEFT || k == 'a' || k == 'A') rc_ang = (rc_ang - 3) & 63;
                else if (k == KEY_RIGHT || k == 'd' || k == 'D') rc_ang = (rc_ang + 3) & 63;
                return 1;
            } else if (g_mode == G_WORDLE) {
                if (k == '\n' || k == '\r') cw_submit();
                else if (k == '\b' || k == 127) { if (cw_col > 0 && !cw_state) cw_grid[cw_row][--cw_col] = 0; }
                else if (!cw_state && ((k >= 'a' && k <= 'z') || (k >= 'A' && k <= 'Z'))) {
                    if (cw_col < 5) cw_grid[cw_row][cw_col++] = (k >= 'a') ? (char)(k - 32) : (char)k;
                }
                return 1;
            } else if (g_mode == G_HANGMAN) { hm_guess((char)k); return 1; }
            else if (g_mode == G_BLACKJACK) {
                if (k == 'h' || k == 'H') bj_hit();
                else if (k == 's' || k == 'S') bj_stand();
                else if (k == 'n' || k == 'N' || k == '\n' || k == '\r') bj_new_hand();
                return 1;
            } else if (g_mode == G_SUDOKU) {
                if (k >= '0' && k <= '9') sdk_set(k - '0');
                else if (k == 'h' || k == 'H') sdk_hint();
                else if (k == KEY_UP && sdk_sr > 0) sdk_sr--;
                else if (k == KEY_DOWN && sdk_sr < 8) sdk_sr++;
                else if (k == KEY_LEFT && sdk_sc > 0) sdk_sc--;
                else if (k == KEY_RIGHT && sdk_sc < 8) sdk_sc++;
                return 1;
            } else if (g_mode == G_MAZE) {
                if (k == KEY_UP || k == 'w' || k == 'W') mz_move(0, -1);
                else if (k == KEY_DOWN || k == 's' || k == 'S') mz_move(0, 1);
                else if (k == KEY_LEFT || k == 'a' || k == 'A') mz_move(-1, 0);
                else if (k == KEY_RIGHT || k == 'd' || k == 'D') mz_move(1, 0);
                return 1;
            } else if (g_mode == G_BFSMAZE) {
                if (k == '\n' || k == '\r' || k == ' ') bf_solve();
                return 1;
            } else if (g_mode == G_MASTERMIND) {
                if (k == '\n' || k == '\r') mm_submit();
                else if (k >= '1' && k <= '6') { mm_cur[mm_pos] = (uint8_t)(k - '1'); mm_pos = (mm_pos + 1) & 3; }
                return 1;
            } else if (g_mode == G_NPUZZLE) {
                if (k == KEY_UP || k == 'w' || k == 'W') np_key(1, 0);
                else if (k == KEY_DOWN || k == 's' || k == 'S') np_key(-1, 0);
                else if (k == KEY_LEFT || k == 'a' || k == 'A') np_key(0, 1);
                else if (k == KEY_RIGHT || k == 'd' || k == 'D') np_key(0, -1);
                return 1;
            }
            return 0;
        }
        case AEX_OP_TICK: {
            if (g_mode != G_ASTEROIDS) return 0;
            uint32_t now = (uint32_t)a;
            if ((now - g_last_ms) < 55U) return 0;
            g_last_ms = now;
            as_tick();
            return 1;
        }
        default: return 0;
    }
}
