#ifndef AETHER_APP100_CAT1_H
#define AETHER_APP100_CAT1_H

#include "app100_core.h"

static void cat1_byte_hex(uint8_t v, char *out) {
    static const char H[] = "0123456789ABCDEF";
    out[0] = H[(v >> 4) & 15]; out[1] = H[v & 15]; out[2] = '\0';
}

static const char *cat1_morse_code(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    static const char *const AZ[26] = {
        ".-","-...","-.-.","-..",".","..-.","--.","....","..",".---",
        "-.-",".-..","--","-.","---",".--.","--.-",".-.","...","-",
        "..-","...-",".--","-..-","-.--","--.."
    };
    static const char *const DG[10] = {
        "-----",".----","..---","...--","....-",".....","-....","--...","---..","----."
    };
    if (c >= 'A' && c <= 'Z') return AZ[c - 'A'];
    if (c >= '0' && c <= '9') return DG[c - '0'];
    if (c == ' ') return "/";
    return "";
}

static void cat1_parse_ipv4(const char *s, uint8_t ip[4]) {
    for (int i = 0; i < 4; i++) ip[i] = 0;
    int idx = 0, cur = 0;
    while (*s && idx < 4) {
        if (*s >= '0' && *s <= '9') cur = cur * 10 + (*s - '0');
        else if (*s == '.') { ip[idx++] = (uint8_t)(cur > 255 ? 255 : cur); cur = 0; }
        s++;
    }
    if (idx < 4) ip[idx] = (uint8_t)(cur > 255 ? 255 : cur);
}

static void cat1_fmt_ip(const uint8_t ip[4], char *out) {
    char nb[8]; out[0] = '\0';
    for (int i = 0; i < 4; i++) {
        g_api->k_itoa(ip[i], nb);
        g_api->k_strcat(out, nb);
        if (i < 3) g_api->k_strcat(out, ".");
    }
}

static void cat1_init(int id) {
    g_f_focus = 0; g_opt_a = 0; g_opt_b = 0; g_opt_c = 0;
    switch (id) {
        case 20: g_f_count = 2; app_set_field(0, "AETHER OS"); app_set_field(1, "CHAVE"); break;
        case 21: g_f_count = 2; app_set_field(0, "Segredo X86"); app_set_field(1, "A5"); break;
        case 22: g_f_count = 1; app_set_field(0, "SOS AETHER"); break;
        case 23: g_f_count = 1; app_set_field(0, "Ola Mundo 100%!"); break;
        case 24: g_f_count = 1; g_opt_a = 16; g_opt_b = 1; app_set_field(0, "Aether#9x!Kp2Qz7"); break;
        case 25: g_f_count = 1; app_set_field(0, "Aether@2026!"); break;
        case 26: g_f_count = 1; app_set_field(0, "Aether"); break;
        case 27: g_f_count = 1; app_set_field(0, "aether os kernel gui"); break;
        case 28: g_f_count = 1; app_set_field(0, "Aether-x86 OS roda 100 apps em C"); break;
        case 29: g_f_count = 2; app_set_field(0, "kernel_v314_ok"); app_set_field(1, "kernel_v315_ok"); break;
        case 30: g_f_count = 2; app_set_field(0, "192.168.1.45"); app_set_field(1, "24"); break;
        case 31: g_f_count = 0; g_opt_a = 0x5A3C; g_opt_b = 0x0FF0; g_opt_c = 0; break;
        case 32: g_f_count = 1; app_set_field(0, "52998224725"); break;
        case 33: g_f_count = 1; app_set_field(0, "4532015112830366"); break;
        case 34: g_f_count = 1; app_set_field(0, "AABBCCDDEEFFGG123"); break;
        case 35: g_f_count = 1; app_set_field(0, "AAAAABBBCCDAA"); break;
        case 36: g_f_count = 1; app_set_field(0, "SEGURANCA AETHER"); break;
        case 37: g_f_count = 1; app_set_field(0, "Aether OS 100 Apps!"); break;
        case 38: g_f_count = 1; app_set_field(0, "1767000000"); break;
        case 39: g_f_count = 1; app_set_field(0, "-12.625"); break;
        default: g_f_count = 0; break;
    }
}

