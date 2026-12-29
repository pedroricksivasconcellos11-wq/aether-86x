/*
 * Aether-x86 OS v3.8 - Extra Native Apps & Games Suite
 * 100% Pure Freestanding C. Zero external libraries.
 * Includes: Tetris Pro, Flappy Aether, AetherPiano, Cronometro & Relogio, Conversor & IMC.
 */
#include "extra_apps.h"
#include "gfx.h"
#include "hda.h"
#include "timer.h"
#include "keyboard.h"
#include "string.h"

#ifdef AEX_APP
#include "aex_sdk.h"
#endif

/* ========================================================================== */
/* 1. TETRIS PRO                                                              */
/* ========================================================================== */
#define TET_W 10
#define TET_H 18

static uint8_t  g_tet_board[TET_H][TET_W];
static int      g_tet_cur = 0, g_tet_next = 1;
static int      g_tet_x = 4, g_tet_y = 0, g_tet_rot = 0;
static int      g_tet_score = 0, g_tet_lines = 0, g_tet_best = 0;
static bool     g_tet_over = false, g_tet_init = false, g_tet_paused = false;
static uint32_t g_tet_tick = 0;

static const uint32_t TET_COLORS[8] = {
    RGB(15, 23, 42), RGB(6, 182, 212), RGB(250, 204, 21), RGB(168, 85, 247),
    RGB(34, 197, 94), RGB(239, 68, 68), RGB(59, 130, 246), RGB(249, 115, 22)
};

/* 7 tetrominoes encoded as 4x(dx,dy) around pivot */
static const int8_t TET_SHAPES[7][4][2] = {
    { {-1,0},{0,0},{1,0},{2,0} }, /* I */
    { {0,0},{1,0},{0,1},{1,1} },  /* O */
    { {-1,0},{0,0},{1,0},{0,1} }, /* T */
    { {0,0},{1,0},{-1,1},{0,1} }, /* S */
    { {-1,0},{0,0},{0,1},{1,1} }, /* Z */
    { {-1,0},{0,0},{1,0},{-1,1} },/* J */
    { {-1,0},{0,0},{1,0},{1,1} }  /* L */
};

static void tet_cell_offset(int piece, int rot, int idx, int *dx, int *dy) {
    int x = TET_SHAPES[piece][idx][0];
    int y = TET_SHAPES[piece][idx][1];
    if (piece == 1) { *dx = x; *dy = y; return; } /* O doesn't rotate */
    for (int r = 0; r < (rot & 3); r++) {
        int nx = -y;
        int ny = x;
        x = nx; y = ny;
    }
    *dx = x; *dy = y;
}

static bool tet_fits(int piece, int rot, int px, int py) {
    for (int i = 0; i < 4; i++) {
        int dx, dy;
        tet_cell_offset(piece, rot, i, &dx, &dy);
        int nx = px + dx, ny = py + dy;
        if (nx < 0 || nx >= TET_W || ny >= TET_H) return false;
        if (ny >= 0 && g_tet_board[ny][nx] != 0) return false;
    }
    return true;
}

static void tet_spawn(void) {
    g_tet_cur = g_tet_next;
    uint32_t r = ((uint32_t)timer_get_ticks() * 1103515245U + (uint32_t)g_tet_score * 17U + 12345U) >> 16;
    g_tet_next = (int)(r % 7U);
    g_tet_x = 4; g_tet_y = 0; g_tet_rot = 0;
    if (!tet_fits(g_tet_cur, g_tet_rot, g_tet_x, g_tet_y)) {
        g_tet_over = true;
        if (g_tet_score > g_tet_best) g_tet_best = g_tet_score;
        hda_play_sfx(180, 140);
    }
}

static void tet_reset(void) {
    memset(g_tet_board, 0, sizeof(g_tet_board));
    g_tet_score = 0; g_tet_lines = 0; g_tet_over = false; g_tet_init = true; g_tet_paused = false;
    g_tet_tick = timer_get_ms();
    g_tet_next = (int)((uint32_t)timer_get_ticks() % 7U);
    tet_spawn();
}

