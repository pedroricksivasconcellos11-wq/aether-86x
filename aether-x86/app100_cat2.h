#ifndef AETHER_APP100_CAT2_H
#define AETHER_APP100_CAT2_H

#include "app100_core.h"

static void cat2_simon_start(void) {
    g_u.simon.len = 1;
    g_u.simon.pos = 0;
    g_u.simon.state = 1; /* 1=playback, 2=input, 3=gameover */
    g_u.simon.lit = 255;
    g_u.simon.seq[0] = (int)(rng_next() & 3U);
    g_u.simon.next_ms = g_api->timer_get_ms() + 300U;
}

static void cat2_hanoi_reset(int discs) {
    if (discs < 3) discs = 3;
    if (discs > 6) discs = 6;
    g_u.hanoi.n_discs = discs;
    g_u.hanoi.sel_peg = -1;
    g_u.hanoi.moves = 0;
    g_u.hanoi.won = false;
    g_u.hanoi.cnt[0] = discs; g_u.hanoi.cnt[1] = 0; g_u.hanoi.cnt[2] = 0;
    for (int i = 0; i < discs; i++) g_u.hanoi.pegs[0][i] = discs - i;
}

static void cat2_lights_toggle(int r, int c) {
    static const int DR[5] = {0,-1,1,0,0}, DC[5] = {0,0,0,-1,1};
    for (int k = 0; k < 5; k++) {
        int nr = r + DR[k], nc = c + DC[k];
        if (nr >= 0 && nr < 5 && nc >= 0 && nc < 5) g_u.lights.g[nr][nc] ^= 1;
    }
}

static void cat2_lights_reset(void) {
    for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++) g_u.lights.g[r][c] = 0;
    for (int k = 0; k < 6 + g_u.lights.lvl * 2; k++) cat2_lights_toggle((int)(rng_next() % 5U), (int)(rng_next() % 5U));
    g_u.lights.moves = 0; g_u.lights.won = false;
}

static void cat2_bship_reset(void) {
    static const uint8_t SIZES[5] = {4, 3, 3, 2, 2};
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) g_u.bship.sea[r][c] = 0;
    for (int s = 0; s < 5; s++) {
        int placed = 0;
        for (int tries = 0; tries < 80 && !placed; tries++) {
            int dir = (int)(rng_next() & 1U);
            int r = (int)(rng_next() % 8U), c = (int)(rng_next() % 8U);
            int ok = 1;
            for (int k = 0; k < SIZES[s]; k++) {
                int rr = r + (dir ? k : 0), cc = c + (dir ? 0 : k);
                if (rr >= 8 || cc >= 8 || g_u.bship.sea[rr][cc]) { ok = 0; break; }
            }
            if (ok) {
                for (int k = 0; k < SIZES[s]; k++) g_u.bship.sea[r + (dir ? k : 0)][c + (dir ? 0 : k)] = 1;
                placed = 1;
            }
        }
    }
    g_u.bship.shots = 0; g_u.bship.hits = 0; g_u.bship.sunk = 0; g_u.bship.over = false;
}

static void cat2_flood_reset(void) {
    for (int r = 0; r < 10; r++) for (int c = 0; c < 10; c++) g_u.flood.g[r][c] = (uint8_t)(rng_next() % 6U);
    g_u.flood.moves = 0; g_u.flood.won = false;
}

static void cat2_flood_fill(uint8_t newc) {
    uint8_t oldc = g_u.flood.g[0][0];
    if (oldc == newc || g_u.flood.won) return;
    uint8_t qr[100], qc[100], vis[10][10];
    for (int r = 0; r < 10; r++) for (int c = 0; c < 10; c++) vis[r][c] = 0;
    int head = 0, tail = 0;
    qr[tail] = 0; qc[tail] = 0; tail++; vis[0][0] = 1;
    while (head < tail) {
        int r = qr[head], c = qc[head]; head++;
        g_u.flood.g[r][c] = newc;
        static const int DR[4] = {-1,1,0,0}, DC[4] = {0,0,-1,1};
        for (int k = 0; k < 4; k++) {
            int nr = r + DR[k], nc = c + DC[k];
            if (nr >= 0 && nr < 10 && nc >= 0 && nc < 10 && !vis[nr][nc] && g_u.flood.g[nr][nc] == oldc) {
                vis[nr][nc] = 1; qr[tail] = (uint8_t)nr; qc[tail] = (uint8_t)nc; tail++;
            }
        }
    }
    g_u.flood.moves++;
    bool ok = true;
    for (int r = 0; r < 10; r++) for (int c = 0; c < 10; c++) if (g_u.flood.g[r][c] != newc) ok = false;
    g_u.flood.won = ok;
}

static void cat2_mem_reset(void) {
    for (int i = 0; i < 16; i++) { g_u.mem.val[i] = (uint8_t)(i / 2); g_u.mem.rev[i] = 0; }
    for (int i = 15; i > 0; i--) {
        int j = (int)(rng_next() % (uint32_t)(i + 1));
        uint8_t t = g_u.mem.val[i]; g_u.mem.val[i] = g_u.mem.val[j]; g_u.mem.val[j] = t;
    }
    g_u.mem.first = -1; g_u.mem.second = -1; g_u.mem.moves = 0; g_u.mem.matches = 0; g_u.mem.hide_ms = 0;
}

static void cat2_mblitz_new(void) {
    for (int i = 0; i < 16; i++) { g_u.mblitz.num[i] = (uint8_t)(1U + (rng_next() % 15U)); g_u.mblitz.sel[i] = 0; }
    int a = (int)(rng_next() % 8U), b = 8 + (int)(rng_next() % 8U);
    g_u.mblitz.target = g_u.mblitz.num[a] + g_u.mblitz.num[b];
    if (rng_next() & 1U) g_u.mblitz.target += g_u.mblitz.num[(a + 3) % 16];
}

static void cat2_stroop_next(void) {
    g_u.stroop.word_i = (int)(rng_next() & 3U);
    g_u.stroop.ink_i = (int)(rng_next() & 3U);
    g_u.stroop.q_ms = g_api->timer_get_ms();
}

static void cat2_checkers_reset(void) {
    for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
        g_u.checkers.b[r][c] = 0;
        if ((r + c) & 1) {
            if (r < 3) g_u.checkers.b[r][c] = -1;
            else if (r > 4) g_u.checkers.b[r][c] = 1;
        }
    }
    g_u.checkers.sr = -1; g_u.checkers.sc = -1; g_u.checkers.turn = 1; g_u.checkers.winner = 0;
}

static void cat2_checkers_ai(void) {
    /* Prefer capture move, else advance */
    for (int cap = 1; cap >= 0; cap--) {
        for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
            int8_t p = g_u.checkers.b[r][c];
            if (p >= 0) continue;
            for (int dc = -1; dc <= 1; dc += 2) {
                int dr_list[2] = { 1, (p == -2) ? -1 : 1 };
                for (int di = 0; di < (p == -2 ? 2 : 1); di++) {
                    int dr = dr_list[di];
                    int nr = r + dr, nc = c + dc;
                    if (cap) {
                        int jr = r + 2 * dr, jc = c + 2 * dc;
                        if (jr >= 0 && jr < 8 && jc >= 0 && jc < 8 && g_u.checkers.b[nr][nc] > 0 && g_u.checkers.b[jr][jc] == 0) {
                            g_u.checkers.b[jr][jc] = (jr == 7) ? -2 : p;
                            g_u.checkers.b[nr][nc] = 0; g_u.checkers.b[r][c] = 0;
                            g_u.checkers.turn = 1; return;
                        }
                    } else if (nr >= 0 && nr < 8 && nc >= 0 && nc < 8 && g_u.checkers.b[nr][nc] == 0) {
                        g_u.checkers.b[nr][nc] = (nr == 7) ? -2 : p;
                        g_u.checkers.b[r][c] = 0;
                        g_u.checkers.turn = 1; return;
                    }
                }
            }
        }
    }
    g_u.checkers.winner = 1;
}

