#ifndef AETHER_APP100_CAT4_H
#define AETHER_APP100_CAT4_H

#include "app100_core.h"

static void cat4_hex3(uint8_t r, uint8_t g, uint8_t b, char *out) {
    static const char H[] = "0123456789ABCDEF";
    out[0] = '#';
    out[1] = H[(r >> 4) & 15]; out[2] = H[r & 15];
    out[3] = H[(g >> 4) & 15]; out[4] = H[g & 15];
    out[5] = H[(b >> 4) & 15]; out[6] = H[b & 15];
    out[7] = '\0';
}

static void cat4_ca1d_reset(int rule) {
    for (int r = 0; r < 64; r++) for (int c = 0; c < 64; c++) g_u.ca1d.row[r][c] = 0;
    g_u.ca1d.row[0][32] = 1;
    g_u.ca1d.cur_r = 0;
    g_u.ca1d.rule = rule;
    g_u.ca1d.run = true;
}

static void cat4_ca1d_step(void) {
    if (g_u.ca1d.cur_r >= 63) { g_u.ca1d.run = false; return; }
    int r = g_u.ca1d.cur_r;
    for (int c = 0; c < 64; c++) {
        int l = g_u.ca1d.row[r][(c + 63) & 63];
        int m = g_u.ca1d.row[r][c];
        int rt = g_u.ca1d.row[r][(c + 1) & 63];
        int pat = (l << 2) | (m << 1) | rt;
        g_u.ca1d.row[r + 1][c] = (uint8_t)((g_u.ca1d.rule >> pat) & 1);
    }
    g_u.ca1d.cur_r++;
}

static void cat4_balls_reset(void) {
    static const uint32_t COLS[6] = { C_ACCENT, C_GREEN, C_YELLOW, C_ORANGE, C_RED, C_PURPLE };
    g_u.balls.cnt = 6; g_u.balls.grav = 1; g_u.balls.pause = false;
    for (int i = 0; i < 12; i++) {
        g_u.balls.x[i] = 60 + (i % 6) * 84;
        g_u.balls.y[i] = 50 + (i / 6) * 40;
        g_u.balls.vx[i] = (i & 1) ? 3 : -3;
        g_u.balls.vy[i] = (i % 3) + 1;
        g_u.balls.col[i] = COLS[i % 6];
    }
}

static void cat4_init(int id) {
    g_f_focus = 0; g_opt_a = 0; g_opt_b = 0; g_opt_c = 0;
    switch (id) {
        case 80: g_f_count = 0; g_opt_a = 56; g_opt_b = 189; g_opt_c = 248; break;
        case 81: g_f_count = 0; g_opt_a = 56; g_opt_b = 189; g_opt_c = 248; break;
        case 82: g_f_count = 2; app_set_field(0, "245 245 245"); app_set_field(1, "15 23 42"); break;
        case 83: g_f_count = 0; g_u.drum.bpm = 120; g_u.drum.step = 0; g_u.drum.play = false; g_u.drum.next_ms = 0;
            for (int r = 0; r < 4; r++) for (int c = 0; c < 8; c++) g_u.drum.pat[r][c] = 0;
            g_u.drum.pat[0][0]=1; g_u.drum.pat[0][4]=1; g_u.drum.pat[1][2]=1; g_u.drum.pat[1][6]=1;
            g_u.drum.pat[2][1]=1; g_u.drum.pat[2][3]=1; g_u.drum.pat[2][5]=1; g_u.drum.pat[2][7]=1;
            break;
        case 84: g_f_count = 0; g_opt_a = 440; break;
        case 85: g_f_count = 0; g_u.metro.bpm = 120; g_u.metro.beat = 0; g_u.metro.sig = 4; g_u.metro.run = false; g_u.metro.next_ms = 0; break;
        case 86: g_f_count = 0; g_opt_a = 0; g_opt_b = 0; break;
        case 87: g_f_count = 0; cat4_balls_reset(); break;
        case 88: g_f_count = 0; g_u.fire.intensity = 32;
            for (int i = 0; i < 40 * 24; i++) g_u.fire.heat[i] = 0;
            for (int x = 0; x < 40; x++) g_u.fire.heat[23 * 40 + x] = 35;
            break;
        case 89: g_f_count = 0; cat4_ca1d_reset(30); break;
        case 90: g_f_count = 1; app_set_field(0, "F40 R90 F40 R90 F40 R90 F40 R90"); break;
        case 91: g_f_count = 0; g_u.ptable.sel_z = 1; break;
        case 92: g_f_count = 3; app_set_field(0, "12"); app_set_field(1, "470"); app_set_field(2, ""); break;
        case 93: g_f_count = 3; app_set_field(0, "12"); app_set_field(1, "1000"); app_set_field(2, "2200"); break;
        case 94: g_f_count = 1; app_set_field(0, "AETHER OS"); break;
        case 95: g_f_count = 3; app_set_field(0, "1920"); app_set_field(1, "1080"); app_set_field(2, "15"); break;
        case 96: g_f_count = 0; g_opt_a = 0; break;
        case 97: g_f_count = 0; g_u.mtest.clicks = 0; g_u.mtest.cps_x10 = 0;
            g_u.mtest.btn = 0; g_u.mtest.win_ms = g_api->timer_get_ms();
            for (int i = 0; i < 10; i++) g_u.mtest.h_ms[i] = 0;
            break;
        case 98: g_f_count = 0; g_u.ktest.cnt = 0; g_u.ktest.last_k = 0; break;
        case 99: g_f_count = 0; break;
        default: g_f_count = 0; break;
    }
}