static void tet_rotate_kick(void) {
    static const int8_t KICKS[5] = { 0, -1, 1, -2, 2 };
    int nr = (g_tet_rot + 1) & 3;
    for (int i = 0; i < 5; i++) {
        if (tet_fits(g_tet_cur, nr, g_tet_x + KICKS[i], g_tet_y)) {
            g_tet_x += KICKS[i];
            g_tet_rot = nr;
            hda_play_sfx(420, 18);
            return;
        }
    }
}

static void tet_lock(void) {
    for (int i = 0; i < 4; i++) {
        int dx, dy;
        tet_cell_offset(g_tet_cur, g_tet_rot, i, &dx, &dy);
        int nx = g_tet_x + dx, ny = g_tet_y + dy;
        if (ny >= 0 && ny < TET_H && nx >= 0 && nx < TET_W) {
            g_tet_board[ny][nx] = (uint8_t)(g_tet_cur + 1);
        }
    }
    int cleared = 0;
    for (int r = TET_H - 1; r >= 0; r--) {
        bool full = true;
        for (int c = 0; c < TET_W; c++) if (!g_tet_board[r][c]) { full = false; break; }
        if (full) {
            for (int rr = r; rr > 0; rr--) memcpy(g_tet_board[rr], g_tet_board[rr - 1], TET_W);
            memset(g_tet_board[0], 0, TET_W);
            cleared++; r++;
        }
    }
    if (cleared > 0) {
        g_tet_lines += cleared;
        g_tet_score += cleared * cleared * 100;
        hda_play_sfx(784, 70);
    } else {
        g_tet_score += 5;
        hda_play_sfx(290, 25);
    }
    if (g_tet_score > g_tet_best) g_tet_best = g_tet_score;
    tet_spawn();
}

/* ========================================================================== */
/* 2. FLAPPY AETHER                                                           */
/* ========================================================================== */
static bool     g_fl_init = false, g_fl_running = false, g_fl_over = false;
static int      g_fl_y = 110, g_fl_vy = 0;
static int      g_fl_pipe_x[2] = { 260, 440 };
static int      g_fl_pipe_gap[2] = { 90, 140 };
static int      g_fl_score = 0, g_fl_best = 0;
static uint32_t g_fl_tick = 0, g_fl_over_ms = 0;

static void fl_reset(void) {
    g_fl_init = true; g_fl_running = true; g_fl_over = false;
    g_fl_y = 120; g_fl_vy = -8;
    g_fl_pipe_x[0] = 300; g_fl_pipe_x[1] = 480;
    g_fl_pipe_gap[0] = 95; g_fl_pipe_gap[1] = 145;
    g_fl_score = 0;
    g_fl_tick = timer_get_ms();
}

static void fl_flap(void) {
    if (!g_fl_init) { fl_reset(); return; }
    if (g_fl_over) {
        if (timer_get_ms() - g_fl_over_ms < 250U) return;
        fl_reset();
        return;
    }
    g_fl_vy = -10;
    hda_play_sfx(620, 30);
}

/* ========================================================================== */
/* 3. AETHERPIANO (Real HDA + PC Speaker Notes + Playable Black Keys)         */
/* ========================================================================== */
static const uint16_t PIANO_FREQ[10]       = { 262, 294, 330, 349, 392, 440, 494, 523, 587, 659 };
static const uint16_t PIANO_SHARP_FREQ[10] = { 277, 311, 0,   370, 415, 466, 0,   554, 622, 0 };
static const char    *PIANO_NAME[10]       = { "Do","Re","Mi","Fa","Sol","La","Si","Do5","Re5","Mi5" };
static const char     PIANO_KEY[10]        = { 'A','S','D','F','G','H','J','K','L',';' };
static int            g_piano_active       = -1;
static int            g_piano_active_sharp = -1;
static uint32_t       g_piano_until        = 0;

static void piano_play(int idx) {
    if (idx < 0 || idx >= 10) return;
    g_piano_active = idx;
    g_piano_active_sharp = -1;
    g_piano_until = timer_get_ms() + 180U;
    hda_play_sfx(PIANO_FREQ[idx], 170);
}

static void piano_play_sharp(int idx) {
    if (idx < 0 || idx >= 10 || PIANO_SHARP_FREQ[idx] == 0) return;
    g_piano_active = -1;
    g_piano_active_sharp = idx;
    g_piano_until = timer_get_ms() + 180U;
    hda_play_sfx(PIANO_SHARP_FREQ[idx], 170);
}