static void cat1_gen_pwd(void) {
    static const char L[] = "abcdefghijklmnopqrstuvwxyz";
    static const char U[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const char D[] = "0123456789";
    static const char S[] = "!@#$%&*?-_";
    int len = g_opt_a; if (len < 8) len = 8; if (len > 24) len = 24;
    char out[28];
    for (int i = 0; i < len; i++) {
        uint32_t r = rng_next();
        int pool = (int)(r % (g_opt_b ? 4U : 3U));
        if (pool == 0) out[i] = L[r % 26U];
        else if (pool == 1) out[i] = U[r % 26U];
        else if (pool == 2) out[i] = D[r % 10U];
        else out[i] = S[r % 10U];
    }
    out[len] = '\0';
    app_set_field(0, out);
}

static void cat1_gen_cpf(void) {
    char d[12];
    int s1 = 0, s2 = 0;
    for (int i = 0; i < 9; i++) {
        int dig = (int)(rng_next() % 10U);
        d[i] = (char)('0' + dig);
        s1 += dig * (10 - i);
        s2 += dig * (11 - i);
    }
    int r1 = (s1 * 10) % 11; if (r1 == 10) r1 = 0;
    d[9] = (char)('0' + r1);
    s2 += r1 * 2;
    int r2 = (s2 * 10) % 11; if (r2 == 10) r2 = 0;
    d[10] = (char)('0' + r2);
    d[11] = '\0';
    app_set_field(0, d);
}

static void cat1_draw(int id, int cx, int cy, int cw, int ch) {
    (void)ch;
    char out[128], nb[24], hx[8];
    switch (id) {
        case 20: { /* Vigenere */
            draw_field(0, cx + 16, cy + 44, cw - 200, "Texto:");
            draw_btn(cx + cw - 170, cy + 44, 154, 22, g_opt_a ? "Modo: Decifrar" : "Modo: Cifrar", C_ACCENT, C_BLACK);
            draw_field(1, cx + 16, cy + 74, 300, "Chave:");
            const char *txt = g_f[0], *key = g_f[1];
            int kl = (int)g_api->k_strlen(key), ki = 0, oi = 0;
            for (int i = 0; txt[i] && oi < 90; i++) {
                char c = txt[i];
                if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
                if (c >= 'A' && c <= 'Z' && kl > 0) {
                    char kc = key[ki % kl];
                    if (kc >= 'a' && kc <= 'z') kc = (char)(kc - 'a' + 'A');
                    int shift = (kc >= 'A' && kc <= 'Z') ? (kc - 'A') : 0;
                    int p = c - 'A';
                    out[oi++] = (char)('A' + (g_opt_a ? (p - shift + 26) % 26 : (p + shift) % 26));
                    ki++;
                } else out[oi++] = txt[i];
            }
            out[oi] = '\0';
            draw_card(cx + 16, cy + 112, cw - 32, 240, "Resultado Vigenere");
            g_api->gfx_draw_text_bold(cx + 30, cy + 164, out, C_GREEN);
            break;
        }
        case 21: { /* XOR Hex */
            draw_field(0, cx + 16, cy + 44, 360, "Texto:");
            draw_field(1, cx + 388, cy + 44, 220, "Chave:");
            const char *t = g_f[0], *k = g_f[1];
            int kl = (int)g_api->k_strlen(k); if (!kl) kl = 1;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Dump XOR Hex & ASCII");
            out[0] = '\0'; char asc[40]; int ai = 0;
            for (int i = 0; t[i] && i < 20; i++) {
                uint8_t xv = (uint8_t)t[i] ^ (uint8_t)(k[0] ? k[i % kl] : 0x55);
                cat1_byte_hex(xv, hx); g_api->k_strcat(out, hx); g_api->k_strcat(out, " ");
                asc[ai++] = (xv >= 32 && xv < 127) ? (char)xv : '.';
            }
            asc[ai] = '\0';
            g_api->gfx_draw_text_bold(cx + 30, cy + 132, out, C_YELLOW);
            g_api->gfx_draw_text(cx + 30, cy + 178, asc, C_ACCENT);
            break;
        }
        case 22: { /* Morse + Audio */
            draw_field(0, cx + 16, cy + 44, cw - 190, "Texto:");
            draw_btn(cx + cw - 160, cy + 44, 144, 22, "Tocar Som HDA", C_GREEN, C_BLACK);
            out[0] = '\0';
            for (int i = 0; g_f[0][i] && (int)g_api->k_strlen(out) < 68; i++) {
                g_api->k_strcat(out, cat1_morse_code(g_f[0][i]));
                g_api->k_strcat(out, " ");
            }
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Codigo Morse Internacional");
            g_api->gfx_draw_text_bold(cx + 30, cy + 140, out, C_YELLOW);
            g_api->gfx_draw_text(cx + 30, cy + 200, "Clique 'Tocar Som HDA' para reproduzir bips pelo Intel HDA / Speaker.", C_MUTED);
            break;
        }
        case 23: { /* URL Encoder */
            draw_field(0, cx + 16, cy + 44, cw - 190, "Texto/URL:");
            draw_btn(cx + cw - 160, cy + 44, 144, 22, g_opt_a ? "Decode" : "Encode", C_ACCENT, C_BLACK);
            static const char H[] = "0123456789ABCDEF";
            int oi = 0; const char *s = g_f[0];
            if (!g_opt_a) {
                for (int i = 0; s[i] && oi < 70; i++) {
                    uint8_t c = (uint8_t)s[i];
                    if ((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='-'||c=='_'||c=='.') out[oi++] = (char)c;
                    else { out[oi++] = '%'; out[oi++] = H[(c >> 4) & 15]; out[oi++] = H[c & 15]; }
                }
            } else {
                for (int i = 0; s[i] && oi < 70; i++) {
                    if (s[i] == '%' && s[i+1] && s[i+2]) {
                        int hi = s[i+1]>='A'?s[i+1]-'A'+10:s[i+1]-'0';
                        int lo = s[i+2]>='A'?s[i+2]-'A'+10:s[i+2]-'0';
                        out[oi++] = (char)((hi << 4) | lo); i += 2;
                    } else out[oi++] = (s[i] == '+') ? ' ' : s[i];
                }
            }
            out[oi] = '\0';
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Saida RFC 3986");
            g_api->gfx_draw_text_bold(cx + 30, cy + 140, out, C_GREEN);
            break;
        }
        case 24: { /* Gerador Senhas */
            draw_btn(cx + 16, cy + 44, 150, 26, "Gerar Nova Senha", C_GREEN, C_BLACK);
            draw_btn(cx + 178, cy + 44, 110, 26, "Tam -", C_PANEL, C_WHITE);
            draw_btn(cx + 296, cy + 44, 110, 26, "Tam +", C_PANEL, C_WHITE);
            draw_btn(cx + 418, cy + 44, 160, 26, g_opt_b ? "Simbolos: ON" : "Simbolos: OFF", g_opt_b ? C_ACCENT : C_PANEL, g_opt_b ? C_BLACK : C_WHITE);
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Senha Gerada & Entropia");
            g_api->gfx_draw_text_scale(cx + 30, cy + 140, g_f[0], C_YELLOW, 2);
            int ent = (int)g_api->k_strlen(g_f[0]) * (g_opt_b ? 6 : 5);
            g_api->k_itoa(ent, nb); g_api->k_strcpy(out, "Comprimento: "); g_api->k_itoa((int)g_api->k_strlen(g_f[0]), hx);
            g_api->k_strcat(out, hx); g_api->k_strcat(out, " chars  |  Entropia ~ "); g_api->k_strcat(out, nb); g_api->k_strcat(out, " bits");
            g_api->gfx_draw_text_bold(cx + 30, cy + 220, out, C_ACCENT);
            break;
        }
        case 25: { /* Forca de Senha */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Senha:");
            int low=0, up=0, dig=0, sym=0, len=0;
            for (const char *p = g_f[0]; *p; p++) {
                len++;
                if (*p >= 'a' && *p <= 'z') low++;
                else if (*p >= 'A' && *p <= 'Z') up++;
                else if (*p >= '0' && *p <= '9') dig++;
                else sym++;
            }
            int score = len * 5 + (low?10:0) + (up?15:0) + (dig?15:0) + (sym?20:0);
            if (score > 100) score = 100;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Avaliacao de Seguranca");
            g_api->gfx_fill_rect(cx + 30, cy + 130, 540, 26, C_BLACK);
            uint32_t col = score < 40 ? C_RED : (score < 75 ? C_YELLOW : C_GREEN);
            g_api->gfx_fill_rect(cx + 30, cy + 130, (score * 540) / 100, 26, col);
            g_api->gfx_draw_text_bold(cx + 30, cy + 174, score < 40 ? "Nivel: FRACA (crack rapido)" : (score < 75 ? "Nivel: MEDIA" : "Nivel: FORTE (segura)"), col);
            g_api->k_strcpy(out, "Minusculas/Maiusculas/Digitos/Simbolos analizados.");
            g_api->gfx_draw_text(cx + 30, cy + 220, out, C_MUTED);
            break;
        }
        case 26: { /* ASCII <-> Binario */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Texto:");
            draw_card(cx + 16, cy + 84, cw - 32, 286, "Representacao 8-bit por Caractere");
            for (int i = 0; g_f[0][i] && i < 8; i++) {
                uint8_t c = (uint8_t)g_f[0][i];
                char b[10]; for (int k = 7; k >= 0; k--) b[7 - k] = (char)('0' + ((c >> k) & 1));
                b[8] = '\0'; cat1_byte_hex(c, hx);
                out[0] = (char)c; out[1] = ':'; out[2] = ' '; out[3] = '\0';
                g_api->k_strcat(out, b); g_api->k_strcat(out, "  (0x"); g_api->k_strcat(out, hx); g_api->k_strcat(out, ")");
                g_api->gfx_draw_text_bold(cx + 30, cy + 120 + i * 28, out, C_ACCENT);
            }
            break;
        }
        case 27: { /* Case Converter */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Texto:");
            draw_card(cx + 16, cy + 84, cw - 32, 286, "Formatos de Texto");
            const char *s = g_f[0];
            char up[64], lo[64], sn[64], cm[64];
            int i = 0, si = 0, ci = 0; bool cap = false;
            for (; s[i] && i < 55; i++) {
                char c = s[i];
                up[i] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
                lo[i] = (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
                sn[si++] = (c == ' ' || c == '-') ? '_' : lo[i];
                if (c == ' ' || c == '_' || c == '-') cap = true;
                else { cm[ci++] = (cap && c >= 'a' && c <= 'z') ? (char)(c - 32) : lo[i]; cap = false; }
            }
            up[i]=lo[i]=sn[si]=cm[ci]='\0';
            g_api->gfx_draw_text_bold(cx + 30, cy + 126, "UPPER:", C_MUTED); g_api->gfx_draw_text(cx + 120, cy + 126, up, C_YELLOW);
            g_api->gfx_draw_text_bold(cx + 30, cy + 166, "lower:", C_MUTED); g_api->gfx_draw_text(cx + 120, cy + 166, lo, C_GREEN);
            g_api->gfx_draw_text_bold(cx + 30, cy + 206, "snake:", C_MUTED); g_api->gfx_draw_text(cx + 120, cy + 206, sn, C_ACCENT);
            g_api->gfx_draw_text_bold(cx + 30, cy + 246, "camel:", C_MUTED); g_api->gfx_draw_text(cx + 120, cy + 246, cm, C_PURPLE);
            break;
        }
        case 28: { /* Analisador Texto */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Texto:");
            int chars=0, words=0, vowels=0, digits=0; bool inw=false;
            for (const char *p = g_f[0]; *p; p++) {
                chars++;
                char c = g_api->k_tolower(*p);
                if (c=='a'||c=='e'||c=='i'||c=='o'||c=='u') vowels++;
                if (c>='0'&&c<='9') digits++;
                if (c==' '||c=='\t') inw=false; else if (!inw) { inw=true; words++; }
            }
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Estatisticas & Histograma");
            g_api->k_itoa(chars, nb); g_api->k_strcpy(out, "Chars: "); g_api->k_strcat(out, nb);
            g_api->k_itoa(words, nb); g_api->k_strcat(out, "  |  Palavras: "); g_api->k_strcat(out, nb);
            g_api->k_itoa(vowels, nb); g_api->k_strcat(out, "  |  Vogais: "); g_api->k_strcat(out, nb);
            g_api->k_itoa(digits, nb); g_api->k_strcat(out, "  |  Digitos: "); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 128, out, C_YELLOW);
            g_api->gfx_fill_rect(cx + 30, cy + 180, vowels * 14, 24, C_GREEN);
            g_api->gfx_draw_text(cx + 30, cy + 210, "Verde = Vogais", C_MUTED);
            break;
        }
        case 29: { /* Diff Comparador */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Texto A:");
            draw_field(1, cx + 16, cy + 74, cw - 32, "Texto B:");
            const char *a = g_f[0], *b = g_f[1];
            draw_card(cx + 16, cy + 112, cw - 32, 250, "Comparacao Caractere a Caractere");
            int first = -1, diffs = 0;
            for (int i = 0; (a[i] || b[i]) && i < 48; i++) {
                if (a[i] != b[i]) { if (first < 0) first = i; diffs++; }
                uint32_t col = (a[i] != b[i]) ? C_RED : C_GREEN;
                char s1[2] = { a[i] ? a[i] : '_', 0 }, s2[2] = { b[i] ? b[i] : '_', 0 };
                g_api->gfx_draw_text_bold(cx + 30 + (i % 32) * 17, cy + 160 + (i / 32) * 56, s1, col);
                g_api->gfx_draw_text_bold(cx + 30 + (i % 32) * 17, cy + 180 + (i / 32) * 56, s2, col);
                if (!a[i] && !b[i]) break;
            }
            g_api->k_itoa(diffs, nb); g_api->k_strcpy(out, diffs ? "Diferencas encontradas: " : "Textos IDENTICOS!");
            if (diffs) g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 320, out, diffs ? C_ORANGE : C_GREEN);
            break;
        }
        case 30: { /* Calc IPv4 / CIDR */
            draw_field(0, cx + 16, cy + 44, 340, "IPv4:");
            draw_field(1, cx + 368, cy + 44, 230, "CIDR (/0..32):");
            uint8_t ip[4]; cat1_parse_ipv4(g_f[0], ip);
            int cidr = g_api->k_atoi(g_f[1]); if (cidr < 0) cidr = 0; if (cidr > 32) cidr = 32;
            uint32_t ipv = ((uint32_t)ip[0]<<24)|((uint32_t)ip[1]<<16)|((uint32_t)ip[2]<<8)|ip[3];
            uint32_t mask = cidr ? (0xFFFFFFFFU << (32 - cidr)) : 0U;
            uint32_t net = ipv & mask, bc = net | (~mask);
            uint8_t ma[4]={(uint8_t)(mask>>24),(uint8_t)(mask>>16),(uint8_t)(mask>>8),(uint8_t)mask};
            uint8_t na[4]={(uint8_t)(net>>24),(uint8_t)(net>>16),(uint8_t)(net>>8),(uint8_t)net};
            uint8_t ba[4]={(uint8_t)(bc>>24),(uint8_t)(bc>>16),(uint8_t)(bc>>8),(uint8_t)bc};
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Sub-rede IPv4");
            cat1_fmt_ip(ma, hx); g_api->k_strcpy(out, "Mascara   : "); g_api->k_strcat(out, hx); g_api->gfx_draw_text_bold(cx + 30, cy + 126, out, C_TEXT);
            cat1_fmt_ip(na, hx); g_api->k_strcpy(out, "Rede      : "); g_api->k_strcat(out, hx); g_api->gfx_draw_text_bold(cx + 30, cy + 160, out, C_GREEN);
            cat1_fmt_ip(ba, hx); g_api->k_strcpy(out, "Broadcast : "); g_api->k_strcat(out, hx); g_api->gfx_draw_text_bold(cx + 30, cy + 194, out, C_YELLOW);
            uint32_t hosts = (cidr >= 31) ? 0 : ((1U << (32 - cidr)) - 2U);
            g_api->k_utoa(hosts, nb, 10); g_api->k_strcpy(out, "Hosts uteis: "); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 234, out, C_ACCENT);
            break;
        }
        case 31: { /* Bitwise 16-bit */
            static const char *const OPS[6] = { "AND", "OR", "XOR", "NOT A", "SHL A", "SHR A" };
            for (int i = 0; i < 6; i++)
                draw_btn(cx + 16 + i * 100, cy + 44, 92, 24, OPS[i], g_opt_c == i ? C_ACCENT : C_PANEL, g_opt_c == i ? C_BLACK : C_WHITE);
            uint16_t a = (uint16_t)g_opt_a, b = (uint16_t)g_opt_b, res = 0;
            if (g_opt_c == 0) res = a & b; else if (g_opt_c == 1) res = a | b;
            else if (g_opt_c == 2) res = a ^ b; else if (g_opt_c == 3) res = (uint16_t)(~a);
            else if (g_opt_c == 4) res = (uint16_t)(a << 1); else res = (uint16_t)(a >> 1);
            draw_card(cx + 16, cy + 82, cw - 32, 286, "Clique nos bits de A e B para alternar 0/1");
            for (int row = 0; row < 3; row++) {
                uint16_t val = (row == 0) ? a : ((row == 1) ? b : res);
                int ry = cy + 124 + row * 68;
                g_api->gfx_draw_text_bold(cx + 28, ry + 8, row == 0 ? "A:" : (row == 1 ? "B:" : "R:"), C_YELLOW);
                for (int bit = 15; bit >= 0; bit--) {
                    int bx = cx + 60 + (15 - bit) * 33;
                    bool on = (val >> bit) & 1;
                    g_api->gfx_fill_rect(bx, ry, 28, 32, on ? (row == 2 ? C_GREEN : C_ACCENT) : C_BLACK);
                    g_api->gfx_rect(bx, ry, 28, 32, C_BORDER);
                    g_api->gfx_draw_text_bold(bx + 10, ry + 8, on ? "1" : "0", on ? C_BLACK : C_MUTED);
                }
            }
            g_api->k_utoa(res, nb, 16); g_api->k_strcpy(out, "Resultado HEX: 0x"); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 334, out, C_GREEN);
            break;
        }
        case 32: { /* Validador CPF */
            draw_field(0, cx + 16, cy + 44, 380, "CPF (11 dig):");
            draw_btn(cx + 410, cy + 44, 190, 24, "Gerar CPF Valido", C_GREEN, C_BLACK);
            uint8_t d[11]; int n = 0;
            for (const char *p = g_f[0]; *p && n < 11; p++) if (*p >= '0' && *p <= '9') d[n++] = (uint8_t)(*p - '0');
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Validacao Modulo-11 Receita Federal");
            if (n != 11) {
                g_api->gfx_draw_text(cx + 30, cy + 140, "Informe exatamente 11 digitos numericos.", C_MUTED);
            } else {
                int s1 = 0, s2 = 0, same = 1;
                for (int i = 0; i < 9; i++) { s1 += d[i]*(10-i); s2 += d[i]*(11-i); }
                for (int i = 1; i < 11; i++) if (d[i] != d[0]) same = 0;
                int v1 = (s1 * 10) % 11; if (v1 == 10) v1 = 0;
                s2 += v1 * 2;
                int v2 = (s2 * 10) % 11; if (v2 == 10) v2 = 0;
                bool ok = !same && d[9] == v1 && d[10] == v2;
                g_api->gfx_draw_text_bold(cx + 30, cy + 140, ok ? "CPF VALIDO!" : "CPF INVALIDO!", ok ? C_GREEN : C_RED);
            }
            break;
        }
        case 33: { /* Validador Luhn */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Numero Cartao:");
            int dig[20], n = 0, sum = 0;
            for (const char *p = g_f[0]; *p && n < 20; p++) if (*p >= '0' && *p <= '9') dig[n++] = *p - '0';
            for (int i = n - 1, dbl = 0; i >= 0; i--, dbl ^= 1) {
                int x = dig[i];
                if (dbl) { x *= 2; if (x > 9) x -= 9; }
                sum += x;
            }
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Checksum Luhn Mod-10");
            bool ok = (n >= 12 && (sum % 10) == 0);
            g_api->gfx_draw_text_bold(cx + 30, cy + 140, ok ? "Checksum Luhn: VALIDO (Mod-10 = 0)" : "Checksum Luhn: INVALIDO", ok ? C_GREEN : C_RED);
            break;
        }
        case 34: { /* Entropia */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Texto:");
            int freq[256]; for (int i = 0; i < 256; i++) freq[i] = 0;
            int n = 0, uniq = 0;
            for (const char *p = g_f[0]; *p; p++) { if (!freq[(uint8_t)*p]) uniq++; freq[(uint8_t)*p]++; n++; }
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Diversidade & Entropia de Bytes");
            g_api->k_itoa(n, nb); g_api->k_strcpy(out, "Total bytes: "); g_api->k_strcat(out, nb);
            g_api->k_itoa(uniq, nb); g_api->k_strcat(out, "  |  Simbolos unicos: "); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 132, out, C_ACCENT);
            break;
        }
        case 35: { /* Compressor RLE */
            draw_field(0, cx + 16, cy + 44, cw - 200, "Entrada:");
            draw_btn(cx + cw - 170, cy + 44, 154, 22, g_opt_a ? "Descomprimir" : "Comprimir", C_ACCENT, C_BLACK);
            const char *s = g_f[0]; int oi = 0;
            if (!g_opt_a) {
                for (int i = 0; s[i] && oi < 70;) {
                    char c = s[i]; int cnt = 0;
                    while (s[i] == c) { cnt++; i++; }
                    g_api->k_itoa(cnt, nb);
                    for (int k = 0; nb[k] && oi < 70; k++) out[oi++] = nb[k];
                    if (oi < 70) out[oi++] = c;
                }
            } else {
                for (int i = 0; s[i] && oi < 70;) {
                    int cnt = 0;
                    while (s[i] >= '0' && s[i] <= '9') { cnt = cnt * 10 + (s[i] - '0'); i++; }
                    if (!cnt) cnt = 1;
                    if (s[i]) { while (cnt-- > 0 && oi < 70) out[oi++] = s[i]; i++; }
                }
            }
            out[oi] = '\0';
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Run-Length Encoding");
            g_api->gfx_draw_text_bold(cx + 30, cy + 140, out, C_GREEN);
            break;
        }
        case 36: { /* Atbash & Rail */
            draw_field(0, cx + 16, cy + 44, cw - 200, "Texto:");
            draw_btn(cx + cw - 170, cy + 44, 154, 22, g_opt_a ? "Rail Fence 3" : "Cifra Atbash", C_ACCENT, C_BLACK);
            const char *s = g_f[0]; int oi = 0, len = (int)g_api->k_strlen(s);
            if (!g_opt_a) {
                for (int i = 0; i < len && oi < 70; i++) {
                    char c = s[i];
                    if (c >= 'A' && c <= 'Z') out[oi++] = (char)('Z' - (c - 'A'));
                    else if (c >= 'a' && c <= 'z') out[oi++] = (char)('z' - (c - 'a'));
                    else out[oi++] = c;
                }
            } else {
                for (int r = 0; r < 3; r++) {
                    for (int i = 0; i < len && oi < 70; i++) {
                        int m = i % 4;
                        int rail = (m == 3) ? 1 : m;
                        if (rail == r) out[oi++] = s[i];
                    }
                }
            }
            out[oi] = '\0';
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Cifra Classica");
            g_api->gfx_draw_text_bold(cx + 30, cy + 140, out, C_YELLOW);
            break;
        }
        case 37: { /* Slug & FNV-1a */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Titulo:");
            char slug[64]; int si = 0; bool dash = false;
            uint32_t fnv = 2166136261U, djb = 5381U;
            for (const char *p = g_f[0]; *p; p++) {
                fnv = (fnv ^ (uint8_t)*p) * 16777619U;
                djb = ((djb << 5) + djb) + (uint8_t)*p;
                char c = g_api->k_tolower(*p);
                if (si < 58) {
                    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { slug[si++] = c; dash = false; }
                    else if (!dash && si > 0) { slug[si++] = '-'; dash = true; }
                }
            }
            if (si > 0 && slug[si - 1] == '-') si--;
            slug[si] = '\0';
            draw_card(cx + 16, cy + 84, cw - 32, 276, "URL Slug & Hashes");
            g_api->gfx_draw_text_bold(cx + 30, cy + 130, slug, C_GREEN);
            g_api->k_utoa(fnv, nb, 16); g_api->k_strcpy(out, "FNV-1a 32b: 0x"); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 178, out, C_YELLOW);
            g_api->k_utoa(djb, nb, 16); g_api->k_strcpy(out, "DJB2   32b: 0x"); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 214, out, C_ACCENT);
            break;
        }
        case 38: { /* Unix Timestamp */
            draw_field(0, cx + 16, cy + 44, 380, "Epoch sec:");
            draw_btn(cx + 410, cy + 44, 190, 24, "Sincronizar RTC Agora", C_GREEN, C_BLACK);
            uint32_t ts = (uint32_t)g_api->k_atoi(g_f[0]);
            uint32_t sec = ts % 60U, min = (ts / 60U) % 60U, hr = (ts / 3600U) % 24U;
            uint32_t days = ts / 86400U;
            uint32_t y = 1970U;
            while (1) {
                uint32_t diy = ((y % 4U == 0U && y % 100U != 0U) || y % 400U == 0U) ? 366U : 365U;
                if (days < diy) break;
                days -= diy; y++;
            }
            static const uint8_t MD[12] = {31,28,31,30,31,30,31,31,30,31,30,31};
            uint32_t m = 0;
            while (m < 12) {
                uint32_t dim = MD[m];
                if (m == 1 && ((y % 4U == 0U && y % 100U != 0U) || y % 400U == 0U)) dim = 29;
                if (days < dim) break;
                days -= dim; m++;
            }
            draw_card(cx + 16, cy + 84, cw - 32, 276, "Data UTC Decodificada");
            out[0] = '\0';
            g_api->k_itoa((int32_t)(days + 1), nb); g_api->k_strcat(out, nb); g_api->k_strcat(out, "/");
            g_api->k_itoa((int32_t)(m + 1), nb); g_api->k_strcat(out, nb); g_api->k_strcat(out, "/");
            g_api->k_itoa((int32_t)y, nb); g_api->k_strcat(out, nb); g_api->k_strcat(out, "  ");
            g_api->k_itoa((int32_t)hr, nb); g_api->k_strcat(out, nb); g_api->k_strcat(out, ":");
            if (min < 10) g_api->k_strcat(out, "0");
            g_api->k_itoa((int32_t)min, nb); g_api->k_strcat(out, nb); g_api->k_strcat(out, ":");
            if (sec < 10) g_api->k_strcat(out, "0");
            g_api->k_itoa((int32_t)sec, nb); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_scale(cx + 30, cy + 148, out, C_YELLOW, 2);
            break;
        }
        case 39: { /* IEEE 754 */
            draw_field(0, cx + 16, cy + 44, cw - 32, "Valor decimal:");
            int32_t fx = parse_fixed2(g_f[0]); /* x100 */
            uint32_t sign = (fx < 0) ? 1U : 0U;
            uint32_t mag = (uint32_t)iabs32(fx); /* in units of 1/100 */
            uint32_t bits = 0;
            if (mag > 0) {
                /* Convert (mag / 100) to IEEE-754 float32 via pure integer shift */
                uint64_t val = ((uint64_t)mag << 32);
                val = u64_div32(val, 100U); /* Q32.32 fixed-point */
                int msb = 63;
                while (msb > 0 && !((val >> msb) & 1ULL)) msb--;
                int exp = (msb - 32) + 127;
                uint32_t mant = (msb >= 23) ? (uint32_t)((val >> (msb - 23)) & 0x7FFFFFU)
                                            : (uint32_t)((val << (23 - msb)) & 0x7FFFFFU);
                bits = (sign << 31) | ((uint32_t)(exp & 0xFF) << 23) | mant;
            } else bits = sign << 31;
            draw_card(cx + 16, cy + 84, cw - 32, 276, "IEEE-754 Single Precision (32-bit)");
            g_api->k_utoa(bits, nb, 16); g_api->k_strcpy(out, "Hex: 0x"); g_api->k_strcat(out, nb);
            g_api->gfx_draw_text_bold(cx + 30, cy + 126, out, C_YELLOW);
            for (int b = 31; b >= 0; b--) {
                int bx = cx + 22 + (31 - b) * 18;
                uint32_t col = (b == 31) ? C_RED : ((b >= 23) ? C_GREEN : C_ACCENT);
                g_api->gfx_fill_rect(bx, cy + 170, 16, 26, ((bits >> b) & 1U) ? col : C_BLACK);
                g_api->gfx_rect(bx, cy + 170, 16, 26, col);
                char ch1[2] = { (char)('0' + ((bits >> b) & 1U)), 0 };
                g_api->gfx_draw_text(bx + 4, cy + 175, ch1, ((bits >> b) & 1U) ? C_BLACK : col);
            }
            g_api->gfx_draw_text(cx + 22, cy + 216, "Vermelho=Sinal(1b) | Verde=Expoente(8b) | Azul=Mantissa(23b)", C_MUTED);
            break;
        }
    }
}