static void cat4_tick(int id, uint32_t now) {
    if (id == 83 && g_u.drum.play && (int32_t)(now - g_u.drum.next_ms) >= 0) {
        int s = g_u.drum.step;
        if (g_u.drum.pat[0][s]) sfx(120, 45);
        else if (g_u.drum.pat[1][s] && g_api->hda_play_noise) g_api->hda_play_noise(35);
        else if (g_u.drum.pat[2][s]) sfx(1800, 15);
        else if (g_u.drum.pat[3][s]) sfx(440, 30);
        g_u.drum.step = (s + 1) & 7;
        g_u.drum.next_ms = now + (uint32_t)(30000 / (g_u.drum.bpm ? g_u.drum.bpm : 120));
    } else if (id == 85 && g_u.metro.run && (int32_t)(now - g_u.metro.next_ms) >= 0) {
        g_u.metro.beat = (g_u.metro.beat + 1) % g_u.metro.sig;
        sfx(g_u.metro.beat == 0 ? 1100 : 720, 28);
        g_u.metro.next_ms = now + (uint32_t)(60000 / (g_u.metro.bpm ? g_u.metro.bpm : 120));
    } else if (id == 87 && !g_u.balls.pause) {
        for (int i = 0; i < g_u.balls.cnt; i++) {
            g_u.balls.vy[i] += g_u.balls.grav;
            g_u.balls.x[i] += g_u.balls.vx[i];
            g_u.balls.y[i] += g_u.balls.vy[i];
            if (g_u.balls.x[i] < 16 || g_u.balls.x[i] > 580) g_u.balls.vx[i] = -g_u.balls.vx[i];
            if (g_u.balls.y[i] > 260) { g_u.balls.y[i] = 260; g_u.balls.vy[i] = -(g_u.balls.vy[i] * 8) / 10; if (g_u.balls.vy[i] == 0) g_u.balls.vy[i] = -8; }
            if (g_u.balls.y[i] < 14) { g_u.balls.y[i] = 14; g_u.balls.vy[i] = -g_u.balls.vy[i]; }
        }
    } else if (id == 88) {
        for (int y = 0; y < 23; y++) for (int x = 0; x < 40; x++) {
            int r = (int)(rng_next() & 3U);
            int dst = x - r + 1; if (dst < 0) dst = 0; if (dst >= 40) dst = 39;
            int v = (int)g_u.fire.heat[(y + 1) * 40 + x] - (int)(rng_next() & 3U);
            g_u.fire.heat[y * 40 + dst] = (uint8_t)(v < 0 ? 0 : v);
        }
    } else if (id == 89 && g_u.ca1d.run) {
        cat4_ca1d_step();
    }
}

static void cat4_parse_rgb(const char *s, int *r, int *g, int *b) {
    *r = g_api->k_atoi(s);
    while (*s && *s != ' ' && *s != ',') s++;
    while (*s == ' ' || *s == ',') s++;
    *g = g_api->k_atoi(s);
    while (*s && *s != ' ' && *s != ',') s++;
    while (*s == ' ' || *s == ',') s++;
    *b = g_api->k_atoi(s);
    if (*r < 0) *r = 0;
    if (*r > 255) *r = 255;
    if (*g < 0) *g = 0;
    if (*g > 255) *g = 255;
    if (*b < 0) *b = 0;
    if (*b > 255) *b = 255;
}

