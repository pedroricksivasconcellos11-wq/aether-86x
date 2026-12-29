/*
 * Aether-x86 OS v3.14 - External Conway's Game of Life (VIDA.AEX)
 * Clean-room 32-bit C implementation inspired by open-source MIT GameOfLife-Win32.
 * Features: Interactive click-to-toggle grid (36x22), Play/Pause, 1-Step,
 * Presets (Glider, Pulsar, Gosper Gun, Random, Clear), and generation/alive counters.
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define VIDA_COLS 36
#define VIDA_ROWS 22

static const aex_api_t *g_api = NULL;
static uint8_t  g_grid[VIDA_ROWS][VIDA_COLS];
static uint8_t  g_next[VIDA_ROWS][VIDA_COLS];
static bool     g_running = true;
static bool     g_init    = false;
static uint32_t g_gen     = 0;
static uint32_t g_alive   = 0;
static uint32_t g_last_ms = 0;
static uint32_t g_step_ms = 140U;
static uint32_t g_rng     = 0x4C494645U;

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
    .win_w       = 476,
    .win_h       = 368,
    .title       = "Jogo da Vida (Win32 C .AEX)",
    .reserved    = { 0, 0 },
};

static uint32_t v_rand(void) {
    g_rng ^= g_api->timer_get_ticks() * 2654435761U;
    g_rng = g_rng * 1664525U + 1013904223U;
    return g_rng;
}

static void count_alive(void) {
    uint32_t a = 0;
    for (int r = 0; r < VIDA_ROWS; r++)
        for (int c = 0; c < VIDA_COLS; c++)
            if (g_grid[r][c]) a++;
    g_alive = a;
}

static void set_cell(int r, int c) {
    if (r >= 0 && r < VIDA_ROWS && c >= 0 && c < VIDA_COLS) g_grid[r][c] = 1;
}

static void load_preset(int mode) {
    memset(g_grid, 0, sizeof(g_grid));
    g_gen = 0;
    if (mode == 1) {
        /* Glider + R-pentomino */
        set_cell(2, 3); set_cell(3, 4); set_cell(4, 2); set_cell(4, 3); set_cell(4, 4);
        set_cell(10, 18); set_cell(10, 19); set_cell(11, 17); set_cell(11, 18); set_cell(12, 18);
    } else if (mode == 2) {
        /* Gosper Glider Gun (fits 36x22 cleanly) */
        static const uint8_t gun[36][2] = {
            {5,0},{5,1},{6,0},{6,1},
            {5,10},{6,10},{7,10},{4,11},{8,11},{3,12},{9,12},{3,13},{9,13},
            {6,14},{4,15},{8,15},{5,16},{6,16},{7,16},{6,17},
            {3,20},{4,20},{5,20},{3,21},{4,21},{5,21},{2,22},{6,22},
            {1,24},{2,24},{6,24},{7,24},
            {3,34},{4,34},{3,35},{4,35}
        };
        for (int i = 0; i < 36; i++) set_cell((int)gun[i][0] + 1, (int)gun[i][1]);
    } else if (mode == 3) {
        /* Random soup (~28%) */
        for (int r = 0; r < VIDA_ROWS; r++)
            for (int c = 0; c < VIDA_COLS; c++)
                g_grid[r][c] = ((v_rand() >> 16) % 100U) < 28U ? 1 : 0;
    }
    count_alive();
}

static void vida_step(void) {
    uint32_t alive = 0;
    for (int r = 0; r < VIDA_ROWS; r++) {
        for (int c = 0; c < VIDA_COLS; c++) {
            int n = 0;
            for (int dr = -1; dr <= 1; dr++) {
                for (int dc = -1; dc <= 1; dc++) {
                    if (dr == 0 && dc == 0) continue;
                    int nr = (r + dr + VIDA_ROWS) % VIDA_ROWS;
                    int nc = (c + dc + VIDA_COLS) % VIDA_COLS;
                    if (g_grid[nr][nc]) n++;
                }
            }
            uint8_t cur = g_grid[r][c];
            uint8_t nxt = (cur && (n == 2 || n == 3)) || (!cur && n == 3) ? 1 : 0;
            g_next[r][c] = nxt;
            if (nxt) alive++;
        }
    }
    memcpy(g_grid, g_next, sizeof(g_grid));
    g_gen++;
    g_alive = alive;
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_rect(x, y, w, h, RGB(148, 163, 184));
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}