static bool cat1_mouse(int id, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)ch;
    if (!ms->left_pressed) return false;
    if (id == 20) {
        if (hit(ms, cx + cw - 170, cy + 44, 154, 22)) { g_opt_a ^= 1; return true; }
        return hit_field(ms, 0, cx + 16, cy + 44, cw - 200, "Texto:") || hit_field(ms, 1, cx + 16, cy + 74, 300, "Chave:");
    }
    if (id == 21) return hit_field(ms, 0, cx + 16, cy + 44, 360, "Texto:") || hit_field(ms, 1, cx + 388, cy + 44, 220, "Chave:");
    if (id == 22) {
        if (hit(ms, cx + cw - 160, cy + 44, 144, 22)) { sfx(780, 70); return true; }
        return hit_field(ms, 0, cx + 16, cy + 44, cw - 190, "Texto:");
    }
    if (id == 23 || id == 35 || id == 36) {
        if (hit(ms, cx + cw - 170, cy + 44, 154, 22)) { g_opt_a ^= 1; return true; }
        return hit_field(ms, 0, cx + 16, cy + 44, cw - 200, id == 23 ? "Texto/URL:" : (id == 35 ? "Entrada:" : "Texto:"));
    }
    if (id == 24) {
        if (hit(ms, cx + 16, cy + 44, 150, 26)) { cat1_gen_pwd(); sfx(660, 15); return true; }
        if (hit(ms, cx + 178, cy + 44, 110, 26)) { if (g_opt_a > 8) g_opt_a -= 2; cat1_gen_pwd(); return true; }
        if (hit(ms, cx + 296, cy + 44, 110, 26)) { if (g_opt_a < 24) g_opt_a += 2; cat1_gen_pwd(); return true; }
        if (hit(ms, cx + 418, cy + 44, 160, 26)) { g_opt_b ^= 1; cat1_gen_pwd(); return true; }
        return false;
    }
    if (id == 29) return hit_field(ms, 0, cx + 16, cy + 44, cw - 32, "Texto A:") || hit_field(ms, 1, cx + 16, cy + 74, cw - 32, "Texto B:");
    if (id == 30) return hit_field(ms, 0, cx + 16, cy + 44, 340, "IPv4:") || hit_field(ms, 1, cx + 368, cy + 44, 230, "CIDR (/0..32):");
    if (id == 31) {
        for (int i = 0; i < 6; i++) if (hit(ms, cx + 16 + i * 100, cy + 44, 92, 24)) { g_opt_c = i; sfx(580, 14); return true; }
        for (int row = 0; row < 2; row++) {
            int ry = cy + 124 + row * 68;
            for (int bit = 15; bit >= 0; bit--) {
                int bx = cx + 60 + (15 - bit) * 33;
                if (hit(ms, bx, ry, 28, 32)) {
                    if (row == 0) g_opt_a ^= (1 << bit); else g_opt_b ^= (1 << bit);
                    sfx(740, 10); return true;
                }
            }
        }
        return false;
    }
    if (id == 32) {
        if (hit(ms, cx + 410, cy + 44, 190, 24)) { cat1_gen_cpf(); sfx(720, 18); return true; }
        return hit_field(ms, 0, cx + 16, cy + 44, 380, "CPF (11 dig):");
    }
    if (id == 38) {
        if (hit(ms, cx + 410, cy + 44, 190, 24)) {
            rtc_time_t rt; g_api->rtc_read(&rt);
            uint32_t y = rt.year ? rt.year : 2026U;
            uint32_t days = (y - 1970U) * 365U + (y - 1969U) / 4U + (uint32_t)(rt.month > 0 ? (rt.month - 1) * 30 : 0) + (uint32_t)(rt.day > 0 ? rt.day - 1 : 0);
            uint32_t epoch = days * 86400U + (uint32_t)rt.hour * 3600U + (uint32_t)rt.min * 60U + (uint32_t)rt.sec;
            char nb[16]; g_api->k_utoa(epoch, nb, 10); app_set_field(0, nb); sfx(800, 15);
            return true;
        }
        return hit_field(ms, 0, cx + 16, cy + 44, 380, "Epoch sec:");
    }
    if (g_f_count == 1) { g_f_focus = 0; return true; }
    return false;
}

static bool cat1_key(int id, uint8_t k) {
    if (id == 22 && (k == '\n' || k == '\r')) { sfx(780, 70); return true; }
    if (g_f_count > 0) { field_handle_key(k, (id == 32 || id == 33 || id == 38 || id == 39)); return true; }
    return false;
}

#endif
