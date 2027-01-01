#ifndef AETHER_APP100_CAT3_H
#define AETHER_APP100_CAT3_H

#include "app100_core.h"

static void cat3_draw_fix(int x, int y, const char *lbl, int32_t v_x100, uint32_t col) {
    char b[64], nb[24];
    g_api->k_strcpy(b, lbl); fmt_fixed2(v_x100, nb); g_api->k_strcat(b, nb);
    g_api->gfx_draw_text_bold(x, y, b, col);
}

static int32_t cat3_jdn(int y, int m, int d) {
    int a = (14 - m) / 12;
    int yy = y + 4800 - a;
    int mm = m + 12 * a - 3;
    return d + (153 * mm + 2) / 5 + 365 * yy + yy / 4 - yy / 100 + yy / 400 - 32045;
}

static void cat3_init(int id) {
    g_f_focus = 0; g_opt_a = 0; g_opt_b = 0; g_opt_c = 0;
    switch (id) {
        case 60: g_f_count = 0; g_u.pomo.sec_left = 1500; g_u.pomo.mode = 0; g_u.pomo.cycles = 0; g_u.pomo.run = false; g_u.pomo.last_s = g_api->timer_get_seconds(); break;
        case 61: g_f_count = 1; app_set_field(0, "Testar USB Wi-Fi no Aether"); g_u.todo.count = 3;
            g_api->k_strcpy(g_u.todo.items[0], "Compilar kernel v3.15"); g_u.todo.done[0] = 1;
            g_api->k_strcpy(g_u.todo.items[1], "Rodar 100 apps no desktop"); g_u.todo.done[1] = 0;
            g_api->k_strcpy(g_u.todo.items[2], "Jogar DOOM e xadrez"); g_u.todo.done[2] = 0;
            break;
        case 62: g_f_count = 1; g_u.sticky.slot = 0;
            g_api->k_strcpy(g_u.sticky.txt[0], "Lembrete: Aether roda 100% em memoria e FAT32!");
            g_api->k_strcpy(g_u.sticky.txt[1], "Ideias: criar backup no pendrive.");
            g_api->k_strcpy(g_u.sticky.txt[2], "Compras: cabo ethernet, adaptador USB.");
            g_api->k_strcpy(g_u.sticky.txt[3], "Anotacao rapida livre.");
            app_set_field(0, g_u.sticky.txt[0]);
            break;
        case 63: g_f_count = 1; app_set_field(0, "100"); break;
        case 64: g_f_count = 3; app_set_field(0, "50000"); app_set_field(1, "1.2"); app_set_field(2, "24"); break;
        case 65: g_f_count = 3; app_set_field(0, "240"); app_set_field(1, "10"); app_set_field(2, "4"); break;
        case 66: g_f_count = 3; app_set_field(0, "199"); app_set_field(1, "20"); app_set_field(2, "120"); break;
        case 67: g_f_count = 1; app_set_field(0, "4500"); break;
        case 68: g_f_count = 3; app_set_field(0, "72"); app_set_field(1, "175"); app_set_field(2, "28"); break;
        case 69: g_f_count = 1; app_set_field(0, "70"); g_u.water.glasses = 4; g_u.water.goal_ml = 2450; break;
        case 70: g_f_count = 2; app_set_field(0, "28"); app_set_field(1, "64"); break;
        case 71: g_f_count = 2; app_set_field(0, "10"); app_set_field(1, "52"); break;
        case 72: g_f_count = 0; g_u.alarm.sec_left = 120; g_u.alarm.init_sec = 120; g_u.alarm.run = false; g_u.alarm.ringing = false; g_u.alarm.last_s = g_api->timer_get_seconds(); break;
        case 73: g_f_count = 3; app_set_field(0, "15"); app_set_field(1, "6"); app_set_field(2, "2000"); break;
        case 74: g_f_count = 2; app_set_field(0, "01/01/2026"); app_set_field(1, "29/12/2026"); break;
        case 75: g_f_count = 0; break;
        case 76: case 77: case 78: case 79: g_f_count = 1; app_set_field(0, id == 79 ? "45" : (id == 78 ? "4096" : "100")); break;
        default: g_f_count = 0; break;
    }
}