static int cat2_gomoku_check(uint8_t who) {
    static const int DR[4] = {0,1,1,1}, DC[4] = {1,0,1,-1};
    for (int r = 0; r < 9; r++) for (int c = 0; c < 9; c++) {
        if (g_u.gomoku.b[r][c] != who) continue;
        for (int d = 0; d < 4; d++) {
            int cnt = 1;
            for (int k = 1; k < 5; k++) {
                int nr = r + DR[d] * k, nc = c + DC[d] * k;
                if (nr >= 0 && nr < 9 && nc >= 0 && nc < 9 && g_u.gomoku.b[nr][nc] == who) cnt++;
                else break;
            }
            if (cnt >= 5) return 1;
        }
    }
    return 0;
}

static void cat2_gomoku_ai(void) {
    int br = -1, bc = -1, best = -1;
    for (int r = 0; r < 9; r++) for (int c = 0; c < 9; c++) {
        if (g_u.gomoku.b[r][c] != 0) continue;
        int sc = 4 - iabs32(r - 4) + 4 - iabs32(c - 4);
        for (int dr = -1; dr <= 1; dr++) for (int dc = -1; dc <= 1; dc++) {
            int nr = r + dr, nc = c + dc;
            if (nr >= 0 && nr < 9 && nc >= 0 && nc < 9) {
                if (g_u.gomoku.b[nr][nc] == 2) sc += 12;
                else if (g_u.gomoku.b[nr][nc] == 1) sc += 8;
            }
        }
        /* Check immediate win or block */
        g_u.gomoku.b[r][c] = 2; if (cat2_gomoku_check(2)) sc += 5000;
        g_u.gomoku.b[r][c] = 1; if (cat2_gomoku_check(1)) sc += 2000;
        g_u.gomoku.b[r][c] = 0;
        if (sc > best) { best = sc; br = r; bc = c; }
    }
    if (br >= 0) {
        g_u.gomoku.b[br][bc] = 2; g_u.gomoku.moves++;
        if (cat2_gomoku_check(2)) g_u.gomoku.winner = 2;
        else g_u.gomoku.turn = 1;
    }
}

static const uint8_t G_NONO[3][5][5] = {
    { {0,1,0,1,0},{1,1,1,1,1},{1,1,1,1,1},{0,1,1,1,0},{0,0,1,0,0} }, /* Coracao */
    { {0,0,1,0,0},{0,1,1,1,0},{1,1,1,1,1},{1,0,1,0,1},{1,1,1,1,1} }, /* Casa */
    { {1,0,1,0,1},{0,1,1,1,0},{1,1,1,1,1},{0,1,1,1,0},{1,0,1,0,1} }, /* Estrela */
};

static void cat2_yahtzee_roll(void) {
    if (g_u.yahtzee.rolls >= 3) return;
    for (int i = 0; i < 5; i++) if (!g_u.yahtzee.hold[i]) g_u.yahtzee.d[i] = 1 + (int)(rng_next() % 6U);
    g_u.yahtzee.rolls++;
}

static void cat2_init(int id) {
    g_f_count = 0; g_f_focus = 0; g_opt_a = 0; g_opt_b = 0; g_opt_c = 0;
    switch (id) {
        case 40: g_u.simon.best = 0; cat2_simon_start(); break;
        case 41: cat2_hanoi_reset(4); break;
        case 42: g_u.nim.rows[0] = 3; g_u.nim.rows[1] = 5; g_u.nim.rows[2] = 7; g_u.nim.turn = 0; g_u.nim.over = false; g_u.nim.cpu_won = false; break;
        case 43: g_u.lights.lvl = 1; cat2_lights_reset(); break;
        case 44: cat2_bship_reset(); break;
        case 45: g_u.dice.sides = 20; g_u.dice.qty = 2; for (int i=0;i<6;i++) g_u.dice.rolls[i] = 1 + (int)(rng_next() % 20U); g_u.dice.total = g_u.dice.rolls[0] + g_u.dice.rolls[1]; break;
        case 46: cat2_flood_reset(); break;
        case 47: g_u.mole.active = -1; g_u.mole.score = 0; g_u.mole.miss = 0; g_u.mole.running = true; g_u.mole.end_ms = g_api->timer_get_ms() + 30000U; g_u.mole.next_ms = g_api->timer_get_ms() + 200U; break;
        case 48: cat2_mem_reset(); break;
        case 49: g_u.mblitz.score = 0; g_u.mblitz.round = 1; cat2_mblitz_new(); break;
        case 50: g_u.stroop.score = 0; g_u.stroop.round = 0; g_u.stroop.done = false; cat2_stroop_next(); break;
        case 51: g_u.react.st = 0; g_u.react.tries = 0; g_u.react.best_ms = 9999U; break;
        case 52: g_u.type.sent_i = 0; g_u.type.pos = 0; g_u.type.errs = 0; g_u.type.wpm = 0; g_u.type.done = false; break;
        case 53: g_u.rps.my = -1; g_u.rps.cpu = -1; g_u.rps.w = 0; g_u.rps.l = 0; g_u.rps.t = 0; break;
        case 54: cat2_checkers_reset(); break;
        case 55: for (int r=0;r<9;r++) for (int c=0;c<9;c++) g_u.gomoku.b[r][c]=0; g_u.gomoku.turn=1; g_u.gomoku.winner=0; g_u.gomoku.moves=0; break;
        case 56: for (int r=0;r<5;r++) for (int c=0;c<5;c++) g_u.nono.g[r][c]=0; g_u.nono.won=false; break;
        case 57: g_u.flip.target = (uint8_t)(rng_next() & 0xFFU); g_u.flip.cur = 0; g_u.flip.round = 1; g_u.flip.score = 0; break;
        case 58: g_u.treas.tr = (int)(rng_next() & 7U); g_u.treas.tc = (int)(rng_next() & 7U); g_u.treas.tries = 0; g_u.treas.found = false; for (int r=0;r<8;r++) for (int c=0;c<8;c++) g_u.treas.dist[r][c]=-1; break;
        case 59: for (int i=0;i<6;i++) { g_u.yahtzee.used[i]=0; g_u.yahtzee.score[i]=0; } for(int i=0;i<5;i++) g_u.yahtzee.hold[i]=0; g_u.yahtzee.rolls=0; cat2_yahtzee_roll(); break;
    }
}

static void cat2_tick(int id, uint32_t now) {
    if (id == 40 && g_u.simon.state == 1 && (int32_t)(now - g_u.simon.next_ms) >= 0) {
        if (g_u.simon.lit != 255) {
            g_u.simon.lit = 255; g_u.simon.pos++;
            g_u.simon.next_ms = now + 150U;
            if (g_u.simon.pos >= g_u.simon.len) { g_u.simon.state = 2; g_u.simon.pos = 0; }
        } else {
            static const uint32_t TONE[4] = { 440, 554, 659, 880 };
            g_u.simon.lit = (uint8_t)g_u.simon.seq[g_u.simon.pos];
            sfx(TONE[g_u.simon.lit], 120);
            g_u.simon.next_ms = now + 380U;
        }
    } else if (id == 47 && g_u.mole.running) {
        if ((int32_t)(now - g_u.mole.end_ms) >= 0) { g_u.mole.running = false; g_u.mole.active = -1; }
        else if ((int32_t)(now - g_u.mole.next_ms) >= 0) {
            g_u.mole.active = (int)(rng_next() % 9U);
            g_u.mole.next_ms = now + 780U;
        }
    } else if (id == 48 && g_u.mem.hide_ms && (int32_t)(now - g_u.mem.hide_ms) >= 0) {
        g_u.mem.rev[g_u.mem.first] = 0; g_u.mem.rev[g_u.mem.second] = 0;
        g_u.mem.first = -1; g_u.mem.second = -1; g_u.mem.hide_ms = 0;
    } else if (id == 51 && g_u.react.st == 1 && (int32_t)(now - g_u.react.go_ms) >= 0) {
        g_u.react.st = 2; sfx(920, 40);
    }
}