/* ========================================================================== */
/* 4. CRONOMETRO & RELOGIO                                                    */
/* ========================================================================== */
static bool     g_sw_running = false;
static uint32_t g_sw_start_ms = 0;
static uint32_t g_sw_accum_ms = 0;
static uint32_t g_sw_laps[4] = { 0, 0, 0, 0 };
static int      g_sw_lap_cnt = 0;

/* ========================================================================== */
/* 5. CONVERSOR UNIVERSAL & IMC                                               */
/* ========================================================================== */
static int g_conv_mode = 0; /* 0=C->F, 1=km->mi, 2=MB->KB, 3=BRL->USD, 4=IMC(kg) */
static int g_conv_val  = 25;

static const char *CONV_TITLES[5] = {
    "Celsius -> Fahrenheit",
    "Quilometros -> Milhas",
    "Megabytes -> Kilobytes",
    "Reais (BRL) -> Dolar",
    "IMC (Peso kg / 1.75m)"
};

/* ========================================================================== */
/* Public Dispatchers                                                         */
/* ========================================================================== */
void extra_app_get_meta(win_app_t app, char *title, int *w, int *h) {
    switch (app) {
        case WIN_TETRIS:    k_strcpy(title, "Tetris Pro"); *w = 340; *h = 408; break;
        case WIN_FLAPPY:    k_strcpy(title, "Flappy Aether"); *w = 360; *h = 330; break;
        case WIN_PIANO:     k_strcpy(title, "AetherPiano (HDA)"); *w = 436; *h = 240; break;
        case WIN_STOPWATCH: k_strcpy(title, "Cronometro & Relogio"); *w = 340; *h = 270; break;
        case WIN_CONVERTER: k_strcpy(title, "Conversor & IMC"); *w = 360; *h = 250; break;
        default:            k_strcpy(title, "Extra"); *w = 320; *h = 220; break;
    }
}

bool extra_app_tick(win_app_t app, uint32_t now_ms) {
    if (app == WIN_TETRIS) {
        if (!g_tet_init) tet_reset();
        if (g_tet_over || g_tet_paused) return false;
        uint32_t speed = (g_tet_lines > 20) ? 190U : ((g_tet_lines > 10) ? 260U : 460U);
        if (now_ms - g_tet_tick >= speed) {
            g_tet_tick = now_ms;
            if (tet_fits(g_tet_cur, g_tet_rot, g_tet_x, g_tet_y + 1)) g_tet_y++;
            else tet_lock();
            return true;
        }
    } else if (app == WIN_FLAPPY) {
        if (!g_fl_init || !g_fl_running || g_fl_over) return false;
        if (now_ms - g_fl_tick >= 55U) {
            g_fl_tick = now_ms;
            g_fl_vy += 2;
            if (g_fl_vy > 12) g_fl_vy = 12;
            g_fl_y += g_fl_vy;
            if (g_fl_y < 8 || g_fl_y > 268) {
                g_fl_over = true;
                g_fl_over_ms = now_ms;
                hda_play_sfx(170, 120);
                return true;
            }
            for (int i = 0; i < 2; i++) {
                g_fl_pipe_x[i] -= 6;
                if (g_fl_pipe_x[i] < -36) {
                    g_fl_pipe_x[i] = 350;
                    g_fl_pipe_gap[i] = 55 + (int)((uint32_t)timer_get_ticks() % 130U);
                    g_fl_score++;
                    if (g_fl_score > g_fl_best) g_fl_best = g_fl_score;
                    hda_play_sfx(880, 35);
                }
                if (g_fl_pipe_x[i] < 88 && g_fl_pipe_x[i] + 34 > 64) {
                    if (g_fl_y < g_fl_pipe_gap[i] || g_fl_y + 14 > g_fl_pipe_gap[i] + 76) {
                        g_fl_over = true;
                        g_fl_over_ms = now_ms;
                        hda_play_sfx(170, 120);
                        return true;
                    }
                }
            }
            return true;
        }
    } else if (app == WIN_PIANO) {
        if ((g_piano_active >= 0 || g_piano_active_sharp >= 0) && now_ms >= g_piano_until) {
            g_piano_active = -1;
            g_piano_active_sharp = -1;
            return true;
        }
    } else if (app == WIN_STOPWATCH) {
        if (g_sw_running) return true;
    }
    return false;
}