static void vida_draw(int cx, int cy, int cw, int ch) {
    if (!g_init) {
        g_init = true;
        load_preset(2);
    }
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(15, 23, 42));

    /* Top controls */
    draw_btn(cx + 10,  cy + 8, 72, 24, g_running ? "Pausar" : "Rodar",
             g_running ? RGB(217, 119, 6) : RGB(22, 163, 74), RGB(255, 255, 255));
    draw_btn(cx + 88,  cy + 8, 66, 24, "1 Passo", RGB(37, 99, 235), RGB(255, 255, 255));
    draw_btn(cx + 160, cy + 8, 76, 24, "Canhao",  RGB(51, 65, 85), RGB(224, 242, 254));
    draw_btn(cx + 242, cy + 8, 74, 24, "Aleat.",  RGB(51, 65, 85), RGB(224, 242, 254));
    draw_btn(cx + 322, cy + 8, 68, 24, "Limpar",  RGB(153, 27, 27), RGB(255, 255, 255));
    draw_btn(cx + 396, cy + 8, 62, 24, g_step_ms < 100U ? "2x Vel" : "1x Vel",
             RGB(30, 58, 138), RGB(255, 255, 255));

    /* Grid */
    int ox = cx + 18, oy = cy + 40, cell = 12;
    g_api->gfx_fill_rect(ox - 1, oy - 1, VIDA_COLS * cell + 2, VIDA_ROWS * cell + 2, RGB(30, 41, 59));
    g_api->gfx_rect(ox - 1, oy - 1, VIDA_COLS * cell + 2, VIDA_ROWS * cell + 2, RGB(56, 189, 248));

    for (int r = 0; r < VIDA_ROWS; r++) {
        for (int c = 0; c < VIDA_COLS; c++) {
            int x = ox + c * cell, y = oy + r * cell;
            if (g_grid[r][c]) {
                g_api->gfx_fill_rect(x + 1, y + 1, cell - 2, cell - 2, RGB(52, 211, 153));
            } else {
                g_api->gfx_fill_rect(x + 1, y + 1, cell - 2, cell - 2, RGB(20, 29, 47));
            }
        }
    }

    char st[64], nb[12];
    g_api->k_strcpy(st, "Ger: ");
    g_api->k_utoa(g_gen, nb, 10); g_api->k_strcat(st, nb);
    g_api->k_strcat(st, "  |  Vivas: ");
    g_api->k_utoa(g_alive, nb, 10); g_api->k_strcat(st, nb);
    g_api->k_strcat(st, "  |  Clique p/ editar");
    g_api->gfx_draw_text(cx + 12, cy + ch - 22, st, RGB(147, 197, 253));
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    switch (op) {
        case AEX_OP_INIT:
            g_init = true;
            load_preset(2);
            return 1;
        case AEX_OP_DRAW:
            vida_draw(a, b, c, d);
            return 1;
        case AEX_OP_MOUSE: {
            const mouse_state_t *ms = (const mouse_state_t *)ptr;
            if (!ms || !ms->left_pressed) return 0;
            if (!g_init) { g_init = true; load_preset(2); }
            if (ms->y >= b + 8 && ms->y < b + 32) {
                if (ms->x >= a + 10  && ms->x < a + 82)  { g_running = !g_running; g_last_ms = g_api->timer_get_ms(); return 1; }
                if (ms->x >= a + 88  && ms->x < a + 154) { g_running = false; vida_step(); return 1; }
                if (ms->x >= a + 160 && ms->x < a + 236) { load_preset(2); return 1; }
                if (ms->x >= a + 242 && ms->x < a + 316) { load_preset(3); return 1; }
                if (ms->x >= a + 322 && ms->x < a + 390) { g_running = false; load_preset(0); return 1; }
                if (ms->x >= a + 396 && ms->x < a + 458) { g_step_ms = (g_step_ms < 100U) ? 140U : 60U; return 1; }
            }
            int ox = a + 18, oy = b + 40, cell = 12;
            int col = (ms->x - ox) / cell, row = (ms->y - oy) / cell;
            if (ms->x >= ox && ms->y >= oy && col >= 0 && col < VIDA_COLS && row >= 0 && row < VIDA_ROWS) {
                g_grid[row][col] = g_grid[row][col] ? 0 : 1;
                count_alive();
                g_api->hda_play_sfx(520, 15);
                return 1;
            }
            return 0;
        }
        case AEX_OP_KEY: {
            uint8_t k = (uint8_t)a;
            if (k == ' ') { g_running = !g_running; return 1; }
            if (k == 's' || k == 'S') { g_running = false; vida_step(); return 1; }
            if (k == 'r' || k == 'R') { load_preset(3); return 1; }
            if (k == 'c' || k == 'C') { g_running = false; load_preset(0); return 1; }
            return 0;
        }
        case AEX_OP_TICK: {
            if (!g_init) { g_init = true; load_preset(2); }
            uint32_t now = (uint32_t)a;
            if (g_running && (now - g_last_ms) >= g_step_ms) {
                g_last_ms = now;
                vida_step();
                return 1;
            }
            return 0;
        }
        default:
            return 0;
    }
}