static void cat4_draw(int id, int cx, int cy, int cw, int ch) {
    char buf[96], nb[24];
    switch (id) {
        case 80: { /* Mixer RGB */
            int vals[3] = { g_opt_a, g_opt_b, g_opt_c };
            static const char *const L[3] = { "R", "G", "B" };
            static const uint32_t C[3] = { C_RED, C_GREEN, C_ACCENT };
            for (int i = 0; i < 3; i++) {
                int ry = cy + 56 + i * 52;
                g_api->gfx_draw_text_bold(cx + 20, ry + 6, L[i], C[i]);
                g_api->gfx_fill_rect(cx + 50, ry, 280, 26, C_BLACK);
                g_api->gfx_fill_rect(cx + 50, ry, (vals[i] * 280) / 255, 26, C[i]);
                g_api->gfx_rect(cx + 50, ry, 280, 26, C_BORDER);
                g_api->k_itoa(vals[i], nb); g_api->gfx_draw_text_bold(cx + 340, ry + 6, nb, C_WHITE);
            }
            uint32_t col = RGB(g_opt_a, g_opt_b, g_opt_c);
            g_api->gfx_fill_rounded_rect(cx + 400, cy + 56, 200, 140, 10, col);
            g_api->gfx_rect(cx + 400, cy + 56, 200, 140, C_WHITE);
            cat4_hex3((uint8_t)g_opt_a, (uint8_t)g_opt_b, (uint8_t)g_opt_c, buf);
            g_api->gfx_draw_text_scale(cx + 400, cy + 216, buf, C_YELLOW, 2);
            g_api->gfx_draw_text(cx + 20, cy + 250, "Clique nas barras R/G/B para ajustar a cor.", C_MUTED);
            break;
        }
        case 81: { /* Paleta Harmonica */
            draw_btn(cx + 16, cy + 44, 180, 26, "Sortear Cor Base", C_ACCENT, C_BLACK);
            uint32_t base = RGB(g_opt_a, g_opt_b, g_opt_c);
            uint32_t comp = RGB(255 - g_opt_a, 255 - g_opt_b, 255 - g_opt_c);
            uint32_t tri1 = RGB(g_opt_b, g_opt_c, g_opt_a);
            uint32_t tri2 = RGB(g_opt_c, g_opt_a, g_opt_b);
            uint32_t pals[4] = { base, comp, tri1, tri2 };
            static const char *const PN[4] = { "Base", "Complementar", "Triade 1", "Triade 2" };
            for (int i = 0; i < 4; i++) {
                int bx = cx + 20 + i * 150;
                g_api->gfx_fill_rounded_rect(bx, cy + 94, 136, 170, 8, pals[i]);
                g_api->gfx_rect(bx, cy + 94, 136, 170, C_WHITE);
                g_api->gfx_draw_text_bold(bx + 12, cy + 276, PN[i], C_TEXT);
                cat4_hex3((uint8_t)(pals[i] >> 16), (uint8_t)(pals[i] >> 8), (uint8_t)pals[i], buf);
                g_api->gfx_draw_text(bx + 12, cy + 298, buf, C_YELLOW);
            }
            break;
        }
        case 82: { /* WCAG Contraste */
            draw_field(0, cx + 16, cy + 44, 290, "Texto RGB:");
            draw_field(1, cx + 318, cy + 44, 290, "Fundo RGB:");
            int r1,g1,b1,r2,g2,b2;
            cat4_parse_rgb(g_f[0], &r1, &g1, &b1);
            cat4_parse_rgb(g_f[1], &r2, &g2, &b2);
            int l1 = (21 * r1 + 72 * g1 + 7 * b1) / 255;
            int l2 = (21 * r2 + 72 * g2 + 7 * b2) / 255;
            int hi = l1 > l2 ? l1 : l2, lo = l1 > l2 ? l2 : l1;
            int ratio_x10 = ((hi + 5) * 10) / (lo + 5);
            g_api->gfx_fill_rounded_rect(cx + 20, cy + 92, cw - 40, 120, 8, RGB(r2, g2, b2));
            g_api->gfx_draw_text_scale(cx + 50, cy + 134, "Exemplo Texto WCAG", RGB(r1, g1, b1), 2);
            draw_card(cx + 20, cy + 228, cw - 40, 130, "Indice Acessibilidade");
            g_api->k_itoa(ratio_x10 / 10, nb); g_api->k_strcpy(buf, "Contraste: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, ".");
            g_api->k_itoa(ratio_x10 % 10, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, ":1  |  ");
            g_api->k_strcat(buf, ratio_x10 >= 70 ? "AAA Excelente" : (ratio_x10 >= 45 ? "AA Aprovado" : "Insuficiente"));
            g_api->gfx_draw_text_scale(cx + 34, cy + 276, buf, ratio_x10 >= 45 ? C_GREEN : C_RED, 2);
            break;
        }
        case 83: { /* Drum Sequencer 4x8 */
            draw_btn(cx + 16, cy + 44, 110, 26, g_u.drum.play ? "Parar" : "Tocar", g_u.drum.play ? C_RED : C_GREEN, C_BLACK);
            draw_btn(cx + 136, cy + 44, 90, 26, "BPM -", C_PANEL, C_WHITE);
            draw_btn(cx + 234, cy + 44, 90, 26, "BPM +", C_PANEL, C_WHITE);
            g_api->k_itoa(g_u.drum.bpm, nb); g_api->k_strcpy(buf, "BPM: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 340, cy + 49, buf, C_YELLOW);
            static const char *const TR[4] = { "KICK", "SNARE", "HIHAT", "CLAVE" };
            static const uint32_t TC[4] = { C_RED, C_ORANGE, C_YELLOW, C_ACCENT };
            for (int r = 0; r < 4; r++) {
                int ry = cy + 90 + r * 62;
                g_api->gfx_draw_text_bold(cx + 18, ry + 16, TR[r], TC[r]);
                for (int c = 0; c < 8; c++) {
                    int bx = cx + 92 + c * 64;
                    bool on = g_u.drum.pat[r][c] != 0;
                    bool cur = (g_u.drum.play && g_u.drum.step == c);
                    g_api->gfx_fill_rounded_rect(bx, ry, 56, 48, 5, on ? TC[r] : C_CARD);
                    g_api->gfx_rect(bx, ry, 56, 48, cur ? C_WHITE : C_BORDER);
                }
            }
            break;
        }
        case 84: { /* Gerador Tons Hz */
            static const int FREQS[8] = { 262, 294, 330, 349, 392, 440, 494, 523 };
            static const char *const NOTES[8] = { "Do4","Re4","Mi4","Fa4","Sol4","La4","Si4","Do5" };
            draw_card(cx + 16, cy + 48, cw - 32, 310, "Sintetizador Intel HDA / PC Speaker");
            for (int i = 0; i < 8; i++)
                draw_btn(cx + 30 + (i % 4) * 145, cy + 96 + (i / 4) * 60, 132, 46, NOTES[i], g_opt_a == FREQS[i] ? C_GREEN : C_ACCENT, C_BLACK);
            g_api->k_itoa(g_opt_a, nb); g_api->k_strcpy(buf, "Frequencia selecionada: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " Hz");
            g_api->gfx_draw_text_scale(cx + 30, cy + 240, buf, C_YELLOW, 2);
            draw_btn(cx + 30, cy + 300, 120, 32, "-50 Hz", C_PANEL, C_WHITE);
            draw_btn(cx + 160, cy + 300, 120, 32, "+50 Hz", C_PANEL, C_WHITE);
            draw_btn(cx + 290, cy + 300, 160, 32, "Tocar Tom (300ms)", C_GREEN, C_BLACK);
            break;
        }
        case 85: { /* Metronomo BPM */
            draw_btn(cx + 16, cy + 44, 120, 28, g_u.metro.run ? "Parar" : "Iniciar", g_u.metro.run ? C_RED : C_GREEN, C_BLACK);
            draw_btn(cx + 148, cy + 44, 90, 28, "-10 BPM", C_PANEL, C_WHITE);
            draw_btn(cx + 248, cy + 44, 90, 28, "+10 BPM", C_PANEL, C_WHITE);
            g_api->k_itoa(g_u.metro.bpm, nb); g_api->k_strcpy(buf, "BPM: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_scale(cx + 360, cy + 44, buf, C_YELLOW, 2);
            for (int i = 0; i < 4; i++) {
                bool on = (g_u.metro.beat == i && g_u.metro.run);
                g_api->gfx_fill_circle(cx + 140 + i * 115, cy + 200, 36, on ? (i == 0 ? C_RED : C_GREEN) : C_CARD);
            }
            break;
        }
        case 86: { /* Acordes & Escalas */
            static const char *const ROOT[7] = { "C", "D", "E", "F", "G", "A", "B" };
            static const char *const TYPE[3] = { "Maior", "Menor", "Setima 7" };
            for (int i = 0; i < 7; i++) draw_btn(cx + 16 + i * 84, cy + 44, 76, 26, ROOT[i], g_opt_a == i ? C_ACCENT : C_PANEL, g_opt_a == i ? C_BLACK : C_WHITE);
            for (int i = 0; i < 3; i++) draw_btn(cx + 16 + i * 140, cy + 80, 128, 26, TYPE[i], g_opt_b == i ? C_GREEN : C_PANEL, g_opt_b == i ? C_BLACK : C_WHITE);
            draw_btn(cx + 450, cy + 80, 150, 26, "Tocar Arpejo", C_YELLOW, C_BLACK);
            draw_card(cx + 16, cy + 120, cw - 32, 236, "Notas do Acorde & Teclado");
            for (int w = 0; w < 14; w++) {
                int bx = cx + 32 + w * 41;
                g_api->gfx_fill_rect(bx, cy + 166, 38, 150, C_WHITE);
                g_api->gfx_rect(bx, cy + 166, 38, 150, C_BLACK);
            }
            break;
        }
        case 87: { /* Gravidade Bolas */
            draw_btn(cx + 16, cy + 44, 120, 24, "+ Adicionar Bola", C_GREEN, C_BLACK);
            draw_btn(cx + 146, cy + 44, 110, 24, g_u.balls.pause ? "Retomar" : "Pausar", C_ACCENT, C_BLACK);
            draw_btn(cx + 266, cy + 44, 100, 24, "Reset", C_PANEL, C_WHITE);
            g_api->gfx_fill_rect(cx + 16, cy + 78, cw - 32, 290, C_BLACK);
            g_api->gfx_rect(cx + 16, cy + 78, cw - 32, 290, C_BORDER);
            for (int i = 0; i < g_u.balls.cnt; i++)
                g_api->gfx_fill_circle(cx + 16 + g_u.balls.x[i], cy + 78 + g_u.balls.y[i], 12, g_u.balls.col[i]);
            break;
        }
        case 88: { /* Fogo DOOM 2D */
            g_api->gfx_draw_text_bold(cx + 16, cy + 46, "Simulacao Fogo DOOM 2D (36 niveis de calor)", C_ORANGE);
            for (int y = 0; y < 24; y++) for (int x = 0; x < 40; x++) {
                uint8_t h = g_u.fire.heat[y * 40 + x];
                uint32_t col = RGB(h * 7, (h > 12 ? (h - 12) * 10 : 0), (h > 28 ? (h - 28) * 28 : 0));
                g_api->gfx_fill_rect(cx + 20 + x * 15, cy + 74 + y * 12, 15, 12, col);
            }
            break;
        }
        case 89: { /* Automato 1D */
            draw_btn(cx + 16, cy + 44, 100, 24, "Rule 30", g_u.ca1d.rule == 30 ? C_ACCENT : C_PANEL, g_u.ca1d.rule == 30 ? C_BLACK : C_WHITE);
            draw_btn(cx + 124, cy + 44, 100, 24, "Rule 90", g_u.ca1d.rule == 90 ? C_ACCENT : C_PANEL, g_u.ca1d.rule == 90 ? C_BLACK : C_WHITE);
            draw_btn(cx + 232, cy + 44, 100, 24, "Rule 110", g_u.ca1d.rule == 110 ? C_ACCENT : C_PANEL, g_u.ca1d.rule == 110 ? C_BLACK : C_WHITE);
            g_api->gfx_fill_rect(cx + 120, cy + 78, 384, 290, C_BLACK);
            for (int r = 0; r <= g_u.ca1d.cur_r; r++) for (int c = 0; c < 64; c++)
                if (g_u.ca1d.row[r][c]) g_api->gfx_fill_rect(cx + 120 + c * 6, cy + 78 + r * 4, 6, 4, C_GREEN);
            break;
        }
        case 90: { /* Tartaruga Logo */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Comandos (F/R/L):");
            g_api->gfx_fill_rect(cx + 16, cy + 78, cw - 32, 290, C_BLACK);
            g_api->gfx_rect(cx + 16, cy + 78, cw - 32, 290, C_BORDER);
            int tx = cx + cw / 2, ty = cy + 220, ang = 0;
            static const int DX[4] = {0,1,0,-1}, DY[4] = {-1,0,1,0};
            const char *p = g_f[0];
            while (*p) {
                while (*p == ' ') p++;
                char cmd = *p++; int val = 0;
                while (*p >= '0' && *p <= '9') val = val * 10 + (*p++ - '0');
                if (cmd == 'F' || cmd == 'f') {
                    int nx = tx + DX[ang] * val, ny = ty + DY[ang] * val;
                    g_api->gfx_line(tx, ty, nx, ny, C_GREEN); tx = nx; ty = ny;
                } else if (cmd == 'R' || cmd == 'r') ang = (ang + (val / 90)) & 3;
                else if (cmd == 'L' || cmd == 'l') ang = (ang + 4 - ((val / 90) & 3)) & 3;
            }
            g_api->gfx_fill_circle(tx, ty, 5, C_YELLOW);
            break;
        }
        case 91: { /* Tabela Periodica 36 primeiros elementos */
            static const char *const EL[36] = {
                "1 H","2 He","3 Li","4 Be","5 B","6 C","7 N","8 O","9 F","10 Ne",
                "11 Na","12 Mg","13 Al","14 Si","15 P","16 S","17 Cl","18 Ar","19 K","20 Ca",
                "21 Sc","22 Ti","23 V","24 Cr","25 Mn","26 Fe","27 Co","28 Ni","29 Cu","30 Zn",
                "31 Ga","32 Ge","33 As","34 Se","35 Br","36 Kr"
            };
            static const char *const ELN[36] = {
                "Hidrogenio (1.008)","Helio (4.002)","Litio (6.94)","Berilio (9.01)","Boro (10.81)","Carbono (12.01)",
                "Nitrogenio (14.00)","Oxigenio (15.99)","Fluor (18.99)","Neonio (20.18)","Sodio (22.99)","Magnesio (24.30)",
                "Aluminio (26.98)","Silicio (28.08)","Fosforo (30.97)","Enxofre (32.06)","Cloro (35.45)","Argonio (39.95)",
                "Potassio (39.10)","Calcio (40.08)","Escandio (44.95)","Titanio (47.87)","Vanadio (50.94)","Cromo (51.99)",
                "Manganes (54.94)","Ferro (55.84)","Cobalto (58.93)","Niquel (58.69)","Cobre (63.55)","Zinco (65.38)",
                "Galio (69.72)","Germanio (72.63)","Arsenio (74.92)","Selenio (78.97)","Bromo (79.90)","Criptonio (83.80)"
            };
            for (int i = 0; i < 36; i++) {
                int bx = cx + 16 + (i % 9) * 67, by = cy + 46 + (i / 9) * 44;
                bool sel = (g_u.ptable.sel_z == i + 1);
                g_api->gfx_fill_rounded_rect(bx, by, 62, 38, 4, sel ? C_ACCENT : C_CARD);
                g_api->gfx_draw_text_bold(bx + 6, by + 11, EL[i], sel ? C_BLACK : C_WHITE);
            }
            draw_card(cx + 16, cy + 236, cw - 32, 120, "Elemento Selecionado");
            g_api->gfx_draw_text_scale(cx + 30, cy + 282, ELN[(g_u.ptable.sel_z - 1) % 36], C_YELLOW, 2);
            break;
        }
        case 92: { /* Lei de Ohm */
            draw_field(0, cx + 16, cy + 44, 185, "V (Volts):");
            draw_field(1, cx + 210, cy + 44, 185, "R (Ohms):");
            draw_field(2, cx + 404, cy + 44, 195, "I (mA opc):");
            int32_t v = parse_fixed2(g_f[0]), r = parse_fixed2(g_f[1]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Calculo Ohm V = R * I");
            if (r > 0) {
                int32_t ma_x100 = (v * 1000) / (r / 100 ? r / 100 : 1);
                char nb2[24]; fmt_fixed2(ma_x100, nb2);
                g_api->k_strcpy(buf, "Corrente I = "); g_api->k_strcat(buf, nb2); g_api->k_strcat(buf, " mA");
                g_api->gfx_draw_text_bold(cx + 30, cy + 132, buf, C_GREEN);
                int32_t pw_x100 = (v * v) / (r ? r : 1);
                fmt_fixed2(pw_x100, nb2);
                g_api->k_strcpy(buf, "Potencia P = "); g_api->k_strcat(buf, nb2); g_api->k_strcat(buf, " W");
                g_api->gfx_draw_text_bold(cx + 30, cy + 170, buf, C_YELLOW);
            }
            break;
        }
        case 93: { /* Divisor de Tensao */
            draw_field(0, cx + 16, cy + 44, 185, "Vin (V):");
            draw_field(1, cx + 210, cy + 44, 185, "R1:");
            draw_field(2, cx + 404, cy + 44, 195, "R2:");
            int32_t vin = parse_fixed2(g_f[0]), r1 = g_api->k_atoi(g_f[1]), r2 = g_api->k_atoi(g_f[2]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Divisor Resistivo Vout = Vin * R2 / (R1 + R2)");
            if (r1 + r2 > 0) {
                int32_t vout = (int32_t)u64_div32((uint64_t)iabs32(vin) * (uint64_t)r2, (uint32_t)(r1 + r2));
                fmt_fixed2(vout, nb); g_api->k_strcpy(buf, "Tensao de Saida Vout = "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " V");
                g_api->gfx_draw_text_scale(cx + 30, cy + 144, buf, C_GREEN, 2);
            }
            break;
        }
        case 94: { /* Braille Visual */
            static const uint8_t BR[26] = {1,3,9,25,17,11,27,19,10,26,5,7,13,29,21,15,31,23,14,30,37,39,58,45,61,53};
            draw_field(0, cx + 16, cy + 44, cw - 32, "Texto A-Z:");
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Celulas Braille 6 Pontos");
            for (int i = 0; g_f[0][i] && i < 10; i++) {
                char c = g_f[0][i];
                uint8_t mask = 0;
                if (c >= 'a' && c <= 'z') c = (char)(c - 32);
                if (c >= 'A' && c <= 'Z') mask = BR[c - 'A'];
                int bx = cx + 28 + i * 58, by = cy + 140;
                for (int d = 0; d < 6; d++) {
                    int px = bx + (d / 3) * 20, py = by + (d % 3) * 20;
                    g_api->gfx_fill_circle(px, py, 6, ((mask >> d) & 1) ? C_YELLOW : RGB(40,48,64));
                }
                char ch1[2] = { c, 0 }; g_api->gfx_draw_text_bold(bx + 6, by + 64, ch1, C_ACCENT);
            }
            break;
        }
        case 95: { /* Aspect Ratio & DPI */
            draw_field(0, cx + 16, cy + 44, 185, "Largura:");
            draw_field(1, cx + 210, cy + 44, 185, "Altura:");
            draw_field(2, cx + 404, cy + 44, 195, "Pol:");
            uint32_t w = (uint32_t)iabs32(g_api->k_atoi(g_f[0])), h = (uint32_t)iabs32(g_api->k_atoi(g_f[1])), diag = (uint32_t)iabs32(g_api->k_atoi(g_f[2]));
            if (!w) w = 1;
            if (!h) h = 1;
            if (!diag) diag = 1;
            uint32_t g = gcd32(w, h);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Proporcao & Densidade de Tela");
            g_api->k_itoa((int32_t)(w / g), nb); g_api->k_strcpy(buf, "Proporcao: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, ":");
            g_api->k_itoa((int32_t)(h / g), nb); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_scale(cx + 30, cy + 132, buf, C_YELLOW, 2);
            uint32_t ppi = isqrt32(w * w + h * h) / diag;
            g_api->k_itoa((int32_t)ppi, nb); g_api->k_strcpy(buf, "Densidade ~ "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " PPI");
            g_api->gfx_draw_text_bold(cx + 30, cy + 196, buf, C_GREEN);
            break;
        }
        case 96: { /* Dead Pixel Test */
            static const uint32_t SC[6] = { RGB(255,0,0), RGB(0,255,0), RGB(0,0,255), RGB(255,255,255), RGB(0,0,0), RGB(255,255,0) };
            g_api->gfx_fill_rect(cx + 12, cy + 44, cw - 24, ch - 84, SC[g_opt_a % 6]);
            g_api->gfx_draw_text_bold(cx + 24, cy + ch - 30, "Clique na tela ou botao abaixo para alternar cor LCD", C_ACCENT);
            break;
        }
        case 97: { /* Testador Mouse CPS */
            draw_card(cx + 16, cy + 48, cw - 32, 310, "Area de Cliques CPS & Coordenadas");
            g_api->gfx_fill_rounded_rect(cx + 40, cy + 90, cw - 80, 140, 8, RGB(22, 101, 52));
            g_api->gfx_draw_text_scale(cx + 170, cy + 144, "CLIQUE RAPIDO AQUI!", C_WHITE, 2);
            g_api->k_itoa(g_u.mtest.clicks, nb); g_api->k_strcpy(buf, "Cliques: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa(g_u.mtest.cps_x10 / 10, nb); g_api->k_strcat(buf, "  |  CPS: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_scale(cx + 40, cy + 258, buf, C_YELLOW, 2);
            break;
        }
        case 98: { /* Testador Teclado */
            draw_card(cx + 16, cy + 48, cw - 32, 310, "Pressione qualquer tecla (ASCII / Hex / Bin)");
            uint8_t k = g_u.ktest.last_k;
            g_api->k_itoa(k, nb); g_api->k_strcpy(buf, "Ultima tecla DEC: "); g_api->k_strcat(buf, nb);
            g_api->k_utoa(k, nb, 16); g_api->k_strcat(buf, "  HEX: 0x"); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_scale(cx + 32, cy + 104, buf, C_YELLOW, 2);
            char bin[10]; for (int b = 7; b >= 0; b--) bin[7 - b] = (char)('0' + ((k >> b) & 1)); bin[8] = '\0';
            g_api->k_strcpy(buf, "BIN: "); g_api->k_strcat(buf, bin);
            g_api->gfx_draw_text_scale(cx + 32, cy + 158, buf, C_GREEN, 2);
            g_api->k_strcpy(buf, "Repeticao: ");
            g_api->k_strcat(buf, g_api->kbd_get_repeat_name ? g_api->kbd_get_repeat_name() : "Turbo");
            if (g_api->kbd_get_event_count) {
                g_api->k_strcat(buf, "  |  Eventos: ");
                g_api->k_utoa(g_api->kbd_get_event_count(), nb, 10);
                g_api->k_strcat(buf, nb);
            }
            g_api->gfx_draw_text_bold(cx + 32, cy + 220, buf, C_ACCENT);
            g_api->k_strcpy(buf, "Historico: ");
            for (int i = 0; i < g_u.ktest.cnt && i < 8; i++) {
                uint8_t hk = g_u.ktest.keys[i];
                char hx[4]; static const char H[] = "0123456789ABCDEF";
                hx[0] = (hk >= 32 && hk < 127) ? (char)hk : '.';
                hx[1] = '('; hx[2] = H[(hk >> 4) & 15]; hx[3] = '\0';
                g_api->k_strcat(buf, hx);
                char lo[3] = { H[hk & 15], ')', '\0' };
                g_api->k_strcat(buf, lo);
                if (i + 1 < g_u.ktest.cnt) g_api->k_strcat(buf, " ");
            }
            g_api->gfx_draw_text(cx + 32, cy + 260, buf, C_TEXT);
            break;
        }
        case 99: { /* Inspetor Ao Vivo */
            const cpu_info_t *ci = g_api->cpu_get_info();
            kheap_stats_t hs; g_api->kheap_get_stats(&hs);
            fat32_vol_info_t fv; g_api->fat32_get_vol_info(&fv);
            const net_config_t *nc = g_api->net_get_config();
            draw_card(cx + 16, cy + 48, cw - 32, 320, "Telemetria Bare-Metal Ao Vivo");
            g_api->k_strcpy(buf, "CPU: "); g_api->k_strcat(buf, ci ? ci->brand : "x86");
            g_api->gfx_draw_text_bold(cx + 30, cy + 90, buf, C_YELLOW);
            g_api->k_itoa((int32_t)(hs.used_bytes / 1024U), nb); g_api->k_strcpy(buf, "Heap usado: "); g_api->k_strcat(buf, nb);
            g_api->k_itoa((int32_t)(hs.total_bytes / 1024U), nb); g_api->k_strcat(buf, " / "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " KB");
            g_api->gfx_draw_text(cx + 30, cy + 128, buf, C_GREEN);
            g_api->k_itoa((int32_t)g_api->paging_get_mapped_pages(), nb); g_api->k_strcpy(buf, "Paginas 4KB mapeadas: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text(cx + 30, cy + 162, buf, C_ACCENT);
            g_api->k_strcpy(buf, "FAT32: "); g_api->k_strcat(buf, g_api->fat32_is_mounted() ? fv.label : "Nao montado");
            g_api->gfx_draw_text(cx + 30, cy + 196, buf, C_TEXT);
            char ipb[24]; if (nc && nc->ip) g_api->k_format_ip(nc->ip, ipb); else g_api->k_strcpy(ipb, "Sem IP");
            g_api->k_strcpy(buf, "Rede: "); g_api->k_strcat(buf, nc ? nc->nic_name : "Nenhuma"); g_api->k_strcat(buf, "  IP: "); g_api->k_strcat(buf, ipb);
            g_api->gfx_draw_text(cx + 30, cy + 230, buf, C_TEXT);
            g_api->k_strcpy(buf, "Audio: "); g_api->k_strcat(buf, g_api->hda_get_mode_name ? g_api->hda_get_mode_name() : "HDA");
            g_api->gfx_draw_text(cx + 30, cy + 264, buf, C_PURPLE);
            break;
        }
    }
}

static bool cat4_mouse(int id, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)ch;
    if (!ms->left_pressed) return false;
    switch (id) {
        case 80:
            for (int i = 0; i < 3; i++) {
                int ry = cy + 56 + i * 52;
                if (hit(ms, cx + 50, ry, 280, 26)) {
                    int v = ((ms->x - (cx + 50)) * 255) / 280;
                    if (v < 0) v = 0;
                    if (v > 255) v = 255;
                    if (i == 0) g_opt_a = v; else if (i == 1) g_opt_b = v; else g_opt_c = v;
                    return true;
                }
            }
            return false;
        case 81:
            if (hit(ms, cx + 16, cy + 44, 180, 26)) {
                g_opt_a = (int)(rng_next() & 255U); g_opt_b = (int)(rng_next() & 255U); g_opt_c = (int)(rng_next() & 255U);
                return true;
            }
            return false;
        case 82: return hit_field(ms, 0, cx + 16, cy + 44, 290, "Texto RGB:") || hit_field(ms, 1, cx + 318, cy + 44, 290, "Fundo RGB:");
        case 83:
            if (hit(ms, cx + 16, cy + 44, 110, 26)) { g_u.drum.play = !g_u.drum.play; g_u.drum.next_ms = g_api->timer_get_ms(); return true; }
            if (hit(ms, cx + 136, cy + 44, 90, 26) && g_u.drum.bpm > 60) { g_u.drum.bpm -= 10; return true; }
            if (hit(ms, cx + 234, cy + 44, 90, 26) && g_u.drum.bpm < 200) { g_u.drum.bpm += 10; return true; }
            for (int r = 0; r < 4; r++) for (int c = 0; c < 8; c++)
                if (hit(ms, cx + 92 + c * 64, cy + 90 + r * 62, 56, 48)) { g_u.drum.pat[r][c] ^= 1; sfx(500 + r * 200, 15); return true; }
            return false;
        case 84: {
            static const int FREQS[8] = { 262, 294, 330, 349, 392, 440, 494, 523 };
            for (int i = 0; i < 8; i++)
                if (hit(ms, cx + 30 + (i % 4) * 145, cy + 96 + (i / 4) * 60, 132, 46)) { g_opt_a = FREQS[i]; sfx((uint32_t)g_opt_a, 160); return true; }
            if (hit(ms, cx + 30, cy + 300, 120, 32) && g_opt_a > 100) { g_opt_a -= 50; sfx((uint32_t)g_opt_a, 120); return true; }
            if (hit(ms, cx + 160, cy + 300, 120, 32) && g_opt_a < 2000) { g_opt_a += 50; sfx((uint32_t)g_opt_a, 120); return true; }
            if (hit(ms, cx + 290, cy + 300, 160, 32)) { sfx((uint32_t)g_opt_a, 300); return true; }
            return false;
        }
        case 85:
            if (hit(ms, cx + 16, cy + 44, 120, 28)) { g_u.metro.run = !g_u.metro.run; g_u.metro.next_ms = g_api->timer_get_ms(); return true; }
            if (hit(ms, cx + 148, cy + 44, 90, 28) && g_u.metro.bpm > 40) { g_u.metro.bpm -= 10; return true; }
            if (hit(ms, cx + 248, cy + 44, 90, 28) && g_u.metro.bpm < 200) { g_u.metro.bpm += 10; return true; }
            return false;
        case 86:
            for (int i = 0; i < 7; i++) if (hit(ms, cx + 16 + i * 84, cy + 44, 76, 26)) { g_opt_a = i; return true; }
            for (int i = 0; i < 3; i++) if (hit(ms, cx + 16 + i * 140, cy + 80, 128, 26)) { g_opt_b = i; return true; }
            if (hit(ms, cx + 450, cy + 80, 150, 26)) { sfx((uint32_t)(262 + g_opt_a * 35), 140); return true; }
            return false;
        case 87:
            if (hit(ms, cx + 16, cy + 44, 120, 24) && g_u.balls.cnt < 12) { g_u.balls.cnt++; return true; }
            if (hit(ms, cx + 146, cy + 44, 110, 24)) { g_u.balls.pause = !g_u.balls.pause; return true; }
            if (hit(ms, cx + 266, cy + 44, 100, 24)) { cat4_balls_reset(); return true; }
            return false;
        case 89:
            if (hit(ms, cx + 16, cy + 44, 100, 24)) { cat4_ca1d_reset(30); return true; }
            if (hit(ms, cx + 124, cy + 44, 100, 24)) { cat4_ca1d_reset(90); return true; }
            if (hit(ms, cx + 232, cy + 44, 100, 24)) { cat4_ca1d_reset(110); return true; }
            return false;
        case 91:
            for (int i = 0; i < 36; i++)
                if (hit(ms, cx + 16 + (i % 9) * 67, cy + 46 + (i / 9) * 44, 62, 38)) { g_u.ptable.sel_z = i + 1; return true; }
            return false;
        case 92: case 93: case 95:
            return hit_field(ms, 0, cx + 16, cy + 44, 185, "a:") || hit_field(ms, 1, cx + 210, cy + 44, 185, "b:") || hit_field(ms, 2, cx + 404, cy + 44, 195, "c:");
        case 96:
            if (hit(ms, cx + 12, cy + 44, cw - 24, 380)) { g_opt_a = (g_opt_a + 1) % 6; return true; }
            return false;
        case 97:
            if (hit(ms, cx + 40, cy + 90, cw - 80, 140)) {
                uint32_t now = g_api->timer_get_ms();
                g_u.mtest.clicks++;
                for (int i = 9; i > 0; i--) g_u.mtest.h_ms[i] = g_u.mtest.h_ms[i - 1];
                g_u.mtest.h_ms[0] = now;
                int recent = 0; for (int i = 0; i < 10; i++) if (g_u.mtest.h_ms[i] && (now - g_u.mtest.h_ms[i]) <= 1000U) recent++;
                g_u.mtest.cps_x10 = recent * 10;
                sfx(780, 12); return true;
            }
            return false;
    }
    if (g_f_count == 1) { g_f_focus = 0; return true; }
    return false;
}

static bool cat4_key(int id, uint8_t k) {
    if (id == 98) {
        g_u.ktest.last_k = k;
        for (int i = 7; i > 0; i--) g_u.ktest.keys[i] = g_u.ktest.keys[i - 1];
        g_u.ktest.keys[0] = k;
        if (g_u.ktest.cnt < 8) g_u.ktest.cnt++;
        sfx(620, 12);
        return true;
    }
    if (g_f_count > 0) { field_handle_key(k, (id == 92 || id == 93 || id == 95)); return true; }
    return false;
}

#endif