static void cat3_tick(int id, uint32_t now) {
    (void)now;
    uint32_t s = g_api->timer_get_seconds();
    if (id == 60 && g_u.pomo.run && s != g_u.pomo.last_s) {
        g_u.pomo.last_s = s;
        if (g_u.pomo.sec_left > 0) g_u.pomo.sec_left--;
        else { g_u.pomo.run = false; g_u.pomo.cycles++; sfx(880, 180); }
    } else if (id == 72 && g_u.alarm.run && s != g_u.alarm.last_s) {
        g_u.alarm.last_s = s;
        if (g_u.alarm.sec_left > 0) g_u.alarm.sec_left--;
        else { g_u.alarm.run = false; g_u.alarm.ringing = true; sfx(960, 220); }
    }
}

static void cat3_draw(int id, int cx, int cy, int cw, int ch) {
    (void)ch;
    char buf[96], nb[24];
    switch (id) {
        case 60: { /* Pomodoro */
            int m = g_u.pomo.sec_left / 60, s = g_u.pomo.sec_left % 60;
            buf[0] = (char)('0' + m / 10); buf[1] = (char)('0' + m % 10); buf[2] = ':';
            buf[3] = (char)('0' + s / 10); buf[4] = (char)('0' + s % 10); buf[5] = '\0';
            draw_card(cx + 120, cy + 54, 400, 170, g_u.pomo.mode == 0 ? "Sessao FOCO (25m)" : "Sessao PAUSA (5m)");
            g_api->gfx_draw_text_scale(cx + 225, cy + 108, buf, g_u.pomo.mode == 0 ? C_RED : C_GREEN, 4);
            draw_btn(cx + 120, cy + 244, 125, 34, g_u.pomo.run ? "Pausar" : "Iniciar", C_GREEN, C_BLACK);
            draw_btn(cx + 258, cy + 244, 125, 34, "Foco 25m", C_ACCENT, C_BLACK);
            draw_btn(cx + 396, cy + 244, 125, 34, "Pausa 5m", C_PANEL, C_WHITE);
            g_api->k_itoa(g_u.pomo.cycles, nb); g_api->k_strcpy(buf, "Ciclos concluidos: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 120, cy + 304, buf, C_YELLOW);
            break;
        }
        case 61: { /* Checklist */
            draw_field(0, cx + 16, cy + 44, cw - 160, "Nova:");
            draw_btn(cx + cw - 134, cy + 44, 118, 22, "+ Adicionar", C_GREEN, C_BLACK);
            for (int i = 0; i < g_u.todo.count; i++) {
                int y = cy + 82 + i * 34;
                g_api->gfx_fill_rect(cx + 16, y, cw - 100, 28, C_CARD);
                g_api->gfx_draw_text_bold(cx + 26, y + 6, g_u.todo.done[i] ? "[X]" : "[ ]", g_u.todo.done[i] ? C_GREEN : C_YELLOW);
                g_api->gfx_draw_text(cx + 62, y + 6, g_u.todo.items[i], g_u.todo.done[i] ? C_MUTED : C_TEXT);
                draw_btn(cx + cw - 76, y, 60, 28, "Del", C_RED, C_WHITE);
            }
            break;
        }
        case 62: { /* Post-it */
            static const uint32_t PC[4] = { RGB(253,224,71), RGB(134,239,172), RGB(147,197,253), RGB(249,168,212) };
            for (int i = 0; i < 4; i++) {
                g_api->k_itoa(i + 1, nb); g_api->k_strcpy(buf, "Nota #"); g_api->k_strcat(buf, nb);
                draw_btn(cx + 16 + i * 150, cy + 44, 140, 24, buf, g_u.sticky.slot == i ? PC[i] : C_PANEL, g_u.sticky.slot == i ? C_BLACK : C_WHITE);
            }
            draw_field(0, cx + 16, cy + 78, cw - 32, "Editar:");
            g_api->k_strncpy(g_u.sticky.txt[g_u.sticky.slot], g_f[0], 127);
            g_api->gfx_fill_rounded_rect(cx + 16, cy + 116, cw - 32, 230, 8, PC[g_u.sticky.slot]);
            g_api->gfx_draw_text_bold(cx + 32, cy + 148, g_u.sticky.txt[g_u.sticky.slot], C_BLACK);
            break;
        }
        case 63: { /* Cambio */
            static const char *const CUR[5] = { "USD (Dolar) = ", "EUR (Euro)  = ", "GBP (Libra) = ", "ARS (Peso)  = ", "JPY (Iene)  = " };
            static const int32_t RATE_X100[5] = { 580, 625, 735, 1, 4 };
            draw_field(0, cx + 16, cy + 44, 300, "Valor BRL R$:");
            int32_t brl = parse_fixed2(g_f[0]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Conversao Estimada (BRL -> Moedas)");
            for (int i = 0; i < 5; i++) {
                int32_t val = (brl * 100) / RATE_X100[i];
                cat3_draw_fix(cx + 30, cy + 128 + i * 40, CUR[i], val, C_GREEN);
            }
            break;
        }
        case 64: { /* SAC vs Price */
            draw_field(0, cx + 16, cy + 44, 195, "Valor:");
            draw_field(1, cx + 220, cy + 44, 195, "Juros %/m:");
            draw_field(2, cx + 424, cy + 44, 185, "Meses:");
            int32_t pv = parse_fixed2(g_f[0]); /* cents */
            int32_t j_bp = parse_fixed2(g_f[1]); /* 1.20 -> 120 */
            int n = g_api->k_atoi(g_f[2]); if (n < 1) n = 1; if (n > 360) n = 360;
            int32_t sac_amort = pv / n;
            int32_t sac_p1 = sac_amort + (int32_t)u64_div32((uint64_t)pv * (uint64_t)j_bp, 10000U);
            int32_t sac_pn = sac_amort + (int32_t)u64_div32((uint64_t)sac_amort * (uint64_t)j_bp, 10000U);
            int32_t sac_tot = ((sac_p1 + sac_pn) / 2) * n;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Comparativo SAC vs Tabela Price");
            cat3_draw_fix(cx + 30, cy + 128, "SAC 1a Parcela   : R$ ", sac_p1, C_YELLOW);
            cat3_draw_fix(cx + 30, cy + 162, "SAC Ult. Parcela : R$ ", sac_pn, C_GREEN);
            cat3_draw_fix(cx + 30, cy + 196, "SAC Total Pago   : R$ ", sac_tot, C_ACCENT);
            cat3_draw_fix(cx + 30, cy + 240, "Price Aprox. Fixa: R$ ", (sac_p1 + sac_pn) / 2 + (sac_p1 - sac_pn) / 10, C_ORANGE);
            break;
        }
        case 65: { /* Racha Conta */
            draw_field(0, cx + 16, cy + 44, 195, "Conta R$:");
            draw_field(1, cx + 220, cy + 44, 195, "Gorjeta %:");
            draw_field(2, cx + 424, cy + 44, 185, "Pessoas:");
            int32_t c = parse_fixed2(g_f[0]), g = parse_fixed2(g_f[1]); int p = g_api->k_atoi(g_f[2]); if (p < 1) p = 1;
            int32_t tot = c + (c * g) / 10000;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Divisao de Despesa");
            cat3_draw_fix(cx + 30, cy + 132, "Total c/ Gorjeta : R$ ", tot, C_YELLOW);
            cat3_draw_fix(cx + 30, cy + 174, "Valor por Pessoa : R$ ", tot / p, C_GREEN);
            break;
        }
        case 66: { /* Desconto & Margem */
            draw_field(0, cx + 16, cy + 44, 195, "Venda R$:");
            draw_field(1, cx + 220, cy + 44, 195, "Desc %:");
            draw_field(2, cx + 424, cy + 44, 185, "Custo R$:");
            int32_t v = parse_fixed2(g_f[0]), d = parse_fixed2(g_f[1]), cu = parse_fixed2(g_f[2]);
            int32_t vf = v - (v * d) / 10000;
            int32_t luc = vf - cu;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Precificacao & Margem");
            cat3_draw_fix(cx + 30, cy + 130, "Preco Final  : R$ ", vf, C_ACCENT);
            cat3_draw_fix(cx + 30, cy + 168, "Lucro Liquido: R$ ", luc, luc >= 0 ? C_GREEN : C_RED);
            if (vf > 0) cat3_draw_fix(cx + 30, cy + 206, "Margem (%)   : ", (luc * 10000) / vf, C_YELLOW);
            break;
        }
        case 67: { /* 50-30-20 */
            draw_field(0, cx + 16, cy + 44, 320, "Renda Mensal R$:");
            int32_t r = parse_fixed2(g_f[0]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Regra 50 / 30 / 20");
            cat3_draw_fix(cx + 30, cy + 130, "50% Essenciais   : R$ ", (r * 50) / 100, C_ACCENT);
            cat3_draw_fix(cx + 30, cy + 174, "30% Desejos/Lazer: R$ ", (r * 30) / 100, C_YELLOW);
            cat3_draw_fix(cx + 30, cy + 218, "20% Investimentos: R$ ", (r * 20) / 100, C_GREEN);
            break;
        }
        case 68: { /* TMB Mifflin */
            draw_btn(cx + 16, cy + 44, 110, 24, g_opt_a ? "Mulher" : "Homem", C_ACCENT, C_BLACK);
            draw_field(0, cx + 138, cy + 44, 145, "Kg:");
            draw_field(1, cx + 292, cy + 44, 145, "cm:");
            draw_field(2, cx + 446, cy + 44, 155, "Idade:");
            int32_t w = g_api->k_atoi(g_f[0]), h = g_api->k_atoi(g_f[1]), age = g_api->k_atoi(g_f[2]);
            int32_t bmr = 10 * w + (625 * h) / 100 - 5 * age + (g_opt_a ? -161 : 5);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Taxa Metabolica Basal (Mifflin-St Jeor)");
            g_api->k_itoa(bmr, nb); g_api->k_strcpy(buf, "TMB Basal       : "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " kcal/dia");
            g_api->gfx_draw_text_bold(cx + 30, cy + 132, buf, C_YELLOW);
            g_api->k_itoa((bmr * 137) / 100, nb); g_api->k_strcpy(buf, "Treino Moderado : "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " kcal/dia");
            g_api->gfx_draw_text_bold(cx + 30, cy + 172, buf, C_GREEN);
            break;
        }
        case 69: { /* Hidratacao */
            draw_field(0, cx + 16, cy + 44, 220, "Peso (kg):");
            int32_t w = g_api->k_atoi(g_f[0]); int goal = w * 35; if (goal < 500) goal = 2000;
            int drunk = g_u.water.glasses * 250;
            draw_btn(cx + 260, cy + 44, 160, 26, "+1 Copo (250ml)", C_ACCENT, C_BLACK);
            draw_btn(cx + 430, cy + 44, 120, 26, "Zerar Dia", C_PANEL, C_WHITE);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Progresso Hidrico Diario");
            g_api->k_itoa(drunk, nb); g_api->k_strcpy(buf, "Ingerido: "); g_api->k_strcat(buf, nb);
            g_api->k_strcat(buf, " ml  /  Meta: "); g_api->k_itoa(goal, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " ml");
            g_api->gfx_draw_text_bold(cx + 30, cy + 130, buf, C_YELLOW);
            int pct = (drunk * 100) / goal; if (pct > 100) pct = 100;
            g_api->gfx_fill_rect(cx + 30, cy + 170, 540, 30, C_BLACK);
            g_api->gfx_fill_rect(cx + 30, cy + 170, (pct * 540) / 100, 30, C_ACCENT);
            break;
        }
        case 70: { /* Zonas Cardiacas */
            draw_field(0, cx + 16, cy + 44, 260, "Idade:");
            draw_field(1, cx + 296, cy + 44, 280, "FC Repouso:");
            int age = g_api->k_atoi(g_f[0]), rest = g_api->k_atoi(g_f[1]);
            int fcm = 220 - age, hrr = fcm - rest;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Zonas Karvonen (FC Max = 220 - Idade)");
            static const int LO[5] = {50,60,70,80,90};
            for (int z = 0; z < 5; z++) {
                int z1 = rest + (hrr * LO[z]) / 100, z2 = rest + (hrr * (LO[z] + 10)) / 100;
                g_api->k_itoa(z + 1, nb); g_api->k_strcpy(buf, "Zona Z"); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, ": ");
                g_api->k_itoa(z1, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " .. ");
                g_api->k_itoa(z2, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " bpm");
                g_api->gfx_draw_text_bold(cx + 30, cy + 124 + z * 38, buf, z >= 3 ? C_ORANGE : C_GREEN);
            }
            break;
        }
        case 71: { /* Pace Corrida */
            draw_field(0, cx + 16, cy + 44, 280, "Dist (km):");
            draw_field(1, cx + 310, cy + 44, 280, "Tempo (min):");
            int32_t d = parse_fixed2(g_f[0]), t = parse_fixed2(g_f[1]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Ritmo e Velocidade");
            if (d > 0 && t > 0) {
                int32_t pace_s = (t * 60) / d;
                g_api->k_itoa(pace_s / 60, nb); g_api->k_strcpy(buf, "Pace: "); g_api->k_strcat(buf, nb);
                g_api->k_strcat(buf, ":"); g_api->k_itoa(pace_s % 60, nb); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " min/km");
                g_api->gfx_draw_text_bold(cx + 30, cy + 132, buf, C_GREEN);
                cat3_draw_fix(cx + 30, cy + 174, "Velocidade Media (km/h): ", (d * 6000) / t, C_YELLOW);
            }
            break;
        }
        case 72: { /* Alarme Regressivo */
            int m = g_u.alarm.sec_left / 60, s = g_u.alarm.sec_left % 60;
            buf[0] = (char)('0' + m / 10); buf[1] = (char)('0' + m % 10); buf[2] = ':';
            buf[3] = (char)('0' + s / 10); buf[4] = (char)('0' + s % 10); buf[5] = '\0';
            draw_card(cx + 120, cy + 54, 400, 170, g_u.alarm.ringing ? "TEMPO ESGOTADO!" : "Despertador HDA");
            g_api->gfx_draw_text_scale(cx + 225, cy + 108, buf, g_u.alarm.ringing ? C_RED : C_ACCENT, 4);
            draw_btn(cx + 120, cy + 244, 100, 34, g_u.alarm.run ? "Pausar" : "Iniciar", C_GREEN, C_BLACK);
            draw_btn(cx + 230, cy + 244, 90, 34, "+1 min", C_PANEL, C_WHITE);
            draw_btn(cx + 330, cy + 244, 90, 34, "-30s", C_PANEL, C_WHITE);
            draw_btn(cx + 430, cy + 244, 90, 34, "Reset", C_RED, C_WHITE);
            break;
        }
        case 73: { /* Idade Exata RTC */
            draw_field(0, cx + 16, cy + 44, 180, "Dia:");
            draw_field(1, cx + 210, cy + 44, 180, "Mes:");
            draw_field(2, cx + 404, cy + 44, 195, "Ano:");
            rtc_time_t rt; g_api->rtc_read(&rt);
            int d = g_api->k_atoi(g_f[0]), m = g_api->k_atoi(g_f[1]), y = g_api->k_atoi(g_f[2]);
            int cyr = rt.year ? rt.year : 2026, cm = rt.month ? rt.month : 12, cd = rt.day ? rt.day : 29;
            int32_t days = cat3_jdn(cyr, cm, cd) - cat3_jdn(y, m, d);
            int yrs = cyr - y; if (cm < m || (cm == m && cd < d)) yrs--;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Idade Exata (RTC CMOS)");
            g_api->k_itoa(yrs, nb); g_api->k_strcpy(buf, "Idade atual: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " anos");
            g_api->gfx_draw_text_scale(cx + 30, cy + 132, buf, C_YELLOW, 2);
            g_api->k_itoa(days, nb); g_api->k_strcpy(buf, "Total dias vividos: "); g_api->k_strcat(buf, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 198, buf, C_GREEN);
            break;
        }
        case 74: { /* Dif Datas */
            draw_field(0, cx + 16, cy + 44, 280, "Data 1 (DD/MM/AAAA):");
            draw_field(1, cx + 310, cy + 44, 290, "Data 2:");
            int d1 = g_api->k_atoi(g_f[0]), m1 = g_api->k_atoi(g_f[0] + 3), y1 = g_api->k_atoi(g_f[0] + 6);
            int d2 = g_api->k_atoi(g_f[1]), m2 = g_api->k_atoi(g_f[1] + 3), y2 = g_api->k_atoi(g_f[1] + 6);
            int32_t j1 = cat3_jdn(y1, m1 ? m1 : 1, d1 ? d1 : 1), j2 = cat3_jdn(y2, m2 ? m2 : 1, d2 ? d2 : 1);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Diferenca & Dia da Semana");
            g_api->k_itoa(iabs32(j2 - j1), nb); g_api->k_strcpy(buf, "Diferenca exata: "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " dias");
            g_api->gfx_draw_text_scale(cx + 30, cy + 140, buf, C_GREEN, 2);
            break;
        }
        case 75: { /* Relogio Mundial */
            rtc_time_t rt; g_api->rtc_read(&rt);
            static const char *const ZN[6] = { "Brasilia (UTC-3)", "Nova York (UTC-5)", "Lisboa (UTC+0)", "Paris (UTC+1)", "Toquio (UTC+9)", "Sydney (UTC+11)" };
            static const int OFFS[6] = { 0, -2, 3, 4, 12, 14 };
            draw_card(cx + 16, cy + 50, cw - 32, 320, "Fusos Horarios Ao Vivo (RTC)");
            for (int i = 0; i < 6; i++) {
                int h = ((int)rt.hour + OFFS[i] + 24) % 24;
                buf[0] = (char)('0' + h / 10); buf[1] = (char)('0' + h % 10); buf[2] = ':';
                buf[3] = (char)('0' + rt.min / 10); buf[4] = (char)('0' + rt.min % 10); buf[5] = ':';
                buf[6] = (char)('0' + rt.sec / 10); buf[7] = (char)('0' + rt.sec % 10); buf[8] = '\0';
                int bx = cx + 30 + (i % 2) * 290, by = cy + 92 + (i / 2) * 86;
                g_api->gfx_fill_rounded_rect(bx, by, 270, 72, 6, C_PANEL);
                g_api->gfx_draw_text(bx + 12, by + 10, ZN[i], C_MUTED);
                g_api->gfx_draw_text_scale(bx + 12, by + 32, buf, C_YELLOW, 2);
            }
            break;
        }
        case 76: { /* Energia */
            draw_field(0, cx + 16, cy + 44, 300, "Joules (J):");
            int32_t j = parse_fixed2(g_f[0]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Conversor de Energia");
            cat3_draw_fix(cx + 30, cy + 130, "Calorias (cal) : ", (j * 100) / 418, C_GREEN);
            cat3_draw_fix(cx + 30, cy + 168, "Watt-hora (Wh) : ", j / 36, C_YELLOW);
            cat3_draw_fix(cx + 30, cy + 206, "BTU            : ", (j * 100) / 105506, C_ACCENT);
            break;
        }
        case 77: { /* Pressao */
            draw_field(0, cx + 16, cy + 44, 300, "kPa:");
            int32_t kpa = parse_fixed2(g_f[0]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Conversor de Pressao");
            cat3_draw_fix(cx + 30, cy + 130, "Bar  : ", kpa / 100, C_GREEN);
            cat3_draw_fix(cx + 30, cy + 168, "PSI  : ", (kpa * 145) / 1000, C_YELLOW);
            cat3_draw_fix(cx + 30, cy + 206, "ATM  : ", (kpa * 100) / 10132, C_ACCENT);
            cat3_draw_fix(cx + 30, cy + 244, "mmHg : ", (kpa * 750) / 100, C_TEXT);
            break;
        }
        case 78: { /* Dados MB/GB */
            draw_field(0, cx + 16, cy + 44, 300, "Megabytes (MB):");
            int32_t mb = g_api->k_atoi(g_f[0]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Armazenamento & Tempo Download");
            cat3_draw_fix(cx + 30, cy + 130, "Gigabytes (GB)  : ", (mb * 100) / 1024, C_GREEN);
            g_api->k_itoa(mb * 8 / 100, nb); g_api->k_strcpy(buf, "Download 100 Mbps ~ "); g_api->k_strcat(buf, nb); g_api->k_strcat(buf, " seg");
            g_api->gfx_draw_text_bold(cx + 30, cy + 174, buf, C_YELLOW);
            break;
        }
        case 79: { /* Angulos */
            draw_field(0, cx + 16, cy + 44, 300, "Graus (deg):");
            int32_t deg = parse_fixed2(g_f[0]);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Radianos & Grados");
            cat3_draw_fix(cx + 30, cy + 130, "Radianos (rad) : ", (deg * 314) / 18000, C_GREEN);
            cat3_draw_fix(cx + 30, cy + 168, "Grados (gon)   : ", (deg * 10) / 9, C_YELLOW);
            cat3_draw_fix(cx + 30, cy + 206, "Voltas (rev)   : ", (deg * 100) / 36000, C_ACCENT);
            break;
        }
    }
}

static bool cat3_mouse(int id, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)ch;
    if (!ms->left_pressed) return false;
    if (id == 60) {
        if (hit(ms, cx + 120, cy + 244, 125, 34)) { g_u.pomo.run = !g_u.pomo.run; g_u.pomo.last_s = g_api->timer_get_seconds(); return true; }
        if (hit(ms, cx + 258, cy + 244, 125, 34)) { g_u.pomo.mode = 0; g_u.pomo.sec_left = 1500; g_u.pomo.run = false; return true; }
        if (hit(ms, cx + 396, cy + 244, 125, 34)) { g_u.pomo.mode = 1; g_u.pomo.sec_left = 300; g_u.pomo.run = false; return true; }
        return false;
    }
    if (id == 61) {
        if (hit(ms, cx + cw - 134, cy + 44, 118, 22) && g_u.todo.count < 8 && g_f[0][0]) {
            g_api->k_strncpy(g_u.todo.items[g_u.todo.count], g_f[0], 35);
            g_u.todo.done[g_u.todo.count++] = 0; app_set_field(0, ""); sfx(720, 15); return true;
        }
        for (int i = 0; i < g_u.todo.count; i++) {
            int y = cy + 82 + i * 34;
            if (hit(ms, cx + cw - 76, y, 60, 28)) {
                for (int k = i; k < g_u.todo.count - 1; k++) { g_api->k_strcpy(g_u.todo.items[k], g_u.todo.items[k + 1]); g_u.todo.done[k] = g_u.todo.done[k + 1]; }
                g_u.todo.count--; return true;
            }
            if (hit(ms, cx + 16, y, cw - 100, 28)) { g_u.todo.done[i] ^= 1; return true; }
        }
        return hit_field(ms, 0, cx + 16, cy + 44, cw - 160, "Nova:");
    }
    if (id == 62) {
        for (int i = 0; i < 4; i++) if (hit(ms, cx + 16 + i * 150, cy + 44, 140, 24)) {
            g_u.sticky.slot = i; app_set_field(0, g_u.sticky.txt[i]); return true;
        }
        return hit_field(ms, 0, cx + 16, cy + 78, cw - 32, "Editar:");
    }
    if (id == 68) {
        if (hit(ms, cx + 16, cy + 44, 110, 24)) { g_opt_a ^= 1; return true; }
        return hit_field(ms, 0, cx + 138, cy + 44, 145, "Kg:") || hit_field(ms, 1, cx + 292, cy + 44, 145, "cm:") || hit_field(ms, 2, cx + 446, cy + 44, 155, "Idade:");
    }
    if (id == 69) {
        if (hit(ms, cx + 260, cy + 44, 160, 26)) { g_u.water.glasses++; sfx(780, 18); return true; }
        if (hit(ms, cx + 430, cy + 44, 120, 26)) { g_u.water.glasses = 0; return true; }
        return hit_field(ms, 0, cx + 16, cy + 44, 220, "Peso (kg):");
    }
    if (id == 72) {
        if (hit(ms, cx + 120, cy + 244, 100, 34)) { g_u.alarm.run = !g_u.alarm.run; g_u.alarm.ringing = false; g_u.alarm.last_s = g_api->timer_get_seconds(); return true; }
        if (hit(ms, cx + 230, cy + 244, 90, 34)) { g_u.alarm.sec_left += 60; return true; }
        if (hit(ms, cx + 330, cy + 244, 90, 34)) { g_u.alarm.sec_left = g_u.alarm.sec_left > 30 ? g_u.alarm.sec_left - 30 : 0; return true; }
        if (hit(ms, cx + 430, cy + 244, 90, 34)) { g_u.alarm.sec_left = 120; g_u.alarm.run = false; g_u.alarm.ringing = false; return true; }
        return false;
    }
    if (id == 64 || id == 65 || id == 66) return hit_field(ms, 0, cx + 16, cy + 44, 195, "Valor:") || hit_field(ms, 1, cx + 220, cy + 44, 195, "Juros %/m:") || hit_field(ms, 2, cx + 424, cy + 44, 185, "Meses:");
    if (id == 70 || id == 71) return hit_field(ms, 0, cx + 16, cy + 44, 280, "Dist (km):") || hit_field(ms, 1, cx + 296, cy + 44, 290, "Tempo (min):");
    if (id == 74) return hit_field(ms, 0, cx + 16, cy + 44, 280, "Data 1 (DD/MM/AAAA):") || hit_field(ms, 1, cx + 310, cy + 44, 290, "Data 2:");
    if (id == 73) return hit_field(ms, 0, cx + 16, cy + 44, 180, "Dia:") || hit_field(ms, 1, cx + 210, cy + 44, 180, "Mes:") || hit_field(ms, 2, cx + 404, cy + 44, 195, "Ano:");
    if (g_f_count == 1) { g_f_focus = 0; return true; }
    return false;
}

static bool cat3_key(int id, uint8_t k) {
    if (id == 61 && (k == '\n' || k == '\r') && g_u.todo.count < 8 && g_f[0][0]) {
        g_api->k_strncpy(g_u.todo.items[g_u.todo.count], g_f[0], 35);
        g_u.todo.done[g_u.todo.count++] = 0; app_set_field(0, ""); sfx(720, 15); return true;
    }
    if (g_f_count > 0) { field_handle_key(k, (id != 61 && id != 62 && id != 74)); return true; }
    return false;
}

#endif