bool extra_app_handle_key(win_app_t app, uint8_t k) {
    if (app == WIN_TETRIS) {
        if (!g_tet_init || g_tet_over) { if (k == ' ' || k == '\n') { tet_reset(); return true; } return false; }
        if (k == 'p' || k == 'P') { g_tet_paused = !g_tet_paused; g_tet_tick = timer_get_ms(); return true; }
        if (g_tet_paused) return false;
        if ((k == 'a' || k == 'A' || k == KEY_LEFT)  && tet_fits(g_tet_cur, g_tet_rot, g_tet_x - 1, g_tet_y)) { g_tet_x--; return true; }
        if ((k == 'd' || k == 'D' || k == KEY_RIGHT) && tet_fits(g_tet_cur, g_tet_rot, g_tet_x + 1, g_tet_y)) { g_tet_x++; return true; }
        if (k == 'w' || k == 'W' || k == KEY_UP) { tet_rotate_kick(); return true; }
        if (k == 's' || k == 'S' || k == KEY_DOWN) { if (tet_fits(g_tet_cur, g_tet_rot, g_tet_x, g_tet_y + 1)) g_tet_y++; else tet_lock(); return true; }
        if (k == ' ') { while (tet_fits(g_tet_cur, g_tet_rot, g_tet_x, g_tet_y + 1)) g_tet_y++; tet_lock(); return true; }
    } else if (app == WIN_FLAPPY) {
        if (k == ' ' || k == 'w' || k == 'W' || k == '\n' || k == KEY_UP) { fl_flap(); return true; }
    } else if (app == WIN_PIANO) {
        char up = (k >= 'a' && k <= 'z') ? (char)(k - 32) : (char)k;
        for (int i = 0; i < 10; i++) {
            if (up == PIANO_KEY[i]) { piano_play(i); return true; }
        }
        /* Teclas pretas (sustenidos): W E T Y U O P */
        if (up == 'W') { piano_play_sharp(0); return true; }
        if (up == 'E') { piano_play_sharp(1); return true; }
        if (up == 'T') { piano_play_sharp(3); return true; }
        if (up == 'Y') { piano_play_sharp(4); return true; }
        if (up == 'U') { piano_play_sharp(5); return true; }
        if (up == 'O') { piano_play_sharp(7); return true; }
        if (up == 'P') { piano_play_sharp(8); return true; }
    } else if (app == WIN_CONVERTER) {
        if (k == '+' || k == '=') { g_conv_val += 5; return true; }
        if (k == '-')             { g_conv_val -= 5; return true; }
        if (k == '\t' || k == ' ') { g_conv_mode = (g_conv_mode + 1) % 5; return true; }
    }
    return false;
}