static void cat2_draw(int id, int cx, int cy, int cw, int ch) {
    (void)cw; (void)ch;
    char buf[96], nb[16];
    switch (id) {
        case 40: { /* Simon */
            static const uint32_t ON[4] = { RGB(239,68,68), RGB(34,197,94), RGB(59,130,246), RGB(250,204,21) };
            static const uint32_t OFF[4]= { RGB(100,25,25), RGB(18,80,40), RGB(25,55,110), RGB(110,90,15) };
            for (int i = 0; i < 4; i++) {
                int bx = cx + 170 + (i % 2) * 155, by = cy + 68 + (i / 2) * 130;
                g_api->gfx_fill_rounded_rect(bx, by, 140, 116, 12, (g_u.simon.lit == i) ? ON[i] : OFF[i]);
                g_api->gfx_rect(bx, by, 140, 116, C_WHITE);
            }
            g_api->k_itoa(g_u.simon.len, nb); g_api->k_strcpy(buf, "Nivel: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.simon.best, nb); g_api->k_strcat(buf, "  |  Recorde: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 20, cy + 44, buf, C_YELLOW);
            g_api->gfx_draw_text_bold(cx + 170, cy + 340,
                g_u.simon.state==1 ? "Observe a sequencia..." : (g_u.simon.state==2 ? "Sua vez! Clique nas cores" : "Errou! Clique Novo Jogo"),
                g_u.simon.state==3 ? C_RED : C_GREEN);
            draw_btn(cx + 480, cy + 42, 130, 26, "Novo Jogo", C_ACCENT, C_BLACK);
            break;
        }
        case 41: { /* Hanoi */
            draw_btn(cx + 16, cy + 44, 90, 24, "3 Discos", g_u.hanoi.n_discs==3?C_ACCENT:C_PANEL, g_u.hanoi.n_discs==3?C_BLACK:C_WHITE);
            draw_btn(cx + 114, cy + 44, 90, 24, "4 Discos", g_u.hanoi.n_discs==4?C_ACCENT:C_PANEL, g_u.hanoi.n_discs==4?C_BLACK:C_WHITE);
            draw_btn(cx + 212, cy + 44, 90, 24, "5 Discos", g_u.hanoi.n_discs==5?C_ACCENT:C_PANEL, g_u.hanoi.n_discs==5?C_BLACK:C_WHITE);
            draw_btn(cx + 310, cy + 44, 90, 24, "6 Discos", g_u.hanoi.n_discs==6?C_ACCENT:C_PANEL, g_u.hanoi.n_discs==6?C_BLACK:C_WHITE);
            g_api->k_itoa(g_u.hanoi.moves, nb); g_api->k_strcpy(buf, "Movimentos: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 420, cy + 49, buf, C_YELLOW);
            for (int p = 0; p < 3; p++) {
                int px = cx + 110 + p * 205;
                uint32_t pcol = (g_u.hanoi.sel_peg == p) ? C_YELLOW : C_BORDER;
                g_api->gfx_fill_rect(px - 6, cy + 110, 12, 210, pcol);
                g_api->gfx_fill_rect(px - 80, cy + 320, 160, 12, pcol);
                for (int i = 0; i < g_u.hanoi.cnt[p]; i++) {
                    int d = g_u.hanoi.pegs[p][i];
                    int dw = 26 + d * 20;
                    uint32_t dc = RGB(60 + d * 30, 130 + (d & 1) * 80, 240 - d * 25);
                    g_api->gfx_fill_rounded_rect(px - dw / 2, cy + 296 - i * 26, dw, 22, 4, dc);
                }
            }
            if (g_u.hanoi.won) g_api->gfx_draw_text_bold(cx + 220, cy + 346, "PARABENS! Torre concluida!", C_GREEN);
            break;
        }
        case 42: { /* Nim vs IA */
            g_api->gfx_draw_text_bold(cx + 20, cy + 48, "Clique numa fileira para tirar 1, 2 ou 3 palitos (quem pegar o ultimo vence):", C_TEXT);
            for (int r = 0; r < 3; r++) {
                int ry = cy + 96 + r * 72;
                g_api->gfx_fill_rect(cx + 20, ry, 340, 54, C_CARD);
                for (int k = 0; k < g_u.nim.rows[r]; k++) g_api->gfx_fill_rect(cx + 36 + k * 34, ry + 10, 14, 34, C_YELLOW);
                draw_btn(cx + 375, ry + 12, 60, 30, "-1", C_ACCENT, C_BLACK);
                draw_btn(cx + 445, ry + 12, 60, 30, "-2", C_ACCENT, C_BLACK);
                draw_btn(cx + 515, ry + 12, 60, 30, "-3", C_ACCENT, C_BLACK);
            }
            if (g_u.nim.over) g_api->gfx_draw_text_bold(cx + 20, cy + 330, g_u.nim.cpu_won ? "IA venceu esta rodada!" : "Voce venceu a IA!", g_u.nim.cpu_won ? C_RED : C_GREEN);
            draw_btn(cx + 480, cy + 324, 120, 28, "Reiniciar", C_PANEL, C_WHITE);
            break;
        }
        case 43: { /* Lights Out */
            draw_btn(cx + 16, cy + 44, 110, 26, "Novo Tabuleiro", C_ACCENT, C_BLACK);
            g_api->k_itoa(g_u.lights.moves, nb); g_api->k_strcpy(buf, "Jogadas: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 146, cy + 49, buf, C_YELLOW);
            for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++) {
                int bx = cx + 170 + c * 60, by = cy + 84 + r * 54;
                g_api->gfx_fill_rounded_rect(bx, by, 54, 48, 6, g_u.lights.g[r][c] ? C_YELLOW : C_CARD);
                g_api->gfx_rect(bx, by, 54, 48, C_BORDER);
            }
            if (g_u.lights.won) g_api->gfx_draw_text_bold(cx + 220, cy + 362, "TODAS AS LUZES APAGADAS!", C_GREEN);
            break;
        }
        case 44: { /* Batalha Naval Solo 8x8 */
            draw_btn(cx + 16, cy + 44, 110, 24, "Novo Mapa", C_ACCENT, C_BLACK);
            g_api->k_itoa(g_u.bship.hits, nb); g_api->k_strcpy(buf, "Acertos: "); g_api->k_strcat(buf, nb);
            g_api->k_strcat(buf, "/14  |  Tiros: "); g_api->k_itoa(g_u.bship.shots, nb); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 146, cy + 48, buf, C_YELLOW);
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
                int bx = cx + 160 + c * 38, by = cy + 78 + r * 35;
                uint8_t v = g_u.bship.sea[r][c];
                uint32_t col = (v == 3) ? C_RED : ((v == 2) ? RGB(51,65,85) : RGB(14,74,110));
                g_api->gfx_fill_rect(bx, by, 35, 32, col);
                g_api->gfx_rect(bx, by, 35, 32, C_ACCENT);
                if (v == 3) g_api->gfx_draw_text_bold(bx + 12, by + 8, "X", C_YELLOW);
                else if (v == 2) g_api->gfx_draw_text(bx + 12, by + 8, ".", C_MUTED);
            }
            if (g_u.bship.over) g_api->gfx_draw_text_bold(cx + 190, cy + 365, "FROTA INIMIGA AFUNDADA!", C_GREEN);
            break;
        }
        case 45: { /* Dados RPG */
            static const int SIDES[6] = { 4, 6, 8, 10, 12, 20 };
            for (int i = 0; i < 6; i++) {
                g_api->k_itoa(SIDES[i], nb); g_api->k_strcpy(buf, "d"); g_api->k_strcat(buf, nb);
                draw_btn(cx + 16 + i * 98, cy + 44, 90, 26, buf, g_u.dice.sides == SIDES[i] ? C_ACCENT : C_PANEL, g_u.dice.sides == SIDES[i] ? C_BLACK : C_WHITE);
            }
            draw_btn(cx + 16, cy + 82, 120, 28, "Qtd -", C_PANEL, C_WHITE);
            draw_btn(cx + 146, cy + 82, 120, 28, "Qtd +", C_PANEL, C_WHITE);
            draw_btn(cx + 286, cy + 82, 180, 28, "ROLAR DADOS!", C_GREEN, C_BLACK);
            draw_card(cx + 16, cy + 122, cw - 32, 236, "Resultado da Rolagem");
            for (int i = 0; i < g_u.dice.qty; i++) {
                int bx = cx + 32 + i * 92;
                g_api->gfx_fill_rounded_rect(bx, cy + 170, 76, 76, 8, C_PANEL);
                g_api->gfx_rect(bx, cy + 170, 76, 76, C_YELLOW);
                g_api->k_itoa(g_u.dice.rolls[i], nb);
                g_api->gfx_draw_text_scale(bx + 20, cy + 194, nb, C_WHITE, 2);
            }
            g_api->k_itoa(g_u.dice.total, nb); g_api->k_strcpy(buf, "SOMA TOTAL = "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_scale(cx + 32, cy + 280, buf, C_GREEN, 2);
            break;
        }
        case 46: { /* Flood-It 10x10 */
            static const uint32_t PAL[6] = { C_RED, C_GREEN, C_ACCENT, C_YELLOW, C_PURPLE, C_ORANGE };
            for (int i = 0; i < 6; i++) g_api->gfx_fill_rounded_rect(cx + 16 + i * 56, cy + 44, 48, 28, 4, PAL[i]);
            g_api->k_itoa(g_u.flood.moves, nb); g_api->k_strcpy(buf, "Jogadas: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " / 22");
            g_api->gfx_draw_text_bold(cx + 368, cy + 50, buf, g_u.flood.moves <= 22 ? C_YELLOW : C_RED);
            draw_btn(cx + 510, cy + 44, 100, 26, "Reset", C_PANEL, C_WHITE);
            for (int r = 0; r < 10; r++) for (int c = 0; c < 10; c++)
                g_api->gfx_fill_rect(cx + 160 + c * 28, cy + 82 + r * 28, 27, 27, PAL[g_u.flood.g[r][c] % 6]);
            if (g_u.flood.won) g_api->gfx_draw_text_bold(cx + 210, cy + 366, "TABULEIRO INUNDADO!", C_GREEN);
            break;
        }
        case 47: { /* Whac-a-Mole */
            g_api->k_itoa(g_u.mole.score, nb); g_api->k_strcpy(buf, "Pontos: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 20, cy + 48, buf, C_GREEN);
            draw_btn(cx + 460, cy + 44, 140, 26, "Novo 30s", C_ACCENT, C_BLACK);
            for (int i = 0; i < 9; i++) {
                int bx = cx + 165 + (i % 3) * 105, by = cy + 86 + (i / 3) * 92;
                g_api->gfx_fill_rounded_rect(bx, by, 90, 78, 12, RGB(40, 28, 18));
                if (g_u.mole.active == i) g_api->gfx_fill_circle(bx + 45, by + 39, 26, C_ORANGE);
                g_api->gfx_rect(bx, by, 90, 78, C_BORDER);
            }
            if (!g_u.mole.running) g_api->gfx_draw_text_bold(cx + 210, cy + 366, "Tempo esgotado! Clique Novo 30s", C_YELLOW);
            break;
        }
        case 48: { /* Memoria 4x4 */
            static const char SYM[8][3] = { "@@","##","$$","%%","&&","**","++","==" };
            draw_btn(cx + 16, cy + 44, 110, 24, "Reiniciar", C_ACCENT, C_BLACK);
            g_api->k_itoa(g_u.mem.matches, nb); g_api->k_strcpy(buf, "Pares: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, "/8");
            g_api->gfx_draw_text_bold(cx + 150, cy + 48, buf, C_GREEN);
            for (int i = 0; i < 16; i++) {
                int bx = cx + 150 + (i % 4) * 86, by = cy + 80 + (i / 4) * 70;
                uint8_t st = g_u.mem.rev[i];
                g_api->gfx_fill_rounded_rect(bx, by, 76, 62, 6, st == 2 ? RGB(22,101,52) : (st == 1 ? C_ACCENT : C_CARD));
                g_api->gfx_rect(bx, by, 76, 62, C_BORDER);
                if (st) g_api->gfx_draw_text_scale(bx + 18, by + 18, SYM[g_u.mem.val[i] % 8], C_BLACK, 2);
                else g_api->gfx_draw_text_bold(bx + 32, by + 22, "?", C_MUTED);
            }
            break;
        }
        case 49: { /* Math Blitz */
            int sum = 0;
            for (int i = 0; i < 16; i++) if (g_u.mblitz.sel[i]) sum += g_u.mblitz.num[i];
            g_api->k_itoa(g_u.mblitz.target, nb); g_api->k_strcpy(buf, "ALVO: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(sum, nb); g_api->k_strcat(buf, "  |  Sua soma: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.mblitz.score, nb); g_api->k_strcat(buf, "  |  Pts: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 20, cy + 48, buf, C_YELLOW);
            for (int i = 0; i < 16; i++) {
                int bx = cx + 150 + (i % 4) * 86, by = cy + 82 + (i / 4) * 68;
                g_api->gfx_fill_rounded_rect(bx, by, 76, 58, 6, g_u.mblitz.sel[i] ? C_GREEN : C_CARD);
                g_api->k_itoa(g_u.mblitz.num[i], nb);
                g_api->gfx_draw_text_scale(bx + 22, by + 18, nb, g_u.mblitz.sel[i] ? C_BLACK : C_WHITE, 2);
            }
            break;
        }
        case 50: { /* Stroop */
            static const char *const CN[4] = { "VERMELHO", "VERDE", "AZUL", "AMARELO" };
            static const uint32_t CC[4] = { C_RED, C_GREEN, C_ACCENT, C_YELLOW };
            g_api->k_itoa(g_u.stroop.score, nb); g_api->k_strcpy(buf, "Acertos: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.stroop.round, nb); g_api->k_strcat(buf, " / 10 (clique na COR DA TINTA)");
            g_api->gfx_draw_text_bold(cx + 20, cy + 48, buf, C_TEXT);
            draw_card(cx + 120, cy + 86, 400, 140, "");
            g_api->gfx_draw_text_scale(cx + 200, cy + 138, CN[g_u.stroop.word_i], CC[g_u.stroop.ink_i], 3);
            for (int i = 0; i < 4; i++) draw_btn(cx + 40 + i * 145, cy + 256, 130, 38, CN[i], C_PANEL, C_WHITE);
            break;
        }
        case 51: { /* Tempo Reacao */
            uint32_t col = g_u.react.st == 2 ? C_GREEN : (g_u.react.st == 1 ? C_RED : C_PANEL);
            g_api->gfx_fill_rounded_rect(cx + 60, cy + 60, 520, 220, 12, col);
            g_api->gfx_draw_text_scale(cx + 120, cy + 148,
                g_u.react.st==2 ? "CLIQUE AGORA!" : (g_u.react.st==1 ? "AGUARDE O VERDE..." : "CLIQUE PARA INICIAR"), C_WHITE, 2);
            if (g_u.react.tries > 0) {
                g_api->k_itoa((int32_t)g_u.react.last_ms, nb); g_api->k_strcpy(buf, "Ultimo: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " ms");
                g_api->k_itoa((int32_t)g_u.react.best_ms, nb); g_api->k_strcat(buf, "  |  Melhor: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " ms");
                g_api->gfx_draw_text_bold(cx + 60, cy + 310, buf, C_YELLOW);
            }
            break;
        }
        case 52: { /* Digitacao WPM */
            static const char *const SENTS[3] = {
                "aether os roda cem aplicativos em assembly e c puro",
                "o sistema operacional inicia rapido no pendrive uefi",
                "teclado e mouse usb funcionam direto na placa mae"
            };
            const char *s = SENTS[g_u.type.sent_i % 3];
            draw_card(cx + 20, cy + 60, cw - 40, 150, "Digite a frase abaixo:");
            g_api->gfx_draw_text_bold(cx + 34, cy + 106, s, C_MUTED);
            char typed[64]; g_api->k_strncpy(typed, s, (size_t)(g_u.type.pos + 1));
            typed[g_u.type.pos] = '\0';
            g_api->gfx_draw_text_bold(cx + 34, cy + 144, typed, C_GREEN);
            g_api->k_itoa(g_u.type.wpm, nb); g_api->k_strcpy(buf, "Velocidade: "); g_api->k_strcat(buf, nb);
            g_api->k_strcat(buf, " WPM  |  Erros: "); g_api->k_itoa(g_u.type.errs, nb); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 20, cy + 240, buf, C_YELLOW);
            draw_btn(cx + 20, cy + 290, 140, 28, "Outra Frase", C_ACCENT, C_BLACK);
            break;
        }
        case 53: { /* RPSLS */
            static const char *const OP[5] = { "Pedra", "Papel", "Tesoura", "Lagarto", "Spock" };
            for (int i = 0; i < 5; i++) draw_btn(cx + 20 + i * 120, cy + 54, 110, 36, OP[i], C_ACCENT, C_BLACK);
            draw_card(cx + 20, cy + 114, cw - 40, 220, "Arena vs CPU");
            if (g_u.rps.my >= 0) {
                g_api->k_strcpy(buf, "Voce: "); g_api->k_strcat(buf, OP[g_u.rps.my]);
                g_api->k_strcat(buf, "   x   CPU: "); g_api->k_strcat(buf, OP[g_u.rps.cpu]);
                g_api->gfx_draw_text_scale(cx + 40, cy + 162, buf, C_YELLOW, 2);
            }
            g_api->k_itoa(g_u.rps.w, nb); g_api->k_strcpy(buf, "Vitorias: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.rps.l, nb); g_api->k_strcat(buf, "  |  Derrotas: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.rps.t, nb); g_api->k_strcat(buf, "  |  Empates: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 40, cy + 240, buf, C_GREEN);
            break;
        }
        case 54: { /* Damas 8x8 */
            draw_btn(cx + 16, cy + 44, 100, 24, "Reiniciar", C_PANEL, C_WHITE);
            g_api->gfx_draw_text_bold(cx + 130, cy + 48, g_u.checkers.winner ? "Fim de Jogo!" : "Sua vez (pecas Azuis, clique peca -> casa)", C_YELLOW);
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
                int bx = cx + 160 + c * 38, by = cy + 78 + r * 36;
                uint32_t bg = ((r + c) & 1) ? RGB(55, 65, 81) : RGB(226, 232, 240);
                if (g_u.checkers.sr == r && g_u.checkers.sc == c) bg = C_YELLOW;
                g_api->gfx_fill_rect(bx, by, 38, 36, bg);
                int8_t p = g_u.checkers.b[r][c];
                if (p != 0) {
                    g_api->gfx_fill_circle(bx + 19, by + 18, 13, p > 0 ? C_ACCENT : C_RED);
                    if (p == 2 || p == -2) g_api->gfx_draw_text_bold(bx + 15, by + 11, "K", C_YELLOW);
                }
            }
            break;
        }
        case 55: { /* Gomoku 9x9 */
            draw_btn(cx + 16, cy + 44, 100, 24, "Reiniciar", C_PANEL, C_WHITE);
            g_api->gfx_draw_text_bold(cx + 130, cy + 48,
                g_u.gomoku.winner==1 ? "VOCE VENCEU (5 em linha)!" : (g_u.gomoku.winner==2 ? "IA VENCEU!" : "Forme 5 em linha (Preto vs Branco)"),
                g_u.gomoku.winner==1 ? C_GREEN : C_YELLOW);
            g_api->gfx_fill_rect(cx + 150, cy + 76, 306, 306, RGB(180, 140, 80));
            for (int r = 0; r < 9; r++) for (int c = 0; c < 9; c++) {
                int gx = cx + 167 + c * 34, gy = cy + 93 + r * 34;
                g_api->gfx_rect(gx - 17, gy - 17, 34, 34, RGB(90, 65, 35));
                if (g_u.gomoku.b[r][c] == 1) g_api->gfx_fill_circle(gx, gy, 12, C_BLACK);
                else if (g_u.gomoku.b[r][c] == 2) g_api->gfx_fill_circle(gx, gy, 12, C_WHITE);
            }
            break;
        }
        case 56: { /* Nonogram 5x5 */
            draw_btn(cx + 16, cy + 44, 130, 24, "Proximo Puzzle", C_ACCENT, C_BLACK);
            g_api->gfx_draw_text(cx + 160, cy + 48, "Clique esq=preencher | dir=X", C_MUTED);
            for (int r = 0; r < 5; r++) {
                int cnt = 0; buf[0] = '\0';
                for (int c = 0; c < 5; c++) {
                    if (G_NONO[g_u.nono.puz % 3][r][c]) cnt++;
                    else if (cnt) { g_api->k_itoa(cnt, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " "); cnt = 0; }
                }
                if (cnt || !buf[0]) { g_api->k_itoa(cnt, nb); g_api->k_strcat(buf, nb); }
                g_api->gfx_draw_text_bold(cx + 130, cy + 128 + r * 48, buf, C_YELLOW);
            }
            for (int c = 0; c < 5; c++) {
                int cnt = 0; buf[0] = '\0';
                for (int r = 0; r < 5; r++) {
                    if (G_NONO[g_u.nono.puz % 3][r][c]) cnt++;
                    else if (cnt) { g_api->k_itoa(cnt, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " "); cnt = 0; }
                }
                if (cnt || !buf[0]) { g_api->k_itoa(cnt, nb); g_api->k_strcat(buf, nb); }
                g_api->gfx_draw_text_bold(cx + 196 + c * 52, cy + 92, buf, C_ACCENT);
            }
            for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++) {
                int bx = cx + 190 + c * 52, by = cy + 114 + r * 48;
                uint8_t v = g_u.nono.g[r][c];
                g_api->gfx_fill_rect(bx, by, 48, 44, v == 1 ? C_ACCENT : C_CARD);
                g_api->gfx_rect(bx, by, 48, 44, C_BORDER);
                if (v == 2) g_api->gfx_draw_text_bold(bx + 18, by + 14, "X", C_RED);
            }
            if (g_u.nono.won) g_api->gfx_draw_text_bold(cx + 190, cy + 362, "FIGURA COMPLETA!", C_GREEN);
            break;
        }
        case 57: { /* Flip-Flop Byte */
            g_api->k_itoa(g_u.flip.target, nb); g_api->k_strcpy(buf, "MONTE O NUMERO: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.flip.cur, nb); g_api->k_strcat(buf, "  |  Atual: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.flip.score, nb); g_api->k_strcat(buf, "  |  Pts: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_scale(cx + 24, cy + 64, buf, C_YELLOW, 2);
            for (int bit = 7; bit >= 0; bit--) {
                int bx = cx + 28 + (7 - bit) * 73, by = cy + 150;
                bool on = (g_u.flip.cur >> bit) & 1U;
                g_api->gfx_fill_rounded_rect(bx, by, 65, 90, 6, on ? C_GREEN : C_CARD);
                g_api->gfx_rect(bx, by, 65, 90, C_ACCENT);
                g_api->gfx_draw_text_scale(bx + 22, by + 18, on ? "1" : "0", on ? C_BLACK : C_WHITE, 2);
                g_api->k_itoa(1 << bit, nb); g_api->gfx_draw_text_bold(bx + 16, by + 62, nb, on ? C_BLACK : C_MUTED);
            }
            break;
        }
        case 58: { /* Caca ao Tesouro */
            draw_btn(cx + 16, cy + 44, 100, 24, "Novo Mapa", C_ACCENT, C_BLACK);
            g_api->k_itoa(g_u.treas.tries, nb); g_api->k_strcpy(buf, "Tentativas: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 140, cy + 48, g_u.treas.found ? "TESOURO ENCONTRADO!" : buf, g_u.treas.found ? C_GREEN : C_YELLOW);
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++) {
                int bx = cx + 160 + c * 38, by = cy + 78 + r * 35;
                int8_t d = g_u.treas.dist[r][c];
                uint32_t col = (d == 0) ? C_YELLOW : (d > 0 && d <= 2 ? C_RED : (d > 2 && d <= 4 ? C_ORANGE : (d > 4 ? C_ACCENT : C_CARD)));
                g_api->gfx_fill_rect(bx, by, 35, 32, col);
                if (d >= 0) { g_api->k_itoa(d, nb); g_api->gfx_draw_text_bold(bx + 12, by + 8, d == 0 ? "$" : nb, C_BLACK); }
            }
            break;
        }
        case 59: { /* Yahtzee */
            draw_btn(cx + 16, cy + 44, 130, 28, "Rolar Dados", g_u.yahtzee.rolls < 3 ? C_GREEN : C_PANEL, C_BLACK);
            draw_btn(cx + 156, cy + 44, 110, 28, "Novo Jogo", C_PANEL, C_WHITE);
            g_api->k_itoa(3 - g_u.yahtzee.rolls, nb); g_api->k_strcpy(buf, "Rolagens rest.: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 286, cy + 50, buf, C_YELLOW);
            for (int i = 0; i < 5; i++) {
                int bx = cx + 30 + i * 116;
                g_api->gfx_fill_rounded_rect(bx, cy + 88, 96, 86, 8, g_u.yahtzee.hold[i] ? C_YELLOW : C_CARD);
                g_api->k_itoa(g_u.yahtzee.d[i], nb);
                g_api->gfx_draw_text_scale(bx + 34, cy + 114, nb, g_u.yahtzee.hold[i] ? C_BLACK : C_WHITE, 2);
                g_api->gfx_draw_text(bx + 20, cy + 154, g_u.yahtzee.hold[i] ? "TRAVADO" : "Clique", g_u.yahtzee.hold[i] ? C_BLACK : C_MUTED);
            }
            int tot = 0;
            for (int i = 0; i < 6; i++) {
                tot += g_u.yahtzee.score[i];
                g_api->k_itoa(i + 1, nb); g_api->k_strcpy(buf, "Face "); g_api->k_strcat(buf, nb);
                if (g_u.yahtzee.used[i]) { g_api->k_strcat(buf, ": "); g_api->k_itoa(g_u.yahtzee.score[i], nb); g_api->k_strcat(buf, nb); }
                else g_api->k_strcat(buf, " (Pontuar)");
                draw_btn(cx + 30 + (i % 3) * 190, cy + 196 + (i / 3) * 52, 180, 40, buf, g_u.yahtzee.used[i] ? C_PANEL : C_ACCENT, g_u.yahtzee.used[i] ? C_MUTED : C_BLACK);
            }
            g_api->k_itoa(tot, nb); g_api->k_strcpy(buf, "Placar Total: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 324, buf, C_GREEN);
            break;
        }
    }
}

static bool cat2_mouse(int id, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)cw; (void)ch;
    if (id == 56 && ms->right_pressed) {
        for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++)
            if (hit(ms, cx + 190 + c * 52, cy + 114 + r * 48, 48, 44)) {
                g_u.nono.g[r][c] = (g_u.nono.g[r][c] == 2) ? 0 : 2; return true;
            }
        return false;
    }
    if (!ms->left_pressed) return false;
    switch (id) {
        case 40:
            if (hit(ms, cx + 480, cy + 42, 130, 26)) { cat2_simon_start(); return true; }
            if (g_u.simon.state == 2) {
                static const uint32_t TONE[4] = { 440, 554, 659, 880 };
                for (int i = 0; i < 4; i++) {
                    int bx = cx + 170 + (i % 2) * 155, by = cy + 68 + (i / 2) * 130;
                    if (hit(ms, bx, by, 140, 116)) {
                        sfx(TONE[i], 90);
                        if (i == g_u.simon.seq[g_u.simon.pos]) {
                            g_u.simon.pos++;
                            if (g_u.simon.pos >= g_u.simon.len) {
                                if (g_u.simon.len > g_u.simon.best) g_u.simon.best = g_u.simon.len;
                                if (g_u.simon.len < 31) g_u.simon.seq[g_u.simon.len++] = (int)(rng_next() & 3U);
                                g_u.simon.pos = 0; g_u.simon.state = 1; g_u.simon.next_ms = g_api->timer_get_ms() + 450U;
                            }
                        } else { sfx(180, 200); g_u.simon.state = 3; }
                        return true;
                    }
                }
            }
            return false;
        case 41:
            for (int d = 3; d <= 6; d++) if (hit(ms, cx + 16 + (d - 3) * 98, cy + 44, 90, 24)) { cat2_hanoi_reset(d); return true; }
            for (int p = 0; p < 3; p++) {
                int px = cx + 110 + p * 205;
                if (hit(ms, px - 80, cy + 100, 160, 232)) {
                    if (g_u.hanoi.sel_peg < 0) { if (g_u.hanoi.cnt[p] > 0) g_u.hanoi.sel_peg = p; }
                    else {
                        int s = g_u.hanoi.sel_peg;
                        if (s != p && g_u.hanoi.cnt[s] > 0) {
                            int top = g_u.hanoi.pegs[s][g_u.hanoi.cnt[s] - 1];
                            if (g_u.hanoi.cnt[p] == 0 || g_u.hanoi.pegs[p][g_u.hanoi.cnt[p] - 1] > top) {
                                g_u.hanoi.pegs[p][g_u.hanoi.cnt[p]++] = top;
                                g_u.hanoi.cnt[s]--; g_u.hanoi.moves++; sfx(620, 18);
                                if (g_u.hanoi.cnt[2] == g_u.hanoi.n_discs) g_u.hanoi.won = true;
                            }
                        }
                        g_u.hanoi.sel_peg = -1;
                    }
                    return true;
                }
            }
            return false;
        case 42:
            if (hit(ms, cx + 480, cy + 324, 120, 28)) { cat2_init(42); return true; }
            if (g_u.nim.over) return false;
            for (int r = 0; r < 3; r++) {
                int ry = cy + 96 + r * 72;
                for (int take = 1; take <= 3; take++) {
                    if (hit(ms, cx + 375 + (take - 1) * 70, ry + 12, 60, 30) && g_u.nim.rows[r] >= take) {
                        g_u.nim.rows[r] -= take;
                        if (g_u.nim.rows[0] + g_u.nim.rows[1] + g_u.nim.rows[2] == 0) { g_u.nim.over = true; g_u.nim.cpu_won = false; return true; }
                        /* CPU move */
                        int xr = g_u.nim.rows[0] ^ g_u.nim.rows[1] ^ g_u.nim.rows[2];
                        int moved = 0;
                        for (int i = 0; i < 3 && !moved; i++) {
                            int tgt = g_u.nim.rows[i] ^ xr;
                            if (tgt < g_u.nim.rows[i] && (g_u.nim.rows[i] - tgt) <= 3) { g_u.nim.rows[i] = tgt; moved = 1; }
                        }
                        for (int i = 0; i < 3 && !moved; i++) if (g_u.nim.rows[i] > 0) { g_u.nim.rows[i]--; moved = 1; }
                        if (g_u.nim.rows[0] + g_u.nim.rows[1] + g_u.nim.rows[2] == 0) { g_u.nim.over = true; g_u.nim.cpu_won = true; }
                        return true;
                    }
                }
            }
            return false;
        case 43:
            if (hit(ms, cx + 16, cy + 44, 110, 26)) { cat2_lights_reset(); return true; }
            for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++)
                if (hit(ms, cx + 170 + c * 60, cy + 84 + r * 54, 54, 48)) {
                    cat2_lights_toggle(r, c); g_u.lights.moves++; sfx(700, 14);
                    bool ok = true; for (int rr=0;rr<5;rr++) for (int cc=0;cc<5;cc++) if (g_u.lights.g[rr][cc]) ok = false;
                    g_u.lights.won = ok; return true;
                }
            return false;
        case 44:
            if (hit(ms, cx + 16, cy + 44, 110, 24)) { cat2_bship_reset(); return true; }
            if (g_u.bship.over) return false;
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++)
                if (hit(ms, cx + 160 + c * 38, cy + 78 + r * 35, 35, 32) && g_u.bship.sea[r][c] < 2) {
                    g_u.bship.shots++;
                    if (g_u.bship.sea[r][c] == 1) { g_u.bship.sea[r][c] = 3; g_u.bship.hits++; sfx(880, 40); }
                    else { g_u.bship.sea[r][c] = 2; sfx(280, 20); }
                    int rem = 0; for (int rr=0;rr<8;rr++) for (int cc=0;cc<8;cc++) if (g_u.bship.sea[rr][cc]==1) rem++;
                    if (rem == 0) g_u.bship.over = true;
                    return true;
                }
            return false;
        case 45: {
            static const int SIDES[6] = { 4, 6, 8, 10, 12, 20 };
            for (int i = 0; i < 6; i++) if (hit(ms, cx + 16 + i * 98, cy + 44, 90, 26)) g_u.dice.sides = SIDES[i];
            if (hit(ms, cx + 16, cy + 82, 120, 28) && g_u.dice.qty > 1) g_u.dice.qty--;
            if (hit(ms, cx + 146, cy + 82, 120, 28) && g_u.dice.qty < 6) g_u.dice.qty++;
            g_u.dice.total = 0;
            for (int i = 0; i < g_u.dice.qty; i++) {
                g_u.dice.rolls[i] = 1 + (int)(rng_next() % (uint32_t)g_u.dice.sides);
                g_u.dice.total += g_u.dice.rolls[i];
            }
            sfx(680, 20); return true;
        }
        case 46:
            if (hit(ms, cx + 510, cy + 44, 100, 26)) { cat2_flood_reset(); return true; }
            for (int i = 0; i < 6; i++) if (hit(ms, cx + 16 + i * 56, cy + 44, 48, 28)) { cat2_flood_fill((uint8_t)i); return true; }
            return false;
        case 47:
            if (hit(ms, cx + 460, cy + 44, 140, 26)) { cat2_init(47); return true; }
            if (g_u.mole.running && g_u.mole.active >= 0) {
                int i = g_u.mole.active;
                int bx = cx + 165 + (i % 3) * 105, by = cy + 86 + (i / 3) * 92;
                if (hit(ms, bx, by, 90, 78)) { g_u.mole.score++; g_u.mole.active = -1; sfx(920, 20); return true; }
            }
            return false;
        case 48:
            if (hit(ms, cx + 16, cy + 44, 110, 24)) { cat2_mem_reset(); return true; }
            if (g_u.mem.hide_ms) return false;
            for (int i = 0; i < 16; i++) {
                int bx = cx + 150 + (i % 4) * 86, by = cy + 80 + (i / 4) * 70;
                if (hit(ms, bx, by, 76, 62) && g_u.mem.rev[i] == 0) {
                    g_u.mem.rev[i] = 1; sfx(620, 15);
                    if (g_u.mem.first < 0) g_u.mem.first = i;
                    else {
                        g_u.mem.second = i; g_u.mem.moves++;
                        if (g_u.mem.val[g_u.mem.first] == g_u.mem.val[i]) {
                            g_u.mem.rev[g_u.mem.first] = 2; g_u.mem.rev[i] = 2;
                            g_u.mem.matches++; g_u.mem.first = -1; g_u.mem.second = -1; sfx(940, 40);
                        } else g_u.mem.hide_ms = g_api->timer_get_ms() + 650U;
                    }
                    return true;
                }
            }
            return false;
        case 49:
            for (int i = 0; i < 16; i++) {
                int bx = cx + 150 + (i % 4) * 86, by = cy + 82 + (i / 4) * 68;
                if (hit(ms, bx, by, 76, 58)) {
                    g_u.mblitz.sel[i] ^= 1;
                    int s = 0; for (int k=0;k<16;k++) if (g_u.mblitz.sel[k]) s += g_u.mblitz.num[k];
                    if (s == g_u.mblitz.target) { g_u.mblitz.score += 10; sfx(880, 45); cat2_mblitz_new(); }
                    return true;
                }
            }
            return false;
        case 50:
            for (int i = 0; i < 4; i++) if (hit(ms, cx + 40 + i * 145, cy + 256, 130, 38)) {
                if (i == g_u.stroop.ink_i) { g_u.stroop.score++; sfx(800, 20); } else sfx(220, 40);
                g_u.stroop.round++;
                if (g_u.stroop.round >= 10) { g_u.stroop.score = 0; g_u.stroop.round = 0; }
                cat2_stroop_next(); return true;
            }
            return false;
        case 51:
            if (hit(ms, cx + 60, cy + 60, 520, 220)) {
                if (g_u.react.st == 0) {
                    g_u.react.st = 1; g_u.react.go_ms = g_api->timer_get_ms() + 1200U + (rng_next() % 2000U);
                } else if (g_u.react.st == 2) {
                    uint32_t dt = g_api->timer_get_ms() - g_u.react.go_ms;
                    g_u.react.last_ms = dt; if (dt < g_u.react.best_ms) g_u.react.best_ms = dt;
                    g_u.react.tries++; g_u.react.st = 0;
                } else g_u.react.st = 0;
                return true;
            }
            return false;
        case 52:
            if (hit(ms, cx + 20, cy + 290, 140, 28)) {
                g_u.type.sent_i = (g_u.type.sent_i + 1) % 3; g_u.type.pos = 0; g_u.type.errs = 0; return true;
            }
            return false;
        case 53:
            for (int i = 0; i < 5; i++) if (hit(ms, cx + 20 + i * 120, cy + 54, 110, 36)) {
                int c = (int)(rng_next() % 5U);
                g_u.rps.my = i; g_u.rps.cpu = c;
                if (i == c) g_u.rps.t++;
                else if ((i==0&&(c==2||c==3))||(i==1&&(c==0||c==4))||(i==2&&(c==1||c==3))||(i==3&&(c==1||c==4))||(i==4&&(c==0||c==2))) { g_u.rps.w++; sfx(820, 25); }
                else { g_u.rps.l++; sfx(260, 25); }
                return true;
            }
            return false;
        case 54:
            if (hit(ms, cx + 16, cy + 44, 100, 24)) { cat2_checkers_reset(); return true; }
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++)
                if (hit(ms, cx + 160 + c * 38, cy + 78 + r * 36, 38, 36)) {
                    if (g_u.checkers.b[r][c] > 0) { g_u.checkers.sr = r; g_u.checkers.sc = c; return true; }
                    if (g_u.checkers.sr >= 0 && g_u.checkers.b[r][c] == 0) {
                        int dr = r - g_u.checkers.sr, dc = c - g_u.checkers.sc;
                        int8_t p = g_u.checkers.b[g_u.checkers.sr][g_u.checkers.sc];
                        bool dir_ok = (p == 2) ? (iabs32(dr) == iabs32(dc)) : (dr == -1 || dr == -2);
                        if (dir_ok && iabs32(dr) == 1 && iabs32(dc) == 1) {
                            g_u.checkers.b[r][c] = (r == 0) ? 2 : p; g_u.checkers.b[g_u.checkers.sr][g_u.checkers.sc] = 0;
                            g_u.checkers.sr = -1; cat2_checkers_ai(); return true;
                        } else if (dir_ok && iabs32(dr) == 2 && iabs32(dc) == 2) {
                            int mr = (r + g_u.checkers.sr) / 2, mc = (c + g_u.checkers.sc) / 2;
                            if (g_u.checkers.b[mr][mc] < 0) {
                                g_u.checkers.b[r][c] = (r == 0) ? 2 : p; g_u.checkers.b[mr][mc] = 0; g_u.checkers.b[g_u.checkers.sr][g_u.checkers.sc] = 0;
                                g_u.checkers.sr = -1; sfx(880, 25); cat2_checkers_ai(); return true;
                            }
                        }
                    }
                    return false;
                }
            return false;
        case 55:
            if (hit(ms, cx + 16, cy + 44, 100, 24)) { cat2_init(55); return true; }
            if (g_u.gomoku.winner) return false;
            for (int r = 0; r < 9; r++) for (int c = 0; c < 9; c++)
                if (hit(ms, cx + 150 + c * 34, cy + 76 + r * 34, 34, 34) && g_u.gomoku.b[r][c] == 0) {
                    g_u.gomoku.b[r][c] = 1; g_u.gomoku.moves++;
                    if (cat2_gomoku_check(1)) { g_u.gomoku.winner = 1; sfx(960, 60); }
                    else cat2_gomoku_ai();
                    return true;
                }
            return false;
        case 56:
            if (hit(ms, cx + 16, cy + 44, 130, 24)) {
                g_u.nono.puz = (g_u.nono.puz + 1) % 3;
                for (int r=0;r<5;r++) for (int c=0;c<5;c++) g_u.nono.g[r][c]=0;
                g_u.nono.won = false; return true;
            }
            for (int r = 0; r < 5; r++) for (int c = 0; c < 5; c++)
                if (hit(ms, cx + 190 + c * 52, cy + 114 + r * 48, 48, 44)) {
                    g_u.nono.g[r][c] = (g_u.nono.g[r][c] == 1) ? 0 : 1;
                    bool ok = true;
                    for (int rr=0;rr<5;rr++) for (int cc=0;cc<5;cc++)
                        if (((g_u.nono.g[rr][cc] == 1) ? 1 : 0) != G_NONO[g_u.nono.puz % 3][rr][cc]) ok = false;
                    g_u.nono.won = ok; if (ok) sfx(960, 60);
                    return true;
                }
            return false;
        case 57:
            for (int bit = 7; bit >= 0; bit--) {
                int bx = cx + 28 + (7 - bit) * 73;
                if (hit(ms, bx, cy + 150, 65, 90)) {
                    g_u.flip.cur ^= (uint8_t)(1U << bit);
                    if (g_u.flip.cur == g_u.flip.target) {
                        g_u.flip.score += 10; sfx(880, 40);
                        g_u.flip.target = (uint8_t)(rng_next() & 0xFFU); g_u.flip.cur = 0;
                    }
                    return true;
                }
            }
            return false;
        case 58:
            if (hit(ms, cx + 16, cy + 44, 100, 24)) { cat2_init(58); return true; }
            if (g_u.treas.found) return false;
            for (int r = 0; r < 8; r++) for (int c = 0; c < 8; c++)
                if (hit(ms, cx + 160 + c * 38, cy + 78 + r * 35, 35, 32)) {
                    int d = iabs32(r - g_u.treas.tr) + iabs32(c - g_u.treas.tc);
                    g_u.treas.dist[r][c] = (int8_t)d; g_u.treas.tries++;
                    if (d == 0) { g_u.treas.found = true; sfx(980, 70); } else sfx(440 + (8 - d) * 30, 15);
                    return true;
                }
            return false;
        case 59:
            if (hit(ms, cx + 16, cy + 44, 130, 28)) { cat2_yahtzee_roll(); sfx(640, 20); return true; }
            if (hit(ms, cx + 156, cy + 44, 110, 28)) { cat2_init(59); return true; }
            for (int i = 0; i < 5; i++) if (hit(ms, cx + 30 + i * 116, cy + 88, 96, 86)) { g_u.yahtzee.hold[i] ^= 1; return true; }
            for (int i = 0; i < 6; i++)
                if (!g_u.yahtzee.used[i] && hit(ms, cx + 30 + (i % 3) * 190, cy + 196 + (i / 3) * 52, 180, 40)) {
                    int sum = 0; for (int k = 0; k < 5; k++) if (g_u.yahtzee.d[k] == i + 1) sum += (i + 1);
                    g_u.yahtzee.score[i] = sum; g_u.yahtzee.used[i] = 1;
                    g_u.yahtzee.rolls = 0; for (int k=0;k<5;k++) g_u.yahtzee.hold[k] = 0;
                    cat2_yahtzee_roll(); sfx(780, 25); return true;
                }
            return false;
    }
    return false;
}

static bool cat2_key(int id, uint8_t k) {
    if (id == 52) {
        static const char *const SENTS[3] = {
            "aether os roda cem aplicativos em assembly e c puro",
            "o sistema operacional inicia rapido no pendrive uefi",
            "teclado e mouse usb funcionam direto na placa mae"
        };
        const char *s = SENTS[g_u.type.sent_i % 3];
        if (g_u.type.pos == 0) g_u.type.start_ms = g_api->timer_get_ms();
        if ((char)k == s[g_u.type.pos]) {
            g_u.type.pos++;
            uint32_t dt = g_api->timer_get_ms() - g_u.type.start_ms;
            if (dt > 500U) g_u.type.wpm = (int)((uint32_t)g_u.type.pos * 12000U / dt);
            if (!s[g_u.type.pos]) { sfx(920, 50); g_u.type.sent_i = (g_u.type.sent_i + 1) % 3; g_u.type.pos = 0; }
        } else if (k >= 32 && k < 127) g_u.type.errs++;
        return true;
    }
    return false;
}

#endif
