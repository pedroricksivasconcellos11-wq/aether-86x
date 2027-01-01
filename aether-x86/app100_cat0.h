#ifndef AETHER_APP100_CAT0_H
#define AETHER_APP100_CAT0_H

#include "app100_core.h"

static void u64_to_str(uint64_t v, char *out) {
    char tmp[24];
    int i = 0;
    if (v == 0) { out[0] = '0'; out[1] = '\0'; return; }
    while (v > 0 && i < 22) {
        uint64_t q = u64_div32(v, 10U);
        uint32_t rem = (uint32_t)(v - q * 10ULL);
        tmp[i++] = (char)('0' + rem);
        v = q;
    }
    int p = 0;
    while (i > 0) out[p++] = tmp[--i];
    out[p] = '\0';
}

static void cat0_draw_num(int x, int y, const char *lbl, int32_t v, uint32_t col) {
    char b[48], nb[16];
    g_api->k_strcpy(b, lbl);
    g_api->k_itoa(v, nb);
    g_api->k_strcat(b, nb);
    g_api->gfx_draw_text_bold(x, y, b, col);
}

static void cat0_draw_fix(int x, int y, const char *lbl, int32_t v_x100, uint32_t col) {
    char b[56], nb[24];
    g_api->k_strcpy(b, lbl);
    fmt_fixed2(v_x100, nb);
    g_api->k_strcat(b, nb);
    g_api->gfx_draw_text_bold(x, y, b, col);
}

static void cat0_sieve_reset(void) {
    for (int i = 0; i <= 100; i++) g_u.sieve.elim[i] = 0;
    g_u.sieve.elim[0] = 1;
    g_u.sieve.elim[1] = 1;
    g_u.sieve.step_p = 2;
    g_u.sieve.done = false;
}

static void cat0_sieve_step(void) {
    if (g_u.sieve.done) return;
    int p = g_u.sieve.step_p;
    while (p <= 10 && g_u.sieve.elim[p]) p++;
    if (p > 10) { g_u.sieve.done = true; return; }
    for (int m = p * p; m <= 100; m += p) g_u.sieve.elim[m] = (uint8_t)p;
    g_u.sieve.step_p = p + 1;
    while (g_u.sieve.step_p <= 10 && g_u.sieve.elim[g_u.sieve.step_p]) g_u.sieve.step_p++;
    if (g_u.sieve.step_p > 10) g_u.sieve.done = true;
}

static void cat0_init(int id) {
    g_f_focus = 0; g_opt_a = 0; g_opt_b = 0; g_opt_c = 0;
    switch (id) {
        case 0: g_f_count = 3; app_set_field(0, "1"); app_set_field(1, "-5"); app_set_field(2, "6"); break;
        case 1: g_f_count = 2; app_set_field(0, "10"); app_set_field(1, "3"); break;
        case 2: g_f_count = 3; app_set_field(0, "12"); app_set_field(1, "18"); app_set_field(2, "30"); break;
        case 3: g_f_count = 1; app_set_field(0, "14"); break;
        case 4: g_f_count = 6; app_set_field(0, "2"); app_set_field(1, "3"); app_set_field(2, "13"); app_set_field(3, "1"); app_set_field(4, "-1"); app_set_field(5, "-1"); break;
        case 5: g_f_count = 3; app_set_field(0, "1000"); app_set_field(1, "2"); app_set_field(2, "12"); break;
        case 6: g_f_count = 0; g_opt_a = 0; g_opt_b = 1; g_opt_c = 0; break;
        case 7: g_f_count = 1; app_set_field(0, "255"); break;
        case 8: g_f_count = 3; app_set_field(0, "100"); app_set_field(1, "25"); app_set_field(2, "240"); break;
        case 9: g_f_count = 3; app_set_field(0, "12"); app_set_field(1, "8"); app_set_field(2, "10"); break;
        case 10: g_f_count = 3; app_set_field(0, "6"); app_set_field(1, "8"); app_set_field(2, "10"); break;
        case 11: g_f_count = 1; app_set_field(0, "10 15 20 20 25 30"); break;
        case 12: g_f_count = 3; app_set_field(0, "2"); app_set_field(1, "3"); app_set_field(2, "6"); break;
        case 13: g_f_count = 4; app_set_field(0, "4"); app_set_field(1, "7"); app_set_field(2, "2"); app_set_field(3, "6"); break;
        case 14: g_f_count = 5; app_set_field(0, "1"); app_set_field(1, "-3"); app_set_field(2, "2"); app_set_field(3, "5"); app_set_field(4, "2"); break;
        case 15: g_f_count = 4; app_set_field(0, "3"); app_set_field(1, "4"); app_set_field(2, "1"); app_set_field(3, "-2"); break;
        case 16: g_f_count = 2; app_set_field(0, "3"); app_set_field(1, "4"); break;
        case 17: g_f_count = 0; cat0_sieve_reset(); break;
        case 18: g_f_count = 4; app_set_field(0, "3"); app_set_field(1, "4"); app_set_field(2, "5"); app_set_field(3, "6"); break;
        case 19: g_f_count = 4; app_set_field(0, "1 2"); app_set_field(1, "2 4"); app_set_field(2, "3 5"); app_set_field(3, "4 8"); break;
        default: g_f_count = 0; break;
    }
}