bool extra_app_handle_mouse(win_app_t app, int x, int y, int w, int h, const mouse_state_t *ms) {
    (void)w;
    if (!ms->left_pressed) return false;
    if (app == WIN_TETRIS) {
        if (ms->x >= x + 224 && ms->x < x + 324 && ms->y >= y + h - 42 && ms->y < y + h - 14) {
            tet_reset(); return true;
        }
        if (ms->x >= x + 224 && ms->x < x + 324 && ms->y >= y + h - 76 && ms->y < y + h - 48) {
            g_tet_paused = !g_tet_paused; g_tet_tick = timer_get_ms(); return true;
        }
    } else if (app == WIN_FLAPPY) {
        fl_flap(); return true;
    } else if (app == WIN_PIANO) {
        int kw = 40;
        int kx = x + 16, ky = y + 52;
        /* Hit-test black keys (sharps) FIRST so clicking them plays the sharp note */
        if (ms->y >= ky && ms->y < ky + 72) {
            for (int i = 0; i < 9; i++) {
                if (PIANO_SHARP_FREQ[i] == 0) continue;
                int bx = kx + i * kw + 28;
                if (ms->x >= bx && ms->x < bx + 24) {
                    piano_play_sharp(i);
                    return true;
                }
            }
        }
        if (ms->y >= ky && ms->y < ky + 124 && ms->x >= kx && ms->x < kx + 10 * kw) {
            piano_play((ms->x - kx) / kw);
            return true;
        }
    } else if (app == WIN_STOPWATCH) {
        int by = y + 160;
        if (ms->y >= by && ms->y < by + 30) {
            if (ms->x >= x + 16 && ms->x < x + 114) {
                if (g_sw_running) { g_sw_accum_ms += timer_get_ms() - g_sw_start_ms; g_sw_running = false; }
                else { g_sw_start_ms = timer_get_ms(); g_sw_running = true; }
                return true;
            }
            if (ms->x >= x + 124 && ms->x < x + 216) {
                uint32_t cur = g_sw_accum_ms + (g_sw_running ? (timer_get_ms() - g_sw_start_ms) : 0);
                if (g_sw_lap_cnt < 4) g_sw_laps[g_sw_lap_cnt++] = cur;
                else { g_sw_laps[0] = g_sw_laps[1]; g_sw_laps[1] = g_sw_laps[2]; g_sw_laps[2] = g_sw_laps[3]; g_sw_laps[3] = cur; }
                return true;
            }
            if (ms->x >= x + 226 && ms->x < x + 318) {
                g_sw_running = false; g_sw_accum_ms = 0; g_sw_lap_cnt = 0;
                return true;
            }
        }
    } else if (app == WIN_CONVERTER) {
        if (ms->y >= y + 40 && ms->y < y + 66) {
            g_conv_mode = (g_conv_mode + 1) % 5;
            return true;
        }
        if (ms->y >= y + 150 && ms->y < y + 180) {
            if (ms->x >= x + 20 && ms->x < x + 100) { g_conv_val -= 10; return true; }
            if (ms->x >= x + 108 && ms->x < x + 170) { g_conv_val -= 1; return true; }
            if (ms->x >= x + 184 && ms->x < x + 246) { g_conv_val += 1; return true; }
            if (ms->x >= x + 254 && ms->x < x + 334) { g_conv_val += 10; return true; }
        }
    }
    return false;
}

void extra_app_draw(win_app_t app, int x, int y, int w, int h) {
    char b[32];
    if (app == WIN_TETRIS) {
        if (!g_tet_init) tet_reset();
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        int cell = 20, ox = x + 12, oy = y + 12;
        for (int r = 0; r < TET_H; r++) {
            for (int c = 0; c < TET_W; c++) {
                gfx_fill_rect(ox + c * cell, oy + r * cell, cell - 1, cell - 1, TET_COLORS[g_tet_board[r][c]]);
            }
        }
        if (!g_tet_over) {
            /* Ghost piece preview */
            int gy = g_tet_y;
            while (tet_fits(g_tet_cur, g_tet_rot, g_tet_x, gy + 1)) gy++;
            for (int i = 0; i < 4; i++) {
                int dx, dy;
                tet_cell_offset(g_tet_cur, g_tet_rot, i, &dx, &dy);
                int nx = g_tet_x + dx, ny = gy + dy;
                if (ny >= 0 && gy != g_tet_y) gfx_rect(ox + nx * cell + 1, oy + ny * cell + 1, cell - 3, cell - 3, TET_COLORS[g_tet_cur + 1]);
            }
            for (int i = 0; i < 4; i++) {
                int dx, dy;
                tet_cell_offset(g_tet_cur, g_tet_rot, i, &dx, &dy);
                int nx = g_tet_x + dx, ny = g_tet_y + dy;
                if (ny >= 0) gfx_fill_rect(ox + nx * cell, oy + ny * cell, cell - 1, cell - 1, TET_COLORS[g_tet_cur + 1]);
            }
        }
        gfx_rect(ox - 1, oy - 1, TET_W * cell + 1, TET_H * cell + 1, RGB(59, 130, 246));
        gfx_draw_text_bold(x + 226, y + 16, "PONTOS", RGB(148, 163, 184));
        k_itoa(g_tet_score, b); gfx_draw_text_bold(x + 226, y + 34, b, RGB(250, 204, 21));
        gfx_draw_text(x + 226, y + 54, "REC:", RGB(148, 163, 184));
        k_itoa(g_tet_best, b); gfx_draw_text_bold(x + 262, y + 54, b, RGB(56, 189, 248));
        gfx_draw_text_bold(x + 226, y + 78, "LINHAS", RGB(148, 163, 184));
        k_itoa(g_tet_lines, b); gfx_draw_text_bold(x + 226, y + 96, b, RGB(74, 222, 128));
        gfx_draw_text(x + 226, y + 124, "PROXIMA:", RGB(148, 163, 184));
        for (int i = 0; i < 4; i++) {
            int dx = TET_SHAPES[g_tet_next][i][0];
            int dy = TET_SHAPES[g_tet_next][i][1];
            gfx_fill_rect(x + 256 + dx * 16, y + 148 + dy * 16, 15, 15, TET_COLORS[g_tet_next + 1]);
        }
        gfx_draw_text(x + 226, y + 202, "WASD/Setas", RGB(203, 213, 225));
        gfx_draw_text(x + 226, y + 218, "W = Girar", RGB(147, 197, 253));
        gfx_draw_text(x + 226, y + 234, "Esp = Queda", RGB(147, 197, 253));
        gfx_draw_text(x + 226, y + 250, "P = Pausar", RGB(147, 197, 253));
        if (g_tet_over) gfx_draw_text_bold(ox + 56, oy + 160, "FIM DE JOGO", RGB(248, 113, 113));
        else if (g_tet_paused) {
            gfx_fill_rect(ox + 44, oy + 150, 112, 32, RGB(15, 23, 42));
            gfx_rect(ox + 44, oy + 150, 112, 32, RGB(250, 204, 21));
            gfx_draw_text_bold(ox + 70, oy + 158, "PAUSADO", RGB(250, 204, 21));
        }
        gfx_fill_rect(x + 224, y + h - 76, 100, 26, g_tet_paused ? RGB(217, 119, 6) : RGB(37, 99, 235));
        gfx_draw_text_bold(x + 244, y + h - 70, g_tet_paused ? "Voltar" : "Pausar", RGB(255, 255, 255));
        gfx_fill_rect(x + 224, y + h - 42, 100, 28, RGB(21, 128, 61));
        gfx_draw_text_bold(x + 236, y + h - 35, "Reiniciar", RGB(255, 255, 255));
    } else if (app == WIN_FLAPPY) {
        if (!g_fl_init) fl_reset();
        gfx_fill_grad_v(x, y, w, h, RGB(56, 189, 248), RGB(186, 230, 253));
        gfx_fill_rect(x, y + 270, w, h - 270, RGB(34, 197, 94));
        for (int i = 0; i < 2; i++) {
            int px = x + g_fl_pipe_x[i];
            int gp = g_fl_pipe_gap[i];
            gfx_fill_rect(px, y, 34, gp, RGB(21, 128, 61));
            gfx_rect(px, y, 34, gp, RGB(20, 83, 45));
            gfx_fill_rect(px, y + gp + 76, 34, 270 - (gp + 76), RGB(21, 128, 61));
            gfx_rect(px, y + gp + 76, 34, 270 - (gp + 76), RGB(20, 83, 45));
        }
        gfx_fill_circle(x + 74, y + g_fl_y + 7, 10, RGB(250, 204, 21));
        gfx_fill_circle(x + 78, y + g_fl_y + 4, 3, RGB(15, 23, 42));
        gfx_fill_rect(x + 82, y + g_fl_y + 6, 6, 4, RGB(234, 88, 12));
        char sc[40]; k_strcpy(sc, "Pts: "); k_itoa(g_fl_score, b); k_strcat(sc, b);
        k_strcat(sc, "  Recorde: "); k_itoa(g_fl_best, b); k_strcat(sc, b);
        gfx_draw_text_bold(x + 12, y + 10, sc, RGB(15, 23, 42));
        if (g_fl_over) {
            gfx_fill_rect(x + 70, y + 115, 216, 46, RGB(15, 23, 42));
            gfx_draw_text_bold(x + 92, y + 124, "GAME OVER! Clique/", RGB(248, 113, 113));
            gfx_draw_text(x + 112, y + 142, "Espaco p/ tentar", RGB(255, 255, 255));
        } else {
            gfx_draw_text(x + 12, y + 278, "Clique ou Espaco para voar!", RGB(15, 23, 42));
        }
    } else if (app == WIN_PIANO) {
        gfx_fill_rect(x, y, w, h, RGB(30, 41, 59));
        gfx_draw_text_bold(x + 16, y + 14, "AetherPiano - Intel HDA / PC Speaker", RGB(250, 204, 21));
        gfx_draw_text(x + 16, y + 32, "Brancas: A..L ;  |  Pretas: W E T Y U O P", RGB(147, 197, 253));
        int kw = 40, kx = x + 16, ky = y + 52;
        for (int i = 0; i < 10; i++) {
            bool act = (i == g_piano_active);
            gfx_fill_rect(kx + i * kw + 1, ky, kw - 2, 124, act ? RGB(147, 197, 253) : RGB(248, 250, 252));
            gfx_rect(kx + i * kw + 1, ky, kw - 2, 124, RGB(15, 23, 42));
            gfx_draw_text_bold(kx + i * kw + 8, ky + 88, PIANO_NAME[i], RGB(15, 23, 42));
            char kb[2] = { PIANO_KEY[i], '\0' };
            gfx_draw_text(kx + i * kw + 16, ky + 106, kb, RGB(37, 99, 235));
        }
        /* Draw black keys on top so they aren't clipped by the next white key */
        for (int i = 0; i < 9; i++) {
            if (PIANO_SHARP_FREQ[i] == 0) continue;
            bool sact = (i == g_piano_active_sharp);
            gfx_fill_rect(kx + i * kw + 28, ky, 24, 72, sact ? RGB(59, 130, 246) : RGB(15, 23, 42));
            gfx_rect(kx + i * kw + 28, ky, 24, 72, RGB(51, 65, 85));
        }
    } else if (app == WIN_STOPWATCH) {
        gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));
        uint32_t ms = g_sw_accum_ms + (g_sw_running ? (timer_get_ms() - g_sw_start_ms) : 0);
        uint32_t sec = ms / 1000U;
        uint32_t mn  = sec / 60U;
        uint32_t ds  = (ms / 100U) % 10U;
        char tb[24];
        k_utoa(mn, b, 10); k_strcpy(tb, mn < 10 ? "0" : ""); k_strcat(tb, b); k_strcat(tb, ":");
        k_utoa(sec % 60U, b, 10); if ((sec % 60U) < 10) k_strcat(tb, "0"); k_strcat(tb, b);
        k_strcat(tb, "."); k_utoa(ds, b, 10); k_strcat(tb, b);

        gfx_draw_text_bold(x + 20, y + 14, "Cronometro de Precisao", RGB(147, 197, 253));
        gfx_fill_rect(x + 16, y + 40, w - 32, 56, RGB(30, 41, 59));
        gfx_rect(x + 16, y + 40, w - 32, 56, RGB(59, 130, 246));
        gfx_draw_text_scale(x + 68, y + 52, tb, RGB(74, 222, 128), 2);

        for (int i = 0; i < g_sw_lap_cnt; i++) {
            char lb[28]; k_strcpy(lb, "Volta "); k_itoa(i + 1, b); k_strcat(lb, b); k_strcat(lb, ": ");
            k_utoa(g_sw_laps[i] / 1000U, b, 10); k_strcat(lb, b); k_strcat(lb, ".");
            k_utoa((g_sw_laps[i] / 100U) % 10U, b, 10); k_strcat(lb, b); k_strcat(lb, "s");
            gfx_draw_text(x + 24, y + 104 + i * 14, lb, RGB(226, 232, 240));
        }

        gfx_fill_rect(x + 16, y + 160, 98, 30, g_sw_running ? RGB(217, 119, 6) : RGB(21, 128, 61));
        gfx_draw_text_bold(x + 30, y + 168, g_sw_running ? "Pausar" : "Iniciar", RGB(255, 255, 255));
        gfx_fill_rect(x + 124, y + 160, 92, 30, RGB(37, 99, 235));
        gfx_draw_text_bold(x + 148, y + 168, "Volta", RGB(255, 255, 255));
        gfx_fill_rect(x + 226, y + 160, 92, 30, RGB(185, 28, 28));
        gfx_draw_text_bold(x + 252, y + 168, "Zerar", RGB(255, 255, 255));
    } else if (app == WIN_CONVERTER) {
        gfx_fill_rect(x, y, w, h, RGB(241, 245, 249));
        gfx_draw_text_bold(x + 16, y + 14, "Conversor Universal & IMC", RGB(30, 58, 138));
        gfx_fill_rect(x + 16, y + 40, w - 32, 26, RGB(37, 99, 235));
        gfx_draw_text_bold(x + 26, y + 46, CONV_TITLES[g_conv_mode], RGB(255, 255, 255));

        char line1[40], line2[40];
        k_strcpy(line1, "Entrada: "); k_itoa(g_conv_val, b); k_strcat(line1, b);
        int res = 0;
        if (g_conv_mode == 0)      { res = (g_conv_val * 9) / 5 + 32; k_strcpy(line2, "Resultado: "); k_itoa(res, b); k_strcat(line2, b); k_strcat(line2, " F"); }
        else if (g_conv_mode == 1) { res = (g_conv_val * 62) / 100;   k_strcpy(line2, "Resultado: "); k_itoa(res, b); k_strcat(line2, b); k_strcat(line2, " milhas"); }
        else if (g_conv_mode == 2) { res = g_conv_val * 1024;         k_strcpy(line2, "Resultado: "); k_itoa(res, b); k_strcat(line2, b); k_strcat(line2, " KB"); }
        else if (g_conv_mode == 3) { res = (g_conv_val * 18) / 100;   k_strcpy(line2, "Aprox: US$ "); k_itoa(res, b); k_strcat(line2, b); }
        else {
            res = (g_conv_val * 100) / 306; /* peso / (1.75^2) */
            k_strcpy(line2, "IMC: "); k_itoa(res, b); k_strcat(line2, b);
            k_strcat(line2, res < 18 ? " (Abaixo)" : (res < 25 ? " (Normal)" : " (Acima)"));
        }

        gfx_fill_rect(x + 16, y + 80, w - 32, 56, RGB(255, 255, 255));
        gfx_rect(x + 16, y + 80, w - 32, 56, RGB(148, 163, 184));
        gfx_draw_text_bold(x + 28, y + 90, line1, RGB(15, 23, 42));
        gfx_draw_text_bold(x + 28, y + 112, line2, RGB(21, 128, 61));

        gfx_fill_rect(x + 20, y + 150, 80, 30, RGB(185, 28, 28)); gfx_draw_text_bold(x + 48, y + 158, "-10", RGB(255, 255, 255));
        gfx_fill_rect(x + 108, y + 150, 62, 30, RGB(217, 119, 6)); gfx_draw_text_bold(x + 130, y + 158, "-1", RGB(255, 255, 255));
        gfx_fill_rect(x + 184, y + 150, 62, 30, RGB(21, 128, 61)); gfx_draw_text_bold(x + 206, y + 158, "+1", RGB(255, 255, 255));
        gfx_fill_rect(x + 254, y + 150, 80, 30, RGB(21, 128, 61)); gfx_draw_text_bold(x + 280, y + 158, "+10", RGB(255, 255, 255));
        gfx_draw_text(x + 16, y + 194, "Clique na barra azul p/ trocar modo", RGB(71, 85, 105));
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
    .win_w       = 360,
    .win_h       = 380,
    .title       = "Extras Aether",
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
            extra_app_get_meta((win_app_t)call->id, (char *)call->out_ptr, call->out_w, call->out_h);
            return 1;
        case AEX_OP_DRAW:
            if (!call) return 0;
            extra_app_draw((win_app_t)call->id, a, b, c, d);
            return 1;
        case AEX_OP_MOUSE:
            if (!call) return 0;
            return extra_app_handle_mouse((win_app_t)call->id, a, b, c, d, (const mouse_state_t *)call->ptr) ? 1 : 0;
        case AEX_OP_KEY:
            return extra_app_handle_key((win_app_t)(call ? call->id : b), (uint8_t)a) ? 1 : 0;
        case AEX_OP_TICK:
            return extra_app_tick((win_app_t)(call ? call->id : b), (uint32_t)a) ? 1 : 0;
        default:
            return 0;
    }
}
#endif