static void cat0_draw(int id, int cx, int cy, int cw, int ch) {
    (void)ch;
    char buf[96], nb[24], nb2[24];
    switch (id) {
        case 0: { /* Bhaskara */
            draw_field(0, cx + 16, cy + 44, 180, "a:");
            draw_field(1, cx + 210, cy + 44, 180, "b:");
            draw_field(2, cx + 404, cy + 44, 180, "c:");
            int32_t a = parse_fixed2(g_f[0]), b = parse_fixed2(g_f[1]), c = parse_fixed2(g_f[2]);
            draw_card(cx + 16, cy + 78, 360, 290, "Solucao ax2 + bx + c = 0");
            if (a == 0) {
                g_api->gfx_draw_text_bold(cx + 30, cy + 120, "Erro: 'a' nao pode ser zero!", C_RED);
                if (b != 0) cat0_draw_fix(cx + 30, cy + 150, "Raiz linear x = ", -(c * 100) / b, C_YELLOW);
            } else {
                int32_t delta = (b * b) / 100 - 4 * ((a * c) / 100); /* x100 */
                cat0_draw_fix(cx + 30, cy + 114, "Delta = ", delta, C_YELLOW);
                int32_t xv = -(b * 100) / (2 * a);
                int32_t yv = c - (b * b) / (4 * a);
                cat0_draw_fix(cx + 30, cy + 142, "Vertice Xv = ", xv, C_TEXT);
                cat0_draw_fix(cx + 30, cy + 166, "Vertice Yv = ", yv, C_TEXT);
                if (delta >= 0) {
                    uint32_t sd = isqrt32((uint32_t)delta * 100U); /* x100 */
                    int32_t x1 = ((-b + (int32_t)sd) * 100) / (2 * a);
                    int32_t x2 = ((-b - (int32_t)sd) * 100) / (2 * a);
                    cat0_draw_fix(cx + 30, cy + 206, "Raiz x1 = ", x1, C_GREEN);
                    cat0_draw_fix(cx + 30, cy + 232, "Raiz x2 = ", x2, C_GREEN);
                } else {
                    uint32_t sd = isqrt32((uint32_t)(-delta) * 100U);
                    int32_t re = (-b * 100) / (2 * a);
                    int32_t im = ((int32_t)sd * 100) / iabs32(2 * a);
                    fmt_fixed2(re, nb); fmt_fixed2(im, nb2);
                    g_api->k_strcpy(buf, "Raizes: "); g_api->k_strcat(buf, nb);
                    g_api->k_strcat(buf, " +/- "); g_api->k_strcat(buf, nb2); g_api->k_strcat(buf, "i");
                    g_api->gfx_draw_text_bold(cx + 30, cy + 206, buf, C_ORANGE);
                }
            }
            /* Mini plot */
            draw_card(cx + 388, cy + 78, cw - 404, 290, "Grafico Parabola");
            int px = cx + 398, py = cy + 114, pw = cw - 424, ph = 240;
            g_api->gfx_fill_rect(px, py, pw, ph, C_BLACK);
            g_api->gfx_line(px, py + ph / 2, px + pw, py + ph / 2, C_BORDER);
            g_api->gfx_line(px + pw / 2, py, px + pw / 2, py + ph, C_BORDER);
            if (a != 0) {
                int lx = -1, ly = -1;
                for (int sx = 0; sx < pw; sx += 2) {
                    int32_t x = (sx - pw / 2) * 10; /* x100 step */
                    int32_t y = (a * ((x * x) / 10000) + b * (x / 100) + c) / 100;
                    int sy = py + ph / 2 - y * 6;
                    if (sy >= py && sy < py + ph) {
                        if (lx >= 0 && ly >= py && ly < py + ph) g_api->gfx_line(px + lx, ly, px + sx, sy, C_ACCENT);
                        else g_api->gfx_putpixel(px + sx, sy, C_ACCENT);
                    }
                    lx = sx; ly = sy;
                }
            }
            break;
        }
        case 1: { /* Fatorial & Combinatoria */
            draw_field(0, cx + 16, cy + 44, 240, "n (0..20):");
            draw_field(1, cx + 280, cy + 44, 240, "r (0..n):");
            int n = g_api->k_atoi(g_f[0]), r = g_api->k_atoi(g_f[1]);
            if (n < 0) n = 0;
            if (n > 20) n = 20;
            if (r < 0) r = 0;
            if (r > n) r = n;
            uint64_t fac = 1;
            for (int i = 2; i <= n; i++) fac *= (uint64_t)i;
            uint64_t perm = 1;
            for (int i = n - r + 1; i <= n; i++) perm *= (uint64_t)i;
            uint64_t comb = 1;
            int rr = (r > n - r) ? (n - r) : r;
            for (int i = 1; i <= rr; i++) {
                comb = u64_div32(comb * (uint64_t)(n - rr + i), (uint32_t)i);
            }
            draw_card(cx + 16, cy + 82, cw - 32, 280, "Resultados (64-bit exato)");
            u64_to_str(fac, nb); g_api->k_strcpy(buf, "Fatorial n!  = "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 124, buf, C_YELLOW);
            u64_to_str(perm, nb); g_api->k_strcpy(buf, "Arranjo nPr  = "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 164, buf, C_ACCENT);
            u64_to_str(comb, nb); g_api->k_strcpy(buf, "Combin. nCr  = "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 204, buf, C_GREEN);
            cat0_draw_num(cx + 30, cy + 250, "Triangulo Pascal linha n, pos r: ", (int32_t)(comb > 0x7FFFFFFFULL ? 0 : comb), C_MUTED);
            break;
        }
        case 2: { /* MMC & MDC Triplo */
            draw_field(0, cx + 16, cy + 44, 180, "A:");
            draw_field(1, cx + 210, cy + 44, 180, "B:");
            draw_field(2, cx + 404, cy + 44, 180, "C:");
            uint32_t a = (uint32_t)iabs32(g_api->k_atoi(g_f[0]));
            uint32_t b = (uint32_t)iabs32(g_api->k_atoi(g_f[1]));
            uint32_t c = (uint32_t)iabs32(g_api->k_atoi(g_f[2]));
            if (!a) a = 1;
            if (!b) b = 1;
            if (!c) c = 1;
            uint32_t g = gcd32(gcd32(a, b), c);
            uint64_t lab = ((uint64_t)a * b); lab = u64_div32(lab, gcd32(a, b));
            uint64_t lmc = lab * (uint64_t)c;
            uint32_t gab_c = gcd32((uint32_t)(lab > 0xFFFFFFFFULL ? 1U : (uint32_t)lab), c);
            if (lab <= 0xFFFFFFFFULL) lmc = u64_div32(lmc, gab_c);
            draw_card(cx + 16, cy + 82, cw - 32, 280, "Divisores & Multiplos");
            cat0_draw_num(cx + 30, cy + 124, "MDC(A,B,C) = ", (int32_t)g, C_GREEN);
            u64_to_str(lmc, nb); g_api->k_strcpy(buf, "MMC(A,B,C) = "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 160, buf, C_YELLOW);
            g_api->k_strcpy(buf, "Fatores primos de A: ");
            uint32_t t = a;
            for (uint32_t f = 2; f * f <= t && g_api->k_strlen(buf) < 60; f++) {
                while (t % f == 0) {
                    g_api->k_itoa((int32_t)f, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " ");
                    t /= f;
                }
            }
            if (t > 1) { g_api->k_itoa((int32_t)t, nb); g_api->k_strcat(buf, nb); }
            g_api->gfx_draw_text(cx + 30, cy + 210, buf, C_ACCENT);
            break;
        }
        case 3: { /* Fibonacci & Phi */
            draw_field(0, cx + 16, cy + 44, 240, "Termo N (1..45):");
            int n = g_api->k_atoi(g_f[0]);
            if (n < 1) n = 1;
            if (n > 45) n = 45;
            uint32_t f0 = 0, f1 = 1, fn = 1, prev = 1;
            draw_card(cx + 16, cy + 82, cw - 32, 290, "Sequencia de Fibonacci & Razao Aurea");
            for (int i = 1; i <= n; i++) {
                if (i == 1) { fn = 1; prev = 1; }
                else { prev = f1; fn = f0 + f1; f0 = f1; f1 = fn; }
                if (i <= 18) {
                    g_api->k_itoa(i, nb); g_api->k_strcpy(buf, "F"); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, "=");
                    g_api->k_itoa((int32_t)fn, nb2); g_api->k_strcat(buf, nb2);
                    g_api->gfx_draw_text(cx + 28 + ((i - 1) / 6) * 195, cy + 120 + ((i - 1) % 6) * 24, buf, C_TEXT);
                }
            }
            cat0_draw_num(cx + 28, cy + 284, "F(N) selecionado = ", (int32_t)fn, C_YELLOW);
            uint32_t phi_x10000 = u64_div32((uint64_t)fn * 10000ULL, prev ? prev : 1U);
            g_api->k_itoa((int32_t)(phi_x10000 / 10000U), nb);
            g_api->k_itoa((int32_t)(phi_x10000 % 10000U), nb2);
            g_api->k_strcpy(buf, "Razao Phi ~ "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, ".");
            if (phi_x10000 % 10000U < 1000U) g_api->k_strcat(buf, "0");
            g_api->k_strcat(buf, nb2);
            g_api->gfx_draw_text_bold(cx + 28, cy + 314, buf, C_GREEN);
            break;
        }
        case 4: { /* Sistema 2x2 */
            draw_field(0, cx + 16, cy + 44, 180, "a1:"); draw_field(1, cx + 210, cy + 44, 180, "b1:"); draw_field(2, cx + 404, cy + 44, 180, "c1:");
            draw_field(3, cx + 16, cy + 74, 180, "a2:"); draw_field(4, cx + 210, cy + 74, 180, "b2:"); draw_field(5, cx + 404, cy + 74, 180, "c2:");
            int32_t a1 = g_api->k_atoi(g_f[0]), b1 = g_api->k_atoi(g_f[1]), c1 = g_api->k_atoi(g_f[2]);
            int32_t a2 = g_api->k_atoi(g_f[3]), b2 = g_api->k_atoi(g_f[4]), c2 = g_api->k_atoi(g_f[5]);
            int32_t D = a1 * b2 - a2 * b1;
            int32_t Dx = c1 * b2 - c2 * b1;
            int32_t Dy = a1 * c2 - a2 * c1;
            draw_card(cx + 16, cy + 110, cw - 32, 250, "Regra de Cramer (a1x+b1y=c1, a2x+b2y=c2)");
            cat0_draw_num(cx + 30, cy + 150, "Det D  = ", D, C_ACCENT);
            cat0_draw_num(cx + 220, cy + 150, "Dx = ", Dx, C_TEXT);
            cat0_draw_num(cx + 400, cy + 150, "Dy = ", Dy, C_TEXT);
            if (D == 0) {
                g_api->gfx_draw_text_bold(cx + 30, cy + 205,
                    (Dx == 0 && Dy == 0) ? "Sistema Indeterminado (infinitas solucoes)" : "Sistema Impossivel (retas paralelas)", C_ORANGE);
            } else {
                cat0_draw_fix(cx + 30, cy + 200, "x = ", (Dx * 100) / D, C_GREEN);
                cat0_draw_fix(cx + 30, cy + 232, "y = ", (Dy * 100) / D, C_GREEN);
            }
            break;
        }
        case 5: { /* Juros Compostos */
            draw_field(0, cx + 16, cy + 44, 190, "Capital:");
            draw_field(1, cx + 216, cy + 44, 190, "Taxa %/m:");
            draw_field(2, cx + 416, cy + 44, 190, "Meses:");
            int64_t cap = (int64_t)parse_fixed2(g_f[0]); /* cents */
            int32_t rate_bp = parse_fixed2(g_f[1]);      /* 1.50% -> 150 */
            int months = g_api->k_atoi(g_f[2]);
            if (months < 1) months = 1;
            if (months > 120) months = 120;
            draw_card(cx + 16, cy + 82, cw - 32, 296, "Evolucao de Juros Compostos");
            int64_t bal = cap;
            for (int m = 1; m <= months; m++) {
                int64_t add = (bal * rate_bp);
                int32_t q = (int32_t)u64_div32((uint64_t)(add < 0 ? -add : add), 10000U);
                bal += (add < 0 ? -q : q);
                if (m <= 6 || m == months) {
                    int row = (m <= 6) ? (m - 1) : 6;
                    g_api->k_itoa(m, nb); g_api->k_strcpy(buf, "Mes "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, ": R$ ");
                    fmt_fixed2((int32_t)(bal > 2000000000LL ? 2000000000 : bal), nb2);
                    g_api->k_strcat(buf, nb2);
                    g_api->gfx_draw_text(cx + 30, cy + 120 + row * 24, buf, (m == months) ? C_YELLOW : C_TEXT);
                }
            }
            cat0_draw_fix(cx + 30, cy + 314, "Total Juros: R$ ", (int32_t)(bal - cap), C_GREEN);
            break;
        }
        case 6: { /* Tabela Verdade */
            static const char *const GATES[6] = { "AND", "OR", "XOR", "NAND", "NOR", "XNOR" };
            for (int i = 0; i < 6; i++)
                draw_btn(cx + 16 + i * 98, cy + 44, 90, 26, GATES[i], g_opt_a == i ? C_ACCENT : C_PANEL, g_opt_a == i ? C_BLACK : C_WHITE);
            draw_btn(cx + 16, cy + 80, 120, 28, g_opt_b ? "Entrada A = 1" : "Entrada A = 0", g_opt_b ? C_GREEN : C_CARD, C_WHITE);
            draw_btn(cx + 148, cy + 80, 120, 28, g_opt_c ? "Entrada B = 1" : "Entrada B = 0", g_opt_c ? C_GREEN : C_CARD, C_WHITE);
            int cur_out = 0;
            for (int pass = 0; pass < 2; pass++) {
                if (pass == 0) {
                    int a = g_opt_b, b = g_opt_c;
                    if (g_opt_a == 0) cur_out = a & b;
                    else if (g_opt_a == 1) cur_out = a | b;
                    else if (g_opt_a == 2) cur_out = a ^ b;
                    else if (g_opt_a == 3) cur_out = !(a & b);
                    else if (g_opt_a == 4) cur_out = !(a | b);
                    else cur_out = !(a ^ b);
                }
            }
            draw_card(cx + 16, cy + 118, 280, 240, "Tabela Verdade");
            g_api->gfx_draw_text_bold(cx + 36, cy + 152, " A  |  B  |  OUT", C_ACCENT);
            for (int r = 0; r < 4; r++) {
                int a = (r >> 1) & 1, b = r & 1, o = 0;
                if (g_opt_a == 0) o = a & b; else if (g_opt_a == 1) o = a | b;
                else if (g_opt_a == 2) o = a ^ b; else if (g_opt_a == 3) o = !(a & b);
                else if (g_opt_a == 4) o = !(a | b); else o = !(a ^ b);
                buf[0] = ' '; buf[1] = (char)('0' + a); buf[2] = ' '; buf[3] = ' '; buf[4] = '|';
                buf[5] = ' '; buf[6] = ' '; buf[7] = (char)('0' + b); buf[8] = ' '; buf[9] = ' ';
                buf[10] = '|'; buf[11] = ' '; buf[12] = ' '; buf[13] = (char)('0' + o); buf[14] = 0;
                bool active = (a == g_opt_b && b == g_opt_c);
                g_api->gfx_draw_text_bold(cx + 36, cy + 184 + r * 32, buf, active ? C_YELLOW : C_TEXT);
            }
            draw_card(cx + 308, cy + 118, cw - 324, 240, "Circuito Ao Vivo");
            g_api->gfx_line(cx + 330, cy + 200, cx + 410, cy + 200, g_opt_b ? C_GREEN : C_MUTED);
            g_api->gfx_line(cx + 330, cy + 260, cx + 410, cy + 260, g_opt_c ? C_GREEN : C_MUTED);
            g_api->gfx_fill_rounded_rect(cx + 410, cy + 185, 90, 90, 10, C_PANEL);
            g_api->gfx_rect(cx + 410, cy + 185, 90, 90, C_ACCENT);
            g_api->gfx_draw_text_bold(cx + 436, cy + 224, GATES[g_opt_a], C_WHITE);
            g_api->gfx_line(cx + 500, cy + 230, cx + 550, cy + 230, cur_out ? C_GREEN : C_RED);
            g_api->gfx_fill_circle(cx + 566, cy + 230, 18, cur_out ? C_GREEN : C_RED);
            g_api->gfx_draw_text_bold(cx + 562, cy + 222, cur_out ? "1" : "0", C_BLACK);
            break;
        }
        case 7: { /* Bases Numericas */
            static const char *const MODES[3] = { "Entrada: DEC", "Entrada: HEX", "Entrada: BIN" };
            draw_btn(cx + 16, cy + 44, 150, 24, MODES[g_opt_a % 3], C_ACCENT, C_BLACK);
            draw_field(0, cx + 180, cy + 44, 420, "Valor:");
            uint32_t v = 0;
            const char *s = g_f[0];
            if (g_opt_a == 0) v = (uint32_t)g_api->k_atoi(s);
            else if (g_opt_a == 1) {
                while (*s) {
                    char c = *s++; int d = -1;
                    if (c >= '0' && c <= '9') d = c - '0';
                    else if (c >= 'a' && c <= 'f') d = 10 + c - 'a';
                    else if (c >= 'A' && c <= 'F') d = 10 + c - 'A';
                    if (d >= 0) v = (v << 4) | (uint32_t)d;
                }
            } else {
                while (*s) { if (*s == '0' || *s == '1') v = (v << 1) | (uint32_t)(*s - '0'); s++; }
            }
            draw_card(cx + 16, cy + 82, cw - 32, 290, "Conversor Multi-Base 32-bit");
            g_api->k_utoa(v, nb, 10); g_api->k_strcpy(buf, "DEC: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 120, buf, C_YELLOW);
            g_api->k_utoa(v, nb, 16); g_api->k_strcpy(buf, "HEX: 0x"); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 154, buf, C_ACCENT);
            g_api->k_utoa(v, nb, 8); g_api->k_strcpy(buf, "OCT: 0o"); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 188, buf, C_TEXT);
            g_api->k_utoa(v ^ (v >> 1), nb, 2); g_api->k_strcpy(buf, "GRAY: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 222, buf, C_PURPLE);
            g_api->k_strcpy(buf, "BIN: ");
            for (int b = 31; b >= 0; b--) {
                char c[2] = { (char)('0' + ((v >> b) & 1U)), 0 };
                g_api->k_strcat(buf, c);
                if (b > 0 && (b & 3) == 0) g_api->k_strcat(buf, " ");
            }
            g_api->gfx_draw_text_bold(cx + 30, cy + 266, buf, C_GREEN);
            break;
        }
        case 8: { /* Regra de 3 & % */
            draw_field(0, cx + 16, cy + 44, 185, "A:");
            draw_field(1, cx + 210, cy + 44, 185, "B (%):");
            draw_field(2, cx + 404, cy + 44, 185, "C:");
            int32_t a = parse_fixed2(g_f[0]), b = parse_fixed2(g_f[1]), c = parse_fixed2(g_f[2]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Proporcoes e Porcentagem (A/B = C/X)");
            if (a != 0) cat0_draw_fix(cx + 30, cy + 126, "Regra de 3 Direta  X = ", (b * c) / a, C_GREEN);
            if (c != 0) cat0_draw_fix(cx + 30, cy + 162, "Regra de 3 Inversa X = ", (a * b) / c, C_ACCENT);
            int32_t pct = (c * b) / 10000;
            cat0_draw_fix(cx + 30, cy + 204, "B% de C = ", pct, C_YELLOW);
            cat0_draw_fix(cx + 30, cy + 236, "C + B%  = ", c + pct, C_TEXT);
            cat0_draw_fix(cx + 30, cy + 268, "C - B%  = ", c - pct, C_ORANGE);
            break;
        }
        case 9: { /* Geometria Plana */
            static const char *const SHP[5] = { "Retang.", "Circulo", "Triang.", "Trapez.", "Losango" };
            for (int i = 0; i < 5; i++)
                draw_btn(cx + 16 + i * 120, cy + 44, 112, 24, SHP[i], g_opt_a == i ? C_ACCENT : C_PANEL, g_opt_a == i ? C_BLACK : C_WHITE);
            draw_field(0, cx + 16, cy + 76, 185, "Lado/Base/R:");
            draw_field(1, cx + 210, cy + 76, 185, "Alt./Base2:");
            draw_field(2, cx + 404, cy + 76, 185, "Param 3:");
            int32_t p1 = parse_fixed2(g_f[0]), p2 = parse_fixed2(g_f[1]), p3 = parse_fixed2(g_f[2]);
            int32_t area = 0, perim = 0;
            if (g_opt_a == 0) { area = (p1 * p2) / 100; perim = 2 * (p1 + p2); }
            else if (g_opt_a == 1) { area = (314 * ((p1 * p1) / 100)) / 100; perim = (628 * p1) / 100; }
            else if (g_opt_a == 2) { area = (p1 * p2) / 200; perim = p1 + p2 + p3; }
            else if (g_opt_a == 3) { area = (((p1 + p2) * p3) / 200); perim = p1 + p2 + 2 * p3; }
            else { area = (p1 * p2) / 200; perim = 4 * isqrt32((uint32_t)((p1 / 2) * (p1 / 2) + (p2 / 2) * (p2 / 2))); }
            draw_card(cx + 16, cy + 114, 340, 250, "Medidas 2D");
            cat0_draw_fix(cx + 30, cy + 160, "Area       = ", area, C_GREEN);
            cat0_draw_fix(cx + 30, cy + 198, "Perimetro  = ", perim, C_YELLOW);
            draw_card(cx + 368, cy + 114, cw - 384, 250, "Esboco Visual");
            int ox = cx + 485, oy = cy + 235;
            if (g_opt_a == 0) g_api->gfx_rect(ox - 70, oy - 45, 140, 90, C_ACCENT);
            else if (g_opt_a == 1) g_api->gfx_fill_circle(ox, oy, 55, C_ACCENT);
            else if (g_opt_a == 2) { g_api->gfx_line(ox, oy - 55, ox - 65, oy + 50, C_ACCENT); g_api->gfx_line(ox - 65, oy + 50, ox + 65, oy + 50, C_ACCENT); g_api->gfx_line(ox + 65, oy + 50, ox, oy - 55, C_ACCENT); }
            else if (g_opt_a == 3) { g_api->gfx_line(ox - 40, oy - 45, ox + 40, oy - 45, C_ACCENT); g_api->gfx_line(ox - 70, oy + 45, ox + 70, oy + 45, C_ACCENT); g_api->gfx_line(ox - 40, oy - 45, ox - 70, oy + 45, C_ACCENT); g_api->gfx_line(ox + 40, oy - 45, ox + 70, oy + 45, C_ACCENT); }
            else { g_api->gfx_line(ox, oy - 60, ox + 60, oy, C_ACCENT); g_api->gfx_line(ox + 60, oy, ox, oy + 60, C_ACCENT); g_api->gfx_line(ox, oy + 60, ox - 60, oy, C_ACCENT); g_api->gfx_line(ox - 60, oy, ox, oy - 60, C_ACCENT); }
            break;
        }
        case 10: { /* Geometria 3D */
            static const char *const SOL[5] = { "Cubo", "Esfera", "Cilindro", "Cone", "Bloco" };
            for (int i = 0; i < 5; i++)
                draw_btn(cx + 16 + i * 120, cy + 44, 112, 24, SOL[i], g_opt_a == i ? C_ACCENT : C_PANEL, g_opt_a == i ? C_BLACK : C_WHITE);
            draw_field(0, cx + 16, cy + 76, 185, "a/R:");
            draw_field(1, cx + 210, cy + 76, 185, "b/H:");
            draw_field(2, cx + 404, cy + 76, 185, "c:");
            int32_t a = parse_fixed2(g_f[0]) / 100, b = parse_fixed2(g_f[1]) / 100, c = parse_fixed2(g_f[2]) / 100;
            int32_t vol = 0, area = 0;
            if (g_opt_a == 0) { vol = a * a * a * 100; area = 6 * a * a * 100; }
            else if (g_opt_a == 1) { vol = (419 * a * a * a) / 1; area = 1257 * a * a; }
            else if (g_opt_a == 2) { vol = 314 * a * a * b; area = 628 * a * (a + b); }
            else if (g_opt_a == 3) { uint32_t g = isqrt32((uint32_t)(a * a + b * b)); vol = (314 * a * a * b) / 3; area = 314 * a * (a + (int32_t)g); }
            else { vol = a * b * c * 100; area = 200 * (a * b + b * c + a * c); }
            draw_card(cx + 16, cy + 114, cw - 32, 250, "Volume & Area Superficial");
            cat0_draw_fix(cx + 30, cy + 164, "Volume Total   = ", vol, C_GREEN);
            cat0_draw_fix(cx + 30, cy + 204, "Area Superf.   = ", area, C_YELLOW);
            break;
        }
        case 11: { /* Estatistica */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Numeros:");
            int32_t v[16]; int cnt = 0;
            const char *p = g_f[0];
            while (*p && cnt < 16) {
                while (*p == ' ' || *p == ',') p++;
                if (!*p) break;
                int32_t sign = 1, val = 0;
                if (*p == '-') { sign = -1; p++; }
                while (*p >= '0' && *p <= '9') { val = val * 10 + (*p - '0'); p++; }
                v[cnt++] = sign * val;
                while (*p && *p != ' ' && *p != ',') p++;
            }
            for (int i = 0; i < cnt; i++)
                for (int j = i + 1; j < cnt; j++)
                    if (v[j] < v[i]) { int32_t t = v[i]; v[i] = v[j]; v[j] = t; }
            int32_t sum = 0;
            for (int i = 0; i < cnt; i++) sum += v[i];
            draw_card(cx + 16, cy + 82, cw - 32, 290, "Analise Estatistica");
            if (cnt == 0) { g_api->gfx_draw_text(cx + 30, cy + 130, "Digite numeros separados por espaco.", C_MUTED); break; }
            int32_t mean_x100 = (sum * 100) / cnt;
            int32_t med_x100 = (cnt & 1) ? v[cnt / 2] * 100 : ((v[cnt / 2 - 1] + v[cnt / 2]) * 50);
            uint32_t var_sum = 0;
            for (int i = 0; i < cnt; i++) {
                int32_t d = v[i] * 100 - mean_x100;
                var_sum += (uint32_t)((d / 10) * (d / 10));
            }
            uint32_t sd_x10 = isqrt32(var_sum / (uint32_t)cnt);
            cat0_draw_num(cx + 30, cy + 124, "N = ", cnt, C_ACCENT);
            cat0_draw_num(cx + 160, cy + 124, "Soma = ", sum, C_TEXT);
            cat0_draw_num(cx + 340, cy + 124, "Min/Max: ", v[0], C_MUTED);
            cat0_draw_num(cx + 460, cy + 124, ".. ", v[cnt - 1], C_MUTED);
            cat0_draw_fix(cx + 30, cy + 166, "Media   = ", mean_x100, C_GREEN);
            cat0_draw_fix(cx + 30, cy + 200, "Mediana = ", med_x100, C_YELLOW);
            cat0_draw_fix(cx + 30, cy + 234, "Desvio  = ", (int32_t)sd_x10 * 10, C_PURPLE);
            break;
        }
        case 12: { /* PA & PG */
            draw_btn(cx + 16, cy + 44, 100, 24, "P.A.", g_opt_a == 0 ? C_ACCENT : C_PANEL, g_opt_a == 0 ? C_BLACK : C_WHITE);
            draw_btn(cx + 124, cy + 44, 100, 24, "P.G.", g_opt_a == 1 ? C_ACCENT : C_PANEL, g_opt_a == 1 ? C_BLACK : C_WHITE);
            draw_field(0, cx + 16, cy + 76, 185, "a1:");
            draw_field(1, cx + 210, cy + 76, 185, g_opt_a == 0 ? "r:" : "q:");
            draw_field(2, cx + 404, cy + 76, 185, "n (1..12):");
            int32_t a1 = g_api->k_atoi(g_f[0]), rq = g_api->k_atoi(g_f[1]), n = g_api->k_atoi(g_f[2]);
            if (n < 1) n = 1;
            if (n > 12) n = 12;
            draw_card(cx + 16, cy + 114, cw - 32, 260, g_opt_a == 0 ? "Progressao Aritmetica" : "Progressao Geometrica");
            int64_t term = a1, sn = 0;
            g_api->k_strcpy(buf, "Termos: ");
            for (int i = 1; i <= n; i++) {
                sn += term;
                if (i <= 7) { g_api->k_itoa((int32_t)term, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " "); }
                if (i < n) term = (g_opt_a == 0) ? (term + rq) : (term * rq);
            }
            cat0_draw_num(cx + 30, cy + 154, "Termo an = ", (int32_t)term, C_GREEN);
            cat0_draw_num(cx + 30, cy + 188, "Soma  Sn = ", (int32_t)sn, C_YELLOW);
            g_api->gfx_draw_text(cx + 30, cy + 236, buf, C_ACCENT);
            break;
        }
        case 13: { /* Matriz 2x2 */
            draw_field(0, cx + 16, cy + 44, 140, "a:"); draw_field(1, cx + 168, cy + 44, 140, "b:");
            draw_field(2, cx + 320, cy + 44, 140, "c:"); draw_field(3, cx + 472, cy + 44, 140, "d:");
            int32_t a = g_api->k_atoi(g_f[0]), b = g_api->k_atoi(g_f[1]), c = g_api->k_atoi(g_f[2]), d = g_api->k_atoi(g_f[3]);
            int32_t det = a * d - b * c;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Propriedades da Matriz 2x2");
            cat0_draw_num(cx + 30, cy + 126, "Determinante = ", det, det ? C_GREEN : C_RED);
            cat0_draw_num(cx + 260, cy + 126, "Traco (a+d) = ", a + d, C_YELLOW);
            if (det != 0) {
                g_api->gfx_draw_text_bold(cx + 30, cy + 170, "Inversa A^(-1):", C_ACCENT);
                cat0_draw_fix(cx + 30, cy + 204, "[0,0] ", (d * 100) / det, C_TEXT);
                cat0_draw_fix(cx + 220, cy + 204, "[0,1] ", (-b * 100) / det, C_TEXT);
                cat0_draw_fix(cx + 30, cy + 234, "[1,0] ", (-c * 100) / det, C_TEXT);
                cat0_draw_fix(cx + 220, cy + 234, "[1,1] ", (a * 100) / det, C_TEXT);
            } else {
                g_api->gfx_draw_text_bold(cx + 30, cy + 175, "Matriz Singular (nao invertivel)", C_ORANGE);
            }
            break;
        }
        case 14: { /* Derivada Polinomial */
            draw_field(0, cx + 16, cy + 44, 115, "x3:"); draw_field(1, cx + 138, cy + 44, 115, "x2:");
            draw_field(2, cx + 260, cy + 44, 115, "x1:"); draw_field(3, cx + 382, cy + 44, 115, "k:");
            draw_field(4, cx + 504, cy + 44, 118, "x0:");
            int32_t a = g_api->k_atoi(g_f[0]), b = g_api->k_atoi(g_f[1]), c = g_api->k_atoi(g_f[2]), d = g_api->k_atoi(g_f[3]), x = g_api->k_atoi(g_f[4]);
            int32_t fx = a * x * x * x + b * x * x + c * x + d;
            int32_t dfx = 3 * a * x * x + 2 * b * x + c;
            int32_t d2fx = 6 * a * x + 2 * b;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Polinomio & Derivadas em x0");
            cat0_draw_num(cx + 30, cy + 128, "f(x0)   = ", fx, C_TEXT);
            cat0_draw_num(cx + 30, cy + 168, "f'(x0)  = ", dfx, C_GREEN);
            cat0_draw_num(cx + 30, cy + 208, "f''(x0) = ", d2fx, C_YELLOW);
            g_api->k_itoa(3 * a, nb); g_api->k_strcpy(buf, "Simbolica f'(x) = "); g_api->k_strcat(buf, nb);
            g_api->k_strcat(buf, "x^2 + "); g_api->k_itoa(2 * b, nb); g_api->k_strcat(buf, nb);
            g_api->k_strcat(buf, "x + "); g_api->k_itoa(c, nb); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text(cx + 30, cy + 260, buf, C_ACCENT);
            break;
        }
        case 15: { /* Numeros Complexos */
            draw_field(0, cx + 16, cy + 44, 145, "Re(A):"); draw_field(1, cx + 168, cy + 44, 145, "Im(A):");
            draw_field(2, cx + 320, cy + 44, 145, "Re(B):"); draw_field(3, cx + 472, cy + 44, 145, "Im(B):");
            int32_t ar = g_api->k_atoi(g_f[0]), ai = g_api->k_atoi(g_f[1]), br = g_api->k_atoi(g_f[2]), bi = g_api->k_atoi(g_f[3]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Algebra Complexa z = a + bi");
            g_api->k_itoa(ar + br, nb); g_api->k_itoa(ai + bi, nb2);
            g_api->k_strcpy(buf, "A + B = "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " + ("); g_api->k_strcat(buf, nb2); g_api->k_strcat(buf, ")i");
            g_api->gfx_draw_text_bold(cx + 30, cy + 126, buf, C_GREEN);
            g_api->k_itoa(ar * br - ai * bi, nb); g_api->k_itoa(ar * bi + ai * br, nb2);
            g_api->k_strcpy(buf, "A * B = "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " + ("); g_api->k_strcat(buf, nb2); g_api->k_strcat(buf, ")i");
            g_api->gfx_draw_text_bold(cx + 30, cy + 164, buf, C_YELLOW);
            int32_t den = br * br + bi * bi;
            if (den) {
                cat0_draw_fix(cx + 30, cy + 204, "Re(A/B) = ", ((ar * br + ai * bi) * 100) / den, C_ACCENT);
                cat0_draw_fix(cx + 260, cy + 204, "Im(A/B) = ", ((ai * br - ar * bi) * 100) / den, C_ACCENT);
            }
            cat0_draw_fix(cx + 30, cy + 244, "Modulo |A| = ", (int32_t)isqrt32((uint32_t)((ar * ar + ai * ai) * 10000)), C_PURPLE);
            break;
        }
        case 16: { /* Pitagoras & Trig */
            draw_field(0, cx + 16, cy + 44, 280, "Cateto a:");
            draw_field(1, cx + 320, cy + 44, 280, "Cateto b:");
            int32_t a = parse_fixed2(g_f[0]), b = parse_fixed2(g_f[1]);
            uint32_t h2 = (uint32_t)((a / 10) * (a / 10) + (b / 10) * (b / 10));
            int32_t hip = (int32_t)isqrt32(h2) * 10;
            draw_card(cx + 16, cy + 84, 340, 276, "Triangulo Retangulo");
            cat0_draw_fix(cx + 30, cy + 128, "Hipotenusa c = ", hip, C_YELLOW);
            cat0_draw_fix(cx + 30, cy + 166, "Area         = ", (a * b) / 200, C_GREEN);
            if (hip > 0) {
                cat0_draw_fix(cx + 30, cy + 204, "sen(alpha)   = ", (a * 100) / hip, C_ACCENT);
                cat0_draw_fix(cx + 30, cy + 238, "cos(alpha)   = ", (b * 100) / hip, C_ACCENT);
            }
            draw_card(cx + 368, cy + 84, cw - 384, 276, "Esquema");
            g_api->gfx_line(cx + 410, cy + 290, cx + 560, cy + 290, C_ACCENT);
            g_api->gfx_line(cx + 410, cy + 290, cx + 410, cy + 150, C_GREEN);
            g_api->gfx_line(cx + 410, cy + 150, cx + 560, cy + 290, C_YELLOW);
            break;
        }
        case 17: { /* Crivo de Eratostenes */
            draw_btn(cx + 16, cy + 44, 150, 26, "Proximo Primo", C_ACCENT, C_BLACK);
            draw_btn(cx + 178, cy + 44, 130, 26, "Completar", C_GREEN, C_BLACK);
            draw_btn(cx + 320, cy + 44, 100, 26, "Reset", C_PANEL, C_WHITE);
            int primes = 0;
            for (int n = 1; n <= 100; n++) {
                int col = (n - 1) % 10, row = (n - 1) / 10;
                int bx = cx + 16 + col * 58, by = cy + 80 + row * 28;
                uint32_t bg = g_u.sieve.elim[n] ? RGB(30, 35, 50) : RGB(22, 101, 52);
                if (!g_u.sieve.elim[n] && n >= 2) primes++;
                g_api->gfx_fill_rect(bx, by, 54, 24, bg);
                g_api->gfx_rect(bx, by, 54, 24, g_u.sieve.elim[n] ? C_BORDER : C_GREEN);
                g_api->k_itoa(n, nb);
                g_api->gfx_draw_text(bx + 14, by + 4, nb, g_u.sieve.elim[n] ? C_MUTED : C_WHITE);
            }
            cat0_draw_num(cx + 440, cy + 49, "Primos: ", primes, C_YELLOW);
            break;
        }
        case 18: { /* Simplif. Fracoes */
            static const char *const OPS[4] = { "+", "-", "*", "/" };
            for (int i = 0; i < 4; i++)
                draw_btn(cx + 16 + i * 54, cy + 44, 46, 24, OPS[i], g_opt_a == i ? C_ACCENT : C_PANEL, g_opt_a == i ? C_BLACK : C_WHITE);
            draw_field(0, cx + 16, cy + 76, 145, "N1:"); draw_field(1, cx + 168, cy + 76, 145, "D1:");
            draw_field(2, cx + 320, cy + 76, 145, "N2:"); draw_field(3, cx + 472, cy + 76, 145, "D2:");
            int32_t n1 = g_api->k_atoi(g_f[0]), d1 = g_api->k_atoi(g_f[1]), n2 = g_api->k_atoi(g_f[2]), d2 = g_api->k_atoi(g_f[3]);
            draw_card(cx + 16, cy + 114, cw - 32, 246, "Operacao & Forma Irredutivel");
            if (d1 == 0 || d2 == 0 || (g_opt_a == 3 && n2 == 0)) {
                g_api->gfx_draw_text_bold(cx + 30, cy + 160, "Erro: Denominador zero!", C_RED);
            } else {
                int32_t rn = 0, rd = 1;
                if (g_opt_a == 0) { rn = n1 * d2 + n2 * d1; rd = d1 * d2; }
                else if (g_opt_a == 1) { rn = n1 * d2 - n2 * d1; rd = d1 * d2; }
                else if (g_opt_a == 2) { rn = n1 * n2; rd = d1 * d2; }
                else { rn = n1 * d2; rd = d1 * n2; }
                if (rd < 0) { rn = -rn; rd = -rd; }
                uint32_t g = gcd32((uint32_t)iabs32(rn), (uint32_t)rd);
                rn /= (int32_t)g; rd /= (int32_t)g;
                g_api->k_itoa(rn, nb); g_api->k_itoa(rd, nb2);
                g_api->k_strcpy(buf, "Resultado: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " / "); g_api->k_strcat(buf, nb2);
                g_api->gfx_draw_text_bold(cx + 30, cy + 160, buf, C_GREEN);
                cat0_draw_fix(cx + 30, cy + 202, "Decimal = ", (rn * 100) / rd, C_YELLOW);
            }
            break;
        }
        case 19: { /* Regressao Linear */
            draw_field(0, cx + 16, cy + 44, 145, "P1:"); draw_field(1, cx + 168, cy + 44, 145, "P2:");
            draw_field(2, cx + 320, cy + 44, 145, "P3:"); draw_field(3, cx + 472, cy + 44, 145, "P4:");
            int32_t x[4], y[4];
            for (int i = 0; i < 4; i++) {
                const char *p = g_f[i];
                x[i] = g_api->k_atoi(p);
                while (*p && *p != ' ' && *p != ',') p++;
                while (*p == ' ' || *p == ',') p++;
                y[i] = g_api->k_atoi(p);
            }
            int32_t sx = 0, sy = 0, sxy = 0, sx2 = 0;
            for (int i = 0; i < 4; i++) { sx += x[i]; sy += y[i]; sxy += x[i] * y[i]; sx2 += x[i] * x[i]; }
            int32_t den = 4 * sx2 - sx * sx;
            int32_t m_x100 = den ? ((4 * sxy - sx * sy) * 100) / den : 0;
            int32_t b_x100 = (sy * 100 - m_x100 * sx) / 4;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Minimos Quadrados y = mx + b");
            cat0_draw_fix(cx + 30, cy + 126, "Coef. angular m = ", m_x100, C_GREEN);
            cat0_draw_fix(cx + 30, cy + 160, "Intercepto    b = ", b_x100, C_YELLOW);
            int px = cx + 280, py = cy + 114, pw = 320, ph = 220;
            g_api->gfx_fill_rect(px, py, pw, ph, C_BLACK);
            int y0 = py + ph - 20 - (b_x100 * 14) / 100;
            int y1 = py + ph - 20 - ((m_x100 * 10 + b_x100) * 14) / 100;
            g_api->gfx_line(px + 20, y0, px + 300, y1, C_ACCENT);
            for (int i = 0; i < 4; i++) g_api->gfx_fill_circle(px + 20 + x[i] * 28, py + ph - 20 - y[i] * 14, 5, C_YELLOW);
            break;
        }
    }
}

static bool cat0_mouse(int id, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)cw; (void)ch;
    if (!ms->left_pressed) return false;
    if (id == 0 || id == 2 || id == 5) {
        int x2 = (id == 5) ? 216 : 210, x3 = (id == 5) ? 416 : 404, w = (id == 5) ? 190 : 180;
        const char *l0 = (id==0)?"a:":(id==2)?"A:":"Capital:", *l1 = (id==0)?"b:":(id==2)?"B:":"Taxa %/m:", *l2 = (id==0)?"c:":(id==2)?"C:":"Meses:";
        return hit_field(ms, 0, cx + 16, cy + 44, w, l0) || hit_field(ms, 1, cx + x2, cy + 44, w, l1) || hit_field(ms, 2, cx + x3, cy + 44, w, l2);
    }
    if (id == 1) return hit_field(ms, 0, cx + 16, cy + 44, 240, "n (0..20):") || hit_field(ms, 1, cx + 280, cy + 44, 240, "r (0..n):");
    if (id == 3) return hit_field(ms, 0, cx + 16, cy + 44, 240, "Termo N (1..45):");
    if (id == 4) {
        return hit_field(ms, 0, cx + 16, cy + 44, 180, "a1:") || hit_field(ms, 1, cx + 210, cy + 44, 180, "b1:") || hit_field(ms, 2, cx + 404, cy + 44, 180, "c1:") ||
               hit_field(ms, 3, cx + 16, cy + 74, 180, "a2:") || hit_field(ms, 4, cx + 210, cy + 74, 180, "b2:") || hit_field(ms, 5, cx + 404, cy + 74, 180, "c2:");
    }
    if (id == 6) {
        for (int i = 0; i < 6; i++) if (hit(ms, cx + 16 + i * 98, cy + 44, 90, 26)) { g_opt_a = i; sfx(620, 15); return true; }
        if (hit(ms, cx + 16, cy + 80, 120, 28)) { g_opt_b ^= 1; return true; }
        if (hit(ms, cx + 148, cy + 80, 120, 28)) { g_opt_c ^= 1; return true; }
        return false;
    }
    if (id == 7) {
        if (hit(ms, cx + 16, cy + 44, 150, 24)) { g_opt_a = (g_opt_a + 1) % 3; return true; }
        return hit_field(ms, 0, cx + 180, cy + 44, 420, "Valor:");
    }
    if (id == 8) return hit_field(ms, 0, cx + 16, cy + 44, 185, "A:") || hit_field(ms, 1, cx + 210, cy + 44, 185, "B (%):") || hit_field(ms, 2, cx + 404, cy + 44, 185, "C:");
    if (id == 9 || id == 10) {
        for (int i = 0; i < 5; i++) if (hit(ms, cx + 16 + i * 120, cy + 44, 112, 24)) { g_opt_a = i; return true; }
        return hit_field(ms, 0, cx + 16, cy + 76, 185, id == 9 ? "Lado/Base/R:" : "a/R:") ||
               hit_field(ms, 1, cx + 210, cy + 76, 185, id == 9 ? "Alt./Base2:" : "b/H:") ||
               hit_field(ms, 2, cx + 404, cy + 76, 185, id == 9 ? "Param 3:" : "c:");
    }
    if (id == 11) return hit_field(ms, 0, cx + 16, cy + 44, cw - 32, "Numeros:");
    if (id == 12) {
        if (hit(ms, cx + 16, cy + 44, 100, 24)) { g_opt_a = 0; return true; }
        if (hit(ms, cx + 124, cy + 44, 100, 24)) { g_opt_a = 1; return true; }
        return hit_field(ms, 0, cx + 16, cy + 76, 185, "a1:") || hit_field(ms, 1, cx + 210, cy + 76, 185, g_opt_a == 0 ? "r:" : "q:") || hit_field(ms, 2, cx + 404, cy + 76, 185, "n (1..12):");
    }
    if (id == 13) return hit_field(ms, 0, cx+16, cy+44, 140, "a:") || hit_field(ms, 1, cx+168, cy+44, 140, "b:") || hit_field(ms, 2, cx+320, cy+44, 140, "c:") || hit_field(ms, 3, cx+472, cy+44, 140, "d:");
    if (id == 14) return hit_field(ms, 0, cx+16, cy+44, 115, "x3:") || hit_field(ms, 1, cx+138, cy+44, 115, "x2:") || hit_field(ms, 2, cx+260, cy+44, 115, "x1:") || hit_field(ms, 3, cx+382, cy+44, 115, "k:") || hit_field(ms, 4, cx+504, cy+44, 118, "x0:");
    if (id == 15) return hit_field(ms, 0, cx+16, cy+44, 145, "Re(A):") || hit_field(ms, 1, cx+168, cy+44, 145, "Im(A):") || hit_field(ms, 2, cx+320, cy+44, 145, "Re(B):") || hit_field(ms, 3, cx+472, cy+44, 145, "Im(B):");
    if (id == 16) return hit_field(ms, 0, cx+16, cy+44, 280, "Cateto a:") || hit_field(ms, 1, cx+320, cy+44, 280, "Cateto b:");
    if (id == 17) {
        if (hit(ms, cx + 16, cy + 44, 150, 26)) { cat0_sieve_step(); sfx(720, 15); return true; }
        if (hit(ms, cx + 178, cy + 44, 130, 26)) { while (!g_u.sieve.done) cat0_sieve_step(); sfx(880, 25); return true; }
        if (hit(ms, cx + 320, cy + 44, 100, 26)) { cat0_sieve_reset(); return true; }
        return false;
    }
    if (id == 18) {
        for (int i = 0; i < 4; i++) if (hit(ms, cx + 16 + i * 54, cy + 44, 46, 24)) { g_opt_a = i; return true; }
        return hit_field(ms, 0, cx+16, cy+76, 145, "N1:") || hit_field(ms, 1, cx+168, cy+76, 145, "D1:") || hit_field(ms, 2, cx+320, cy+76, 145, "N2:") || hit_field(ms, 3, cx+472, cy+76, 145, "D2:");
    }
    if (id == 19) return hit_field(ms, 0, cx+16, cy+44, 145, "P1:") || hit_field(ms, 1, cx+168, cy+44, 145, "P2:") || hit_field(ms, 2, cx+320, cy+44, 145, "P3:") || hit_field(ms, 3, cx+472, cy+44, 145, "P4:");
    return false;
}

static bool cat0_key(int id, uint8_t k) {
    if (id == 17 && (k == ' ' || k == '\n' || k == '\r')) { cat0_sieve_step(); return true; }
    if (g_f_count > 0) { field_handle_key(k, (id != 7 && id != 11 && id != 19)); return true; }
    return false;
}

#endif
