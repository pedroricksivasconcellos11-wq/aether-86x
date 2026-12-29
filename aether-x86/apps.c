/*
 * Aether-x86 OS v2.0 - Built-in Apps, Games, Tools & Benchmarks Implementation
 * 100% Original. Zero external libraries.
 */
#include "apps.h"
#include "vga.h"
#include "keyboard.h"
#include "timer.h"
#include "power.h"
#include "cpu.h"
#include "pci.h"
#include "net.h"
#include "ramfs.h"
#include "editor.h"
#include "shell.h"
#include "string.h"
#include "io.h"

/* Simple deterministic PRNG */
static uint32_t g_rng = 0x12345678U;
static uint32_t k_rand(void) {
    g_rng ^= timer_get_ticks();
    g_rng = g_rng * 1664525U + 1013904223U;
    return g_rng;
}

/* -------------------------------------------------------------------------- */
/* Calculator (Recursive Descent Parser)                                      */
/* -------------------------------------------------------------------------- */
static const char *g_cp = NULL;
static bool g_calc_err = false;

static int32_t parse_expr(void);

static int32_t parse_factor(void) {
    while (k_isspace(*g_cp)) g_cp++;
    int32_t sign = 1;
    if (*g_cp == '-') { sign = -1; g_cp++; }
    else if (*g_cp == '+') { g_cp++; }
    while (k_isspace(*g_cp)) g_cp++;

    if (*g_cp == '(') {
        g_cp++;
        int32_t v = parse_expr();
        while (k_isspace(*g_cp)) g_cp++;
        if (*g_cp == ')') g_cp++;
        else g_calc_err = true;
        return sign * v;
    }
    if (g_cp[0] == '0' && (g_cp[1] == 'x' || g_cp[1] == 'X')) {
        g_cp += 2;
        uint32_t v = 0;
        while (1) {
            char c = *g_cp;
            if (c >= '0' && c <= '9') v = (v << 4) | (uint32_t)(c - '0');
            else if (c >= 'a' && c <= 'f') v = (v << 4) | (uint32_t)(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v = (v << 4) | (uint32_t)(c - 'A' + 10);
            else break;
            g_cp++;
        }
        return sign * (int32_t)v;
    }
    if (!k_isdigit(*g_cp)) {
        g_calc_err = true;
        return 0;
    }
    int32_t v = 0;
    while (k_isdigit(*g_cp)) {
        v = v * 10 + (*g_cp - '0');
        g_cp++;
    }
    return sign * v;
}

static int32_t parse_term(void) {
    int32_t v = parse_factor();
    while (1) {
        while (k_isspace(*g_cp)) g_cp++;
        char op = *g_cp;
        if (op != '*' && op != '/' && op != '%') break;
        g_cp++;
        int32_t r = parse_factor();
        if (op == '*') v *= r;
        else if (r == 0) { g_calc_err = true; return 0; }
        else if (op == '/') v /= r;
        else v %= r;
    }
    return v;
}

static int32_t parse_expr(void) {
    int32_t v = parse_term();
    while (1) {
        while (k_isspace(*g_cp)) g_cp++;
        char op = *g_cp;
        if (op != '+' && op != '-') break;
        g_cp++;
        int32_t r = parse_term();
        v = (op == '+') ? (v + r) : (v - r);
    }
    return v;
}

void app_calc(const char *expr) {
    if (!expr || !expr[0]) {
        vga_puts_color("Uso: calc <expressao>  (ex: calc (12+8)*5)\n", vga_get_theme()->warn);
        return;
    }
    g_cp = expr;
    g_calc_err = false;
    int32_t res = parse_expr();
    while (k_isspace(*g_cp)) g_cp++;
    if (g_calc_err || *g_cp != '\0') {
        vga_puts_color("Expressao invalida.\n", vga_get_theme()->err);
        return;
    }
    vga_puts("= ");
    vga_print_signed(res);
    vga_puts("   (0x");
    vga_print_hex((uint32_t)res, 8);
    vga_puts(")\n");
}

/* -------------------------------------------------------------------------- */
/* Matrix Digital Rain Screensaver                                            */
/* -------------------------------------------------------------------------- */
void app_matrix(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);
    uint16_t blank = ((uint16_t)vga_attr(VGA_BLACK, VGA_BLACK) << 8) | ' ';
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) VGA_MEM[i] = blank;

    int drops[VGA_WIDTH];
    int speed[VGA_WIDTH];
    for (int c = 0; c < VGA_WIDTH; c++) {
        drops[c] = -(int)(k_rand() % 25);
        speed[c] = 1 + (int)(k_rand() % 2);
    }

    uint32_t frame = 0;
    while (!kbd_has_key()) {
        for (int c = 0; c < VGA_WIDTH; c++) {
            if ((frame % (uint32_t)speed[c]) != 0) continue;
            int y = drops[c];
            if (y >= 0 && y < VGA_HEIGHT) {
                char ch = (char)(33 + (k_rand() % 93));
                vga_put_cell(y, c, ch, vga_attr(VGA_WHITE, VGA_BLACK));
            }
            if (y - 1 >= 0 && y - 1 < VGA_HEIGHT) {
                char ch = (char)(33 + (k_rand() % 93));
                vga_put_cell(y - 1, c, ch, vga_attr(VGA_LIGHT_GREEN, VGA_BLACK));
            }
            if (y - 3 >= 0 && y - 3 < VGA_HEIGHT) {
                vga_put_cell(y - 3, c, (char)(33 + (k_rand() % 93)), vga_attr(VGA_GREEN, VGA_BLACK));
            }
            if (y - 9 >= 0 && y - 9 < VGA_HEIGHT) {
                vga_put_cell(y - 9, c, ' ', vga_attr(VGA_BLACK, VGA_BLACK));
            }
            drops[c]++;
            if (drops[c] - 10 > VGA_HEIGHT) {
                drops[c] = -(int)(k_rand() % 18);
                speed[c] = 1 + (int)(k_rand() % 2);
            }
        }
        frame++;
        timer_sleep_ms(50);
    }
    (void)kbd_getc_nonblock();
    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Snake Game (VGA Color)                                                     */
/* -------------------------------------------------------------------------- */
static int g_snake_hi = 0;

void app_snake(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);

    int x[160], y[160];
    int len = 4;
    int dx = 1, dy = 0;
    int score = 0;
    const int min_x = 10, max_x = 69, min_y = 3, max_y = 22;

    for (int i = 0; i < len; i++) { x[i] = 40 - i; y[i] = 12; }
    int fx = min_x + 1 + (int)(k_rand() % (uint32_t)(max_x - min_x - 2));
    int fy = min_y + 1 + (int)(k_rand() % (uint32_t)(max_y - min_y - 2));

    bool alive = true;
    while (alive) {
        uint8_t k = kbd_getc_nonblock();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if ((k == KEY_UP || k == 'w' || k == 'W') && dy == 0)    { dx = 0; dy = -1; }
        if ((k == KEY_DOWN || k == 's' || k == 'S') && dy == 0)  { dx = 0; dy = 1; }
        if ((k == KEY_LEFT || k == 'a' || k == 'A') && dx == 0)  { dx = -1; dy = 0; }
        if ((k == KEY_RIGHT || k == 'd' || k == 'D') && dx == 0) { dx = 1; dy = 0; }

        /* Move body */
        int tail_x = x[len - 1], tail_y = y[len - 1];
        for (int i = len - 1; i > 0; i--) { x[i] = x[i - 1]; y[i] = y[i - 1]; }
        x[0] += dx; y[0] += dy;

        if (x[0] <= min_x || x[0] >= max_x || y[0] <= min_y || y[0] >= max_y) alive = false;
        for (int i = 1; i < len; i++) {
            if (x[0] == x[i] && y[0] == y[i]) alive = false;
        }
        if (x[0] == fx && y[0] == fy) {
            score += 10;
            if (score > g_snake_hi) g_snake_hi = score;
            if (len < 155) { x[len] = tail_x; y[len] = tail_y; len++; }
            speaker_beep(880, 25);
            fx = min_x + 1 + (int)(k_rand() % (uint32_t)(max_x - min_x - 2));
            fy = min_y + 1 + (int)(k_rand() % (uint32_t)(max_y - min_y - 2));
        }

        /* Draw */
        for (int r = 0; r < VGA_HEIGHT; r++) {
            for (int c = 0; c < VGA_WIDTH; c++) {
                vga_put_cell(r, c, ' ', vga_attr(VGA_WHITE, VGA_BLACK));
            }
        }
        for (int c = min_x; c <= max_x; c++) {
            vga_put_cell(min_y, c, '#', vga_attr(VGA_LIGHT_CYAN, VGA_BLACK));
            vga_put_cell(max_y, c, '#', vga_attr(VGA_LIGHT_CYAN, VGA_BLACK));
        }
        for (int r = min_y; r <= max_y; r++) {
            vga_put_cell(r, min_x, '#', vga_attr(VGA_LIGHT_CYAN, VGA_BLACK));
            vga_put_cell(r, max_x, '#', vga_attr(VGA_LIGHT_CYAN, VGA_BLACK));
        }
        vga_put_cell(fy, fx, '*', vga_attr(VGA_LIGHT_RED, VGA_BLACK));
        for (int i = 0; i < len; i++) {
            vga_put_cell(y[i], x[i], i == 0 ? '@' : 'o',
                         vga_attr(i == 0 ? VGA_YELLOW : VGA_LIGHT_GREEN, VGA_BLACK));
        }

        vga_set_cursor(1, 10);
        vga_set_color(VGA_WHITE, VGA_BLACK);
        vga_puts("AETHER SNAKE  |  Pontos: "); vga_print_dec((uint32_t)score);
        vga_puts("  |  Recorde: "); vga_print_dec((uint32_t)g_snake_hi);
        vga_puts("  |  Q/ESC: Sair");

        uint32_t delay = (score < 120) ? (uint32_t)(120 - score / 2) : 60;
        timer_sleep_ms(delay);
    }

    if (!alive) {
        speaker_beep(220, 120);
        vga_set_cursor(12, 28);
        vga_set_color(VGA_WHITE, VGA_RED);
        vga_puts(" GAME OVER! Pressione tecla ");
        kbd_getc();
    }
    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Pong Game vs CPU                                                           */
/* -------------------------------------------------------------------------- */
void app_pong(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);

    int py = 10, cy = 10;
    int bx = 40, by = 12;
    int bdx = 1, bdy = 1;
    int pscore = 0, cscore = 0;

    for (;;) {
        uint8_t k = kbd_getc_nonblock();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if ((k == KEY_UP || k == 'w' || k == 'W') && py > 2) py -= 2;
        if ((k == KEY_DOWN || k == 's' || k == 'S') && py < 19) py += 2;

        /* AI paddle */
        if (by > cy + 2 && cy < 19) cy++;
        else if (by < cy + 1 && cy > 2) cy--;

        bx += bdx;
        by += bdy;
        if (by <= 2 || by >= 23) bdy = -bdy;

        if (bx == 4 && by >= py && by <= py + 3) { bdx = 1; speaker_beep(600, 15); }
        if (bx == 75 && by >= cy && by <= cy + 3) { bdx = -1; speaker_beep(500, 15); }

        if (bx < 1)  { cscore++; bx = 40; by = 12; bdx = 1; }
        if (bx > 78) { pscore++; bx = 40; by = 12; bdx = -1; speaker_beep(900, 40); }

        for (int r = 0; r < VGA_HEIGHT; r++) {
            for (int c = 0; c < VGA_WIDTH; c++) vga_put_cell(r, c, ' ', vga_attr(VGA_WHITE, VGA_BLACK));
        }
        for (int c = 0; c < VGA_WIDTH; c++) vga_put_cell(1, c, '-', vga_attr(VGA_LIGHT_CYAN, VGA_BLACK));
        for (int r = 2; r < 24; r += 2) vga_put_cell(r, 40, ':', vga_attr(VGA_DARK_GREY, VGA_BLACK));
        for (int i = 0; i < 4; i++) {
            vga_put_cell(py + i, 3, '|', vga_attr(VGA_LIGHT_GREEN, VGA_BLACK));
            vga_put_cell(cy + i, 76, '|', vga_attr(VGA_LIGHT_RED, VGA_BLACK));
        }
        vga_put_cell(by, bx, 'O', vga_attr(VGA_YELLOW, VGA_BLACK));

        vga_set_cursor(0, 18);
        vga_set_color(VGA_WHITE, VGA_BLACK);
        vga_puts("AETHER PONG   VOCE: "); vga_print_dec((uint32_t)pscore);
        vga_puts("  x  CPU: "); vga_print_dec((uint32_t)cscore);
        vga_puts("   (W/S ou Setas, Q: sair)");

        timer_sleep_ms(60);
    }

    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Interactive VGA Paint Canvas                                               */
/* -------------------------------------------------------------------------- */
void app_paint(void) {
    vga_set_statusbar_enabled(false);
    vga_clear();
    int r = 12, c = 40;
    uint8_t color = VGA_LIGHT_GREEN;

    for (;;) {
        uint8_t bar = vga_attr(VGA_BLACK, VGA_LIGHT_GREY);
        for (int i = 0; i < VGA_WIDTH; i++) vga_put_cell(0, i, ' ', bar);
        const char *hdr = " Aether Paint | Setas: mover | Espaco: pintar | 1-9: cor | C: limpar | ESC: sair";
        for (int i = 0; hdr[i] && i < VGA_WIDTH; i++) vga_put_cell(0, i, hdr[i], bar);
        vga_put_cell(0, 78, 0xDB, vga_attr(color, VGA_LIGHT_GREY));

        vga_set_cursor(r, c);
        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == KEY_UP && r > 1) r--;
        else if (k == KEY_DOWN && r < 24) r++;
        else if (k == KEY_LEFT && c > 0) c--;
        else if (k == KEY_RIGHT && c < 79) c++;
        else if (k == ' ') vga_put_cell(r, c, (char)0xDB, vga_attr(color, VGA_BLACK));
        else if (k == 'e' || k == 'E') vga_put_cell(r, c, ' ', vga_attr(VGA_WHITE, VGA_BLACK));
        else if (k == 'c' || k == 'C') vga_clear();
        else if (k >= '1' && k <= '9') color = (uint8_t)(k - '0' + 6);
    }

    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* PC Speaker Piano                                                           */
/* -------------------------------------------------------------------------- */
void app_piano(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== PIANO PC SPEAKER (A S D F G H J K) ===\n", t->accent);
    vga_puts("A=Do  S=Re  D=Mi  F=Fa  G=Sol  H=La  J=Si  K=Do+  |  Q/ESC=Sair\n");

    for (;;) {
        uint8_t k = kbd_getc();
        if (k == 'q' || k == 'Q' || k == KEY_ESC) break;
        uint32_t f = 0;
        const char *n = NULL;
        switch (k_tolower((char)k)) {
            case 'a': f = 262; n = "Do "; break;
            case 's': f = 294; n = "Re "; break;
            case 'd': f = 330; n = "Mi "; break;
            case 'f': f = 349; n = "Fa "; break;
            case 'g': f = 392; n = "Sol "; break;
            case 'h': f = 440; n = "La "; break;
            case 'j': f = 494; n = "Si "; break;
            case 'k': f = 523; n = "Do+ "; break;
        }
        if (f > 0) {
            vga_puts_color(n, t->prompt);
            speaker_beep(f, 160);
        }
    }
    vga_putc('\n');
}

/* -------------------------------------------------------------------------- */
/* Benchmark (PIT 100Hz + RDTSC)                                              */
/* -------------------------------------------------------------------------- */
void app_bench(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("Executando benchmark inteiro na CPU real...\n", t->accent);
    uint32_t t0 = timer_get_ms();
    uint64_t c0 = cpu_rdtsc();
    volatile uint32_t acc = 0;
    for (uint32_t i = 0; i < 5000000U; i++) {
        acc += (i ^ (i >> 3)) & 0xFFU;
    }
    uint64_t c1 = cpu_rdtsc();
    uint32_t dt = timer_get_ms() - t0;
    vga_puts_color("Benchmark concluido!\n", t->prompt);
    vga_puts("Iteracoes: 5.000.000 | Tempo: "); vga_print_dec(dt); vga_puts(" ms\n");
    vga_puts("Ciclos RDTSC: "); vga_print_dec((uint32_t)(c1 - c0)); vga_putc('\n');
    (void)acc;
}

/* -------------------------------------------------------------------------- */
/* Memory Hex Viewer                                                          */
/* -------------------------------------------------------------------------- */
void app_memhex(uint32_t addr, uint32_t len) {
    if (len > 256) len = 256;
    const uint8_t *p = (const uint8_t *)(uintptr_t)addr;
    for (uint32_t off = 0; off < len; off += 16) {
        vga_print_hex(addr + off, 8);
        vga_puts(": ");
        for (uint32_t j = 0; j < 16; j++) {
            if (off + j < len) { vga_print_hex(p[off + j], 2); vga_putc(' '); }
            else vga_puts("   ");
        }
        vga_puts(" |");
        for (uint32_t j = 0; j < 16 && off + j < len; j++) {
            char c = (char)p[off + j];
            vga_putc(k_isprint(c) ? c : '.');
        }
        vga_puts("|\n");
    }
}

void app_base_conv(const char *arg) {
    if (!arg || !arg[0]) {
        vga_puts_color("Uso: base <numero_ou_0xHEX>\n", vga_get_theme()->warn);
        return;
    }
    uint32_t v = (arg[0] == '0' && (arg[1] == 'x' || arg[1] == 'X')) ? k_atoh(arg) : (uint32_t)k_atoi(arg);
    char b[36];
    vga_puts("DEC: "); vga_print_dec(v); vga_putc('\n');
    vga_puts("HEX: 0x"); vga_print_hex(v, 8); vga_putc('\n');
    k_utoa(v, b, 2);
    vga_puts("BIN: 0b"); vga_puts(b); vga_putc('\n');
}

/* -------------------------------------------------------------------------- */
/* Shared Box Drawing Helpers for Full-Screen Apps                            */
/* -------------------------------------------------------------------------- */
static void tui_fill(int r0, int c0, int r1, int c1, uint8_t attr) {
    for (int r = r0; r <= r1; r++) {
        for (int c = c0; c <= c1; c++) {
            vga_put_cell(r, c, ' ', attr);
        }
    }
}

static void tui_box(int r0, int c0, int r1, int c1, const char *title, uint8_t border_attr, uint8_t title_attr) {
    vga_put_cell(r0, c0, (char)0xDA, border_attr);
    vga_put_cell(r0, c1, (char)0xBF, border_attr);
    vga_put_cell(r1, c0, (char)0xC0, border_attr);
    vga_put_cell(r1, c1, (char)0xD9, border_attr);
    for (int c = c0 + 1; c < c1; c++) {
        vga_put_cell(r0, c, (char)0xC4, border_attr);
        vga_put_cell(r1, c, (char)0xC4, border_attr);
    }
    for (int r = r0 + 1; r < r1; r++) {
        vga_put_cell(r, c0, (char)0xB3, border_attr);
        vga_put_cell(r, c1, (char)0xB3, border_attr);
    }
    if (title && title[0]) {
        int col = c0 + 2;
        vga_put_cell(r0, col++, ' ', title_attr);
        for (int i = 0; title[i] && col < c1 - 2; i++) {
            vga_put_cell(r0, col++, title[i], title_attr);
        }
        vga_put_cell(r0, col, ' ', title_attr);
    }
}

static void tui_text(int row, int col, const char *s, uint8_t attr, int max_cols) {
    if (!s) return;
    for (int i = 0; s[i] && i < max_cols && (col + i) < VGA_WIDTH; i++) {
        vga_put_cell(row, col + i, s[i], attr);
    }
}

static bool tui_prompt_line(const char *label, char *out, int max_len) {
    uint8_t bg = vga_attr(VGA_WHITE, VGA_BLUE);
    uint8_t inp = vga_attr(VGA_YELLOW, VGA_BLACK);
    tui_fill(10, 14, 14, 65, bg);
    tui_box(10, 14, 14, 65, label, vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_WHITE, VGA_BLUE));
    tui_fill(12, 16, 12, 63, inp);

    int len = 0;
    out[0] = '\0';
    vga_enable_cursor(true);
    for (;;) {
        tui_fill(12, 16, 12, 63, inp);
        tui_text(12, 16, out, inp, 46);
        vga_set_cursor(12, 16 + (len < 46 ? len : 46));
        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == KEY_CTRL_C) {
            vga_enable_cursor(false);
            return false;
        }
        if (k == '\n') {
            vga_enable_cursor(false);
            return len > 0;
        }
        if (k == '\b' && len > 0) {
            out[--len] = '\0';
        } else if (k_isprint((char)k) && len < max_len - 1) {
            out[len++] = (char)k;
            out[len] = '\0';
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Interactive GUI Calculator Window                                          */
/* -------------------------------------------------------------------------- */
void app_calc_gui(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(true);

    char expr[48];
    char hist[5][44];
    int hcount = 0;
    expr[0] = '\0';
    int len = 0;
    char result_line[44] = "= 0";

    for (;;) {
        uint8_t bg = vga_attr(VGA_LIGHT_GREY, VGA_BLACK);
        uint8_t win = vga_attr(VGA_WHITE, VGA_BLUE);
        uint8_t box = vga_attr(VGA_LIGHT_CYAN, VGA_BLUE);
        uint8_t scr = vga_attr(VGA_YELLOW, VGA_BLACK);
        tui_fill(0, 0, 24, 79, bg);
        tui_fill(3, 14, 21, 65, win);
        tui_box(3, 14, 21, 65, "Calculadora Aether C700", box, vga_attr(VGA_YELLOW, VGA_BLUE));

        tui_fill(5, 17, 6, 62, scr);
        tui_text(5, 18, expr[0] ? expr : "(digite expressao, ex: (125*8)/2)", vga_attr(VGA_LIGHT_GREEN, VGA_BLACK), 44);
        tui_text(6, 18, result_line, vga_attr(VGA_YELLOW, VGA_BLACK), 44);

        tui_text(8, 17, "Teclado: [0-9] [+ - * / %] [( )] [Enter: =] [C: Limpa]", win, 48);
        tui_text(9, 17, "         [Backspace: Apaga] [ESC: Voltar]", win, 48);

        tui_text(11, 17, "Historico recente:", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 30);
        for (int i = 0; i < 5; i++) {
            tui_fill(12 + i, 17, 12 + i, 62, vga_attr(VGA_WHITE, VGA_BLACK));
            if (i < hcount) tui_text(12 + i, 18, hist[i], vga_attr(VGA_LIGHT_GREY, VGA_BLACK), 44);
        }

        tui_text(19, 17, "Suporta Hexadecimal (ex: 0xFF+10) e Parenteses.", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 46);
        vga_set_cursor(5, 18 + (len < 43 ? len : 43));

        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == 'c' || k == 'C') {
            expr[0] = '\0';
            len = 0;
            k_strcpy(result_line, "= 0");
        } else if (k == '\b') {
            if (len > 0) expr[--len] = '\0';
        } else if (k == '\n' && len > 0) {
            g_cp = expr;
            g_calc_err = false;
            int32_t res = parse_expr();
            while (k_isspace(*g_cp)) g_cp++;
            if (g_calc_err || *g_cp != '\0') {
                k_strcpy(result_line, "Erro: expressao invalida!");
                speaker_beep(220, 60);
            } else {
                char num[20], hx[16];
                k_itoa(res, num);
                k_utoa((uint32_t)res, hx, 16);
                k_strcpy(result_line, "= ");
                k_strcat(result_line, num);
                k_strcat(result_line, "  (0x");
                k_strcat(result_line, hx);
                k_strcat(result_line, ")");

                if (hcount == 5) {
                    for (int i = 1; i < 5; i++) k_strcpy(hist[i - 1], hist[i]);
                    hcount = 4;
                }
                k_strncpy(hist[hcount], expr, 22);
                k_strcat(hist[hcount], " = ");
                k_strcat(hist[hcount], num);
                hcount++;
                speaker_beep(660, 20);
            }
        } else if (k_isprint((char)k) && len < 42) {
            expr[len++] = (char)k;
            expr[len] = '\0';
        }
    }

    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Calendar, Digital Clock & Stopwatch App                                    */
/* -------------------------------------------------------------------------- */
static bool is_leap_year(int y) {
    return (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}

static int days_in_month(int m, int y) {
    static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m == 2 && is_leap_year(y)) return 29;
    return d[m - 1];
}

/* 0=Sunday .. 6=Saturday (Sakamoto's algorithm) */
static int day_of_week(int y, int m, int d) {
    static const int t[] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y -= 1;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

void app_calendar(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);

    rtc_time_t rt;
    rtc_read(&rt);
    int view_m = rt.month ? rt.month : 1;
    int view_y = rt.year ? rt.year : 2026;

    bool sw_running = false;
    uint32_t sw_accum_ms = 0;
    uint32_t sw_last_ms = 0;
    uint32_t last_draw_ms = 0;

    static const char *mnames[12] = {
        "Janeiro", "Fevereiro", "Marco", "Abril", "Maio", "Junho",
        "Julho", "Agosto", "Setembro", "Outubro", "Novembro", "Dezembro"
    };

    for (;;) {
        uint32_t now = timer_get_ms();
        if (sw_running) {
            sw_accum_ms += (now - sw_last_ms);
            sw_last_ms = now;
        }

        if ((now - last_draw_ms) >= 120) {
            last_draw_ms = now;
            rtc_read(&rt);

            uint8_t bg = vga_attr(VGA_LIGHT_GREY, VGA_BLACK);
            uint8_t box = vga_attr(VGA_LIGHT_CYAN, VGA_BLUE);
            uint8_t win = vga_attr(VGA_WHITE, VGA_BLUE);
            tui_fill(0, 0, 24, 79, bg);

            /* Left Window: Monthly Calendar */
            tui_fill(2, 3, 21, 38, win);
            tui_box(2, 3, 21, 38, "Calendario", box, vga_attr(VGA_YELLOW, VGA_BLUE));

            char hdr[32];
            k_strcpy(hdr, mnames[view_m - 1]);
            k_strcat(hdr, " ");
            char ybuf[12];
            k_itoa(view_y, ybuf);
            k_strcat(hdr, ybuf);
            tui_text(4, 12, hdr, vga_attr(VGA_YELLOW, VGA_BLUE), 22);
            tui_text(6, 6, "Dom Seg Ter Qua Qui Sex Sab", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 30);

            int dow = day_of_week(view_y, view_m, 1);
            int dim = days_in_month(view_m, view_y);
            int row = 8;
            int col_idx = dow;
            for (int day = 1; day <= dim; day++) {
                char db[4];
                db[0] = (day >= 10) ? (char)('0' + day / 10) : ' ';
                db[1] = (char)('0' + day % 10);
                db[2] = '\0';
                bool is_today = (day == rt.day && view_m == rt.month && view_y == rt.year);
                uint8_t dattr = is_today ? vga_attr(VGA_BLACK, VGA_YELLOW) : win;
                tui_text(row, 6 + col_idx * 4, db, dattr, 3);
                col_idx++;
                if (col_idx >= 7) { col_idx = 0; row += 2; }
            }
            tui_text(19, 5, "Setas Esq/Dir: Mes | H: Hoje", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 32);

            /* Right Top: Live Clock */
            tui_fill(2, 41, 10, 76, win);
            tui_box(2, 41, 10, 76, "Relogio BIOS (RTC)", box, vga_attr(VGA_YELLOW, VGA_BLUE));
            char tb[16], db[16];
            rtc_format_time(&rt, tb);
            rtc_format_date(&rt, db);
            tui_text(5, 53, tb, vga_attr(VGA_LIGHT_GREEN, VGA_BLACK), 12);
            tui_text(7, 50, db, win, 16);

            /* Right Bottom: Stopwatch */
            tui_fill(12, 41, 21, 76, win);
            tui_box(12, 41, 21, 76, "Cronometro", box, vga_attr(VGA_YELLOW, VGA_BLUE));
            uint32_t tot_ds = sw_accum_ms / 100U;
            uint32_t min = (tot_ds / 600U);
            uint32_t sec = (tot_ds / 10U) % 60U;
            uint32_t ds  = tot_ds % 10U;
            char sws[24];
            sws[0] = (char)('0' + (min / 10) % 10);
            sws[1] = (char)('0' + (min % 10));
            sws[2] = ':';
            sws[3] = (char)('0' + (sec / 10));
            sws[4] = (char)('0' + (sec % 10));
            sws[5] = '.';
            sws[6] = (char)('0' + ds);
            sws[7] = '\0';
            tui_text(15, 54, sws, vga_attr(VGA_YELLOW, VGA_BLACK), 12);
            tui_text(17, 45, sw_running ? "Estado: RODANDO" : "Estado: PAUSADO", win, 24);
            tui_text(19, 44, "Espaco: Play/Pause | Z: Zerar", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 30);

            tui_text(23, 3, "Pressione ESC ou Q para fechar Agenda.", vga_attr(VGA_WHITE, VGA_BLACK), 50);
        }

        uint8_t k = kbd_getc_nonblock();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == KEY_LEFT) {
            view_m--;
            if (view_m < 1) { view_m = 12; view_y--; }
            last_draw_ms = 0;
        } else if (k == KEY_RIGHT) {
            view_m++;
            if (view_m > 12) { view_m = 1; view_y++; }
            last_draw_ms = 0;
        } else if (k == 'h' || k == 'H') {
            view_m = rt.month ? rt.month : 1;
            view_y = rt.year ? rt.year : 2026;
            last_draw_ms = 0;
        } else if (k == ' ') {
            sw_running = !sw_running;
            sw_last_ms = timer_get_ms();
            last_draw_ms = 0;
        } else if (k == 'z' || k == 'Z') {
            sw_running = false;
            sw_accum_ms = 0;
            last_draw_ms = 0;
        }
        timer_sleep_ms(30);
    }

    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Minesweeper Game (Campo Minado 16x10)                                      */
/* -------------------------------------------------------------------------- */
#define MS_W 16
#define MS_H 10
#define MS_MINES 20

static uint8_t g_ms_mine[MS_H][MS_W];
static uint8_t g_ms_rev[MS_H][MS_W];
static uint8_t g_ms_flag[MS_H][MS_W];

static int ms_count_adj(int r, int c) {
    int cnt = 0;
    for (int dr = -1; dr <= 1; dr++) {
        for (int dc = -1; dc <= 1; dc++) {
            int nr = r + dr, nc = c + dc;
            if (nr >= 0 && nr < MS_H && nc >= 0 && nc < MS_W && g_ms_mine[nr][nc]) cnt++;
        }
    }
    return cnt;
}

static void ms_reveal(int r, int c) {
    if (r < 0 || r >= MS_H || c < 0 || c >= MS_W) return;
    if (g_ms_rev[r][c] || g_ms_flag[r][c]) return;
    g_ms_rev[r][c] = 1;
    if (g_ms_mine[r][c]) return;
    if (ms_count_adj(r, c) == 0) {
        for (int dr = -1; dr <= 1; dr++) {
            for (int dc = -1; dc <= 1; dc++) {
                if (dr || dc) ms_reveal(r + dr, c + dc);
            }
        }
    }
}

void app_minesweeper(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);

reset_ms:
    memset(g_ms_mine, 0, sizeof(g_ms_mine));
    memset(g_ms_rev, 0, sizeof(g_ms_rev));
    memset(g_ms_flag, 0, sizeof(g_ms_flag));

    int placed = 0;
    while (placed < MS_MINES) {
        int r = (int)(k_rand() % MS_H);
        int c = (int)(k_rand() % MS_W);
        if (!g_ms_mine[r][c]) { g_ms_mine[r][c] = 1; placed++; }
    }

    int cur_r = 0, cur_c = 0;
    int state = 0; /* 0=playing, 1=win, -1=boom */

    for (;;) {
        tui_fill(0, 0, 24, 79, vga_attr(VGA_WHITE, VGA_BLACK));
        tui_fill(2, 16, 20, 62, vga_attr(VGA_WHITE, VGA_BLUE));
        tui_box(2, 16, 20, 62, "Campo Minado Aether", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

        int flags = 0, rev_safe = 0;
        for (int r = 0; r < MS_H; r++) {
            for (int c = 0; c < MS_W; c++) {
                if (g_ms_flag[r][c]) flags++;
                if (g_ms_rev[r][c] && !g_ms_mine[r][c]) rev_safe++;
            }
        }
        if (state == 0 && rev_safe == (MS_W * MS_H - MS_MINES)) {
            state = 1;
            speaker_beep(880, 120);
        }

        char info[44], fbuf[8];
        k_itoa(MS_MINES - flags, fbuf);
        k_strcpy(info, "Minas restantes: ");
        k_strcat(info, fbuf);
        tui_text(4, 22, info, vga_attr(VGA_YELLOW, VGA_BLUE), 40);

        for (int r = 0; r < MS_H; r++) {
            for (int c = 0; c < MS_W; c++) {
                char ch = '#';
                uint8_t fg = VGA_WHITE, bg = VGA_BLACK;
                if (g_ms_rev[r][c] || (state == -1 && g_ms_mine[r][c])) {
                    if (g_ms_mine[r][c]) {
                        ch = '*'; fg = VGA_YELLOW; bg = VGA_RED;
                    } else {
                        int n = ms_count_adj(r, c);
                        ch = n ? (char)('0' + n) : '.';
                        fg = (n == 1) ? VGA_LIGHT_CYAN : (n == 2) ? VGA_LIGHT_GREEN : (n >= 3) ? VGA_LIGHT_RED : VGA_DARK_GREY;
                    }
                } else if (g_ms_flag[r][c]) {
                    ch = 'P'; fg = VGA_LIGHT_RED; bg = VGA_BLACK;
                }
                if (r == cur_r && c == cur_c) bg = VGA_GREEN;
                vga_put_cell(6 + r, 23 + c * 2, ch, vga_attr(fg, bg));
                vga_put_cell(6 + r, 24 + c * 2, ' ', vga_attr(fg, bg));
            }
        }

        if (state == 1) tui_text(17, 22, "VITORIA! N=Novo Jogo | ESC=Sair", vga_attr(VGA_LIGHT_GREEN, VGA_BLUE), 38);
        else if (state == -1) tui_text(17, 22, "BOOM! N=Tentar de Novo | ESC=Sair", vga_attr(VGA_LIGHT_RED, VGA_BLUE), 38);
        else tui_text(17, 19, "Setas: Mover | Espaco: Abrir | F: Bandeira", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 42);
        tui_text(18, 22, "N: Reiniciar | Q/ESC: Sair", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 36);

        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == 'n' || k == 'N') goto reset_ms;
        if (k == KEY_UP && cur_r > 0) cur_r--;
        else if (k == KEY_DOWN && cur_r < MS_H - 1) cur_r++;
        else if (k == KEY_LEFT && cur_c > 0) cur_c--;
        else if (k == KEY_RIGHT && cur_c < MS_W - 1) cur_c++;
        else if (state == 0 && (k == ' ' || k == '\n')) {
            if (!g_ms_flag[cur_r][cur_c]) {
                if (g_ms_mine[cur_r][cur_c]) {
                    g_ms_rev[cur_r][cur_c] = 1;
                    state = -1;
                    speaker_beep(180, 180);
                } else {
                    ms_reveal(cur_r, cur_c);
                    speaker_beep(520, 15);
                }
            }
        } else if (state == 0 && (k == 'f' || k == 'F')) {
            if (!g_ms_rev[cur_r][cur_c]) g_ms_flag[cur_r][cur_c] = !g_ms_flag[cur_r][cur_c];
        }
    }

    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Tic-Tac-Toe Game vs CPU (Jogo da Velha)                                    */
/* -------------------------------------------------------------------------- */
static int ttt_winner(const char b[9]) {
    static const int lines[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}
    };
    for (int i = 0; i < 8; i++) {
        char a = b[lines[i][0]];
        if (a != ' ' && a == b[lines[i][1]] && a == b[lines[i][2]]) return (a == 'X') ? 1 : 2;
    }
    for (int i = 0; i < 9; i++) if (b[i] == ' ') return 0;
    return 3; /* Draw */
}

void app_tictactoe(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);

    int px = 0, po = 0;
new_ttt:
    {
        char b[9];
        for (int i = 0; i < 9; i++) b[i] = ' ';
        int cur = 4;
        int w = 0;

        for (;;) {
            tui_fill(0, 0, 24, 79, vga_attr(VGA_WHITE, VGA_BLACK));
            tui_fill(3, 20, 20, 59, vga_attr(VGA_WHITE, VGA_BLUE));
            tui_box(3, 20, 20, 59, "Jogo da Velha vs CPU", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

            char sc[36], sb1[8], sb2[8];
            k_itoa(px, sb1); k_itoa(po, sb2);
            k_strcpy(sc, "Voce (X): "); k_strcat(sc, sb1);
            k_strcat(sc, "   |   CPU (O): "); k_strcat(sc, sb2);
            tui_text(5, 25, sc, vga_attr(VGA_YELLOW, VGA_BLUE), 32);

            for (int r = 0; r < 3; r++) {
                for (int c = 0; c < 3; c++) {
                    int idx = r * 3 + c;
                    int sr = 8 + r * 3, sc2 = 33 + c * 5;
                    uint8_t cattr = (idx == cur)
                        ? vga_attr(VGA_BLACK, VGA_YELLOW)
                        : vga_attr(b[idx] == 'X' ? VGA_LIGHT_GREEN : VGA_LIGHT_RED, VGA_BLACK);
                    vga_put_cell(sr, sc2, '[', cattr);
                    vga_put_cell(sr, sc2 + 1, b[idx] == ' ' ? (char)('1' + idx) : b[idx], cattr);
                    vga_put_cell(sr, sc2 + 2, ']', cattr);
                }
            }

            if (w == 1) tui_text(17, 25, "VOCE VENCEU! N: Novo | ESC: Sair", vga_attr(VGA_LIGHT_GREEN, VGA_BLUE), 34);
            else if (w == 2) tui_text(17, 25, "CPU VENCEU!  N: Novo | ESC: Sair", vga_attr(VGA_LIGHT_RED, VGA_BLUE), 34);
            else if (w == 3) tui_text(17, 25, "EMPATE!      N: Novo | ESC: Sair", vga_attr(VGA_YELLOW, VGA_BLUE), 34);
            else tui_text(17, 23, "Setas/1-9: Jogar | N: Novo | Q: Sair", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 36);

            uint8_t k = kbd_getc();
            if (k == KEY_ESC || k == 'q' || k == 'Q') goto exit_ttt;
            if (k == 'n' || k == 'N') goto new_ttt;
            if (w == 0) {
                int move = -1;
                if (k == KEY_UP && cur >= 3) cur -= 3;
                else if (k == KEY_DOWN && cur <= 5) cur += 3;
                else if (k == KEY_LEFT && (cur % 3) > 0) cur--;
                else if (k == KEY_RIGHT && (cur % 3) < 2) cur++;
                else if (k == ' ' || k == '\n') move = cur;
                else if (k >= '1' && k <= '9') { move = k - '1'; cur = move; }

                if (move >= 0 && b[move] == ' ') {
                    b[move] = 'X';
                    speaker_beep(620, 20);
                    w = ttt_winner(b);
                    if (w == 1) { px++; speaker_beep(880, 90); continue; }
                    if (w != 0) continue;

                    /* Smart CPU move: win, block, center, random */
                    int c_move = -1;
                    for (int i = 0; i < 9 && c_move < 0; i++) {
                        if (b[i] == ' ') { b[i] = 'O'; if (ttt_winner(b) == 2) c_move = i; b[i] = ' '; }
                    }
                    for (int i = 0; i < 9 && c_move < 0; i++) {
                        if (b[i] == ' ') { b[i] = 'X'; if (ttt_winner(b) == 1) c_move = i; b[i] = ' '; }
                    }
                    if (c_move < 0 && b[4] == ' ') c_move = 4;
                    if (c_move < 0) {
                        for (int t = 0; t < 20; t++) {
                            int cand = (int)(k_rand() % 9);
                            if (b[cand] == ' ') { c_move = cand; break; }
                        }
                        for (int i = 0; i < 9 && c_move < 0; i++) if (b[i] == ' ') c_move = i;
                    }
                    if (c_move >= 0) b[c_move] = 'O';
                    w = ttt_winner(b);
                    if (w == 2) { po++; speaker_beep(220, 90); }
                }
            }
        }
    }
exit_ttt:
    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Interactive File Manager App (Arquivos)                                    */
/* -------------------------------------------------------------------------- */
void app_file_manager(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);
    int sel = 0;

    for (;;) {
        int slots[RAMFS_MAX_FILES];
        int count = 0;
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            if (ramfs_get(i) != NULL) slots[count++] = i;
        }
        if (count == 0) sel = 0;
        else if (sel >= count) sel = count - 1;

        tui_fill(0, 0, 24, 79, vga_attr(VGA_WHITE, VGA_BLACK));
        tui_fill(1, 1, 22, 32, vga_attr(VGA_WHITE, VGA_BLUE));
        tui_box(1, 1, 22, 32, "Arquivos (RAMFS)", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

        tui_fill(1, 34, 22, 78, vga_attr(VGA_LIGHT_GREY, VGA_BLACK));
        tui_box(1, 34, 22, 78, "Visualizacao", vga_attr(VGA_CYAN, VGA_BLACK), vga_attr(VGA_LIGHT_CYAN, VGA_BLACK));

        for (int i = 0; i < count && i < 19; i++) {
            const ramfs_file_t *f = ramfs_get(slots[i]);
            bool active = (i == sel);
            uint8_t attr = active ? vga_attr(VGA_BLACK, VGA_YELLOW) : vga_attr(VGA_WHITE, VGA_BLUE);
            tui_fill(3 + i, 2, 3 + i, 31, attr);
            tui_text(3 + i, 3, f->name, attr, 20);
            char sb[10];
            k_utoa(f->size, sb, 10);
            k_strcat(sb, "B");
            tui_text(3 + i, 25, sb, attr, 6);
        }

        if (count > 0) {
            const ramfs_file_t *cur = ramfs_get(slots[sel]);
            int r = 3, c = 36;
            for (uint32_t j = 0; j < cur->size && r <= 20; j++) {
                char ch = (char)cur->data[j];
                if (ch == '\r') continue;
                if (ch == '\n') { r++; c = 36; continue; }
                if (c < 77 && k_isprint(ch)) {
                    vga_put_cell(r, c++, ch, vga_attr(VGA_LIGHT_GREY, VGA_BLACK));
                }
            }
        } else {
            tui_text(4, 38, "(Nenhum arquivo no RAMFS)", vga_attr(VGA_DARK_GREY, VGA_BLACK), 30);
        }

        tui_text(23, 1, "Enter/E: Editar | N: Novo | R: Renomear | D: Apagar | X: Rodar .SH | ESC: Sair",
                 vga_attr(VGA_LIGHT_GREEN, VGA_BLACK), 78);

        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel + 1 < count) sel++;
        else if ((k == '\n' || k == 'e' || k == 'E') && count > 0) {
            const ramfs_file_t *cur = ramfs_get(slots[sel]);
            editor_open(cur->name);
            vga_set_statusbar_enabled(false);
            vga_enable_cursor(false);
        } else if (k == 'n' || k == 'N') {
            char name[28];
            if (tui_prompt_line("Nome do novo arquivo:", name, 24)) {
                ramfs_write(name, "", 0, false);
                editor_open(name);
                vga_set_statusbar_enabled(false);
                vga_enable_cursor(false);
            }
        } else if ((k == 'r' || k == 'R') && count > 0) {
            char newname[28];
            if (tui_prompt_line("Novo nome:", newname, 24)) {
                ramfs_rename(ramfs_get(slots[sel])->name, newname);
            }
        } else if ((k == 'd' || k == 'D') && count > 0) {
            ramfs_delete(ramfs_get(slots[sel])->name);
        } else if ((k == 'x' || k == 'X') && count > 0) {
            vga_set_statusbar_enabled(true);
            vga_enable_cursor(true);
            vga_clear();
            char cmd[40];
            k_strcpy(cmd, "run ");
            k_strcat(cmd, ramfs_get(slots[sel])->name);
            shell_exec(cmd);
            vga_puts("\n[Pressione qualquer tecla para voltar]");
            kbd_getc();
            vga_set_statusbar_enabled(false);
            vga_enable_cursor(false);
        }
    }

    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Live System Monitor / Task Manager App                                     */
/* -------------------------------------------------------------------------- */
void app_sys_monitor(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);

    for (;;) {
        const cpu_info_t *ci = cpu_get_info();
        const net_config_t *nc = net_get_config();
        rtc_time_t rt; rtc_read(&rt);

        tui_fill(0, 0, 24, 79, vga_attr(VGA_WHITE, VGA_BLACK));
        tui_fill(1, 2, 22, 77, vga_attr(VGA_WHITE, VGA_BLUE));
        tui_box(1, 2, 22, 77, "Monitor do Sistema Aether-x86 C700", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

        tui_text(3, 5, "PROCESSADOR & MEMORIA", vga_attr(VGA_YELLOW, VGA_BLUE), 30);
        tui_text(4, 5, "CPU: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 6);
        tui_text(4, 10, ci->brand, vga_attr(VGA_WHITE, VGA_BLUE), 64);

        char mb[24], ub[24], tb[24];
        k_utoa(ci->ram_usable_kb / 1024U, mb, 10); k_strcat(mb, " MB (E820)");
        tui_text(5, 5, "RAM: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 6);
        tui_text(5, 10, mb, vga_attr(VGA_WHITE, VGA_BLUE), 24);

        k_utoa(ci->est_mhz, tb, 10); k_strcat(tb, " MHz");
        tui_text(5, 40, "Clock est.: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 12);
        tui_text(5, 52, tb, vga_attr(VGA_LIGHT_GREEN, VGA_BLUE), 18);

        k_utoa(timer_get_seconds(), ub, 10); k_strcat(ub, "s");
        tui_text(6, 5, "Uptime: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 8);
        tui_text(6, 13, ub, vga_attr(VGA_WHITE, VGA_BLUE), 14);

        k_utoa(power_get_hlt_count(), tb, 10);
        tui_text(6, 40, "Ciclos HLT: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 12);
        tui_text(6, 52, tb, vga_attr(VGA_WHITE, VGA_BLUE), 18);

        tui_text(8, 5, "REDE & INTERNET", vga_attr(VGA_YELLOW, VGA_BLUE), 30);
        tui_text(9, 5, "Placa: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 8);
        tui_text(9, 13, nc->nic_name, vga_attr(VGA_WHITE, VGA_BLUE), 36);

        char ipb[20];
        k_format_ip(nc->ip, ipb);
        tui_text(10, 5, "IPv4:  ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 8);
        tui_text(10, 13, ipb, net_link_up() ? vga_attr(VGA_LIGHT_GREEN, VGA_BLUE) : vga_attr(VGA_YELLOW, VGA_BLUE), 20);
        tui_text(10, 40, net_link_up() ? "Link: CONECTADO (UP)" : "Link: SEM CABO (DOWN)",
                 net_link_up() ? vga_attr(VGA_LIGHT_GREEN, VGA_BLUE) : vga_attr(VGA_YELLOW, VGA_BLUE), 26);

        tui_text(12, 5, "SERVICOS ATIVOS (RING 0)", vga_attr(VGA_YELLOW, VGA_BLUE), 32);
        tui_text(13, 5, "PID 1  kernel_core    IDT / PIC 8259 / PIT 100Hz        [OK]", vga_attr(VGA_WHITE, VGA_BLUE), 68);
        tui_text(14, 5, "PID 2  vga_desktop    80x25 Text Mode                   [OK]", vga_attr(VGA_WHITE, VGA_BLUE), 68);
        tui_text(15, 5, "PID 3  ps2_kbd        ABNT2 BR / US IRQ1                [OK]", vga_attr(VGA_WHITE, VGA_BLUE), 68);
        tui_text(16, 5, "PID 4  net_tcpip      ARP / ICMP / UDP / DHCP / HTTP    [OK]", vga_attr(VGA_WHITE, VGA_BLUE), 68);
        tui_text(17, 5, "PID 5  ramfs_srv      Sistema de arquivos em memoria    [OK]", vga_attr(VGA_WHITE, VGA_BLUE), 68);
        tui_text(18, 5, "PID 6  ota_updater    Atualizador HTTP + Auto-Reboot    [OK]", vga_attr(VGA_WHITE, VGA_BLUE), 68);

        char tnow[16];
        rtc_format_time(&rt, tnow);
        tui_text(20, 5, "Hora BIOS: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 12);
        tui_text(20, 16, tnow, vga_attr(VGA_WHITE, VGA_BLUE), 16);
        tui_text(20, 44, "Q / ESC: Fechar Monitor", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 30);

        for (int s = 0; s < 10; s++) {
            net_poll();
            uint8_t k = kbd_getc_nonblock();
            if (k == KEY_ESC || k == 'q' || k == 'Q') goto exit_mon;
            timer_sleep_ms(60);
        }
    }
exit_mon:
    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

/* -------------------------------------------------------------------------- */
/* Interactive HTTP Web Browser Launcher                                      */
/* -------------------------------------------------------------------------- */
void app_browser(const char *initial_url) {
    char url[128];
    if (initial_url && initial_url[0]) {
        k_strncpy(url, initial_url, sizeof(url));
    } else {
        k_strcpy(url, "http://example.com");
    }

    for (;;) {
        vga_set_statusbar_enabled(false);
        vga_enable_cursor(false);
        tui_fill(0, 0, 24, 79, vga_attr(VGA_WHITE, VGA_BLACK));
        tui_fill(3, 8, 19, 71, vga_attr(VGA_WHITE, VGA_BLUE));
        tui_box(3, 8, 19, 71, "Navegador Web Aether HTTP/1.1", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

        tui_text(5, 11, "URL Atual:", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 14);
        tui_fill(6, 11, 6, 68, vga_attr(VGA_YELLOW, VGA_BLACK));
        tui_text(6, 12, url, vga_attr(VGA_LIGHT_GREEN, VGA_BLACK), 54);

        tui_text(8, 11, "Atalhos rapidos:", vga_attr(VGA_WHITE, VGA_BLUE), 25);
        tui_text(9, 13, "[1] http://example.com", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 40);
        tui_text(10, 13, "[2] http://info.cern.ch", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 40);
        tui_text(11, 13, "[3] http://neverssl.com", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 40);
        tui_text(13, 11, "[U] Digitar nova URL   |   [Enter] Abrir Pagina", vga_attr(VGA_YELLOW, VGA_BLUE), 55);
        tui_text(15, 11, "[D] Conectar DHCP      |   [ESC] Voltar", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 55);

        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == '1') k_strcpy(url, "http://example.com");
        else if (k == '2') k_strcpy(url, "http://info.cern.ch");
        else if (k == '3') k_strcpy(url, "http://neverssl.com");
        else if (k == 'u' || k == 'U') {
            char tmp[128];
            if (tui_prompt_line("Digite URL HTTP:", tmp, sizeof(tmp))) {
                k_strncpy(url, tmp, sizeof(url));
            }
            continue;
        } else if (k == 'd' || k == 'D') {
            vga_set_statusbar_enabled(true);
            vga_clear();
            net_dhcp_discover(true);
            vga_puts("\n[Pressione tecla]");
            kbd_getc();
            continue;
        } else if (k != '\n' && k != ' ') {
            continue;
        }

        vga_set_statusbar_enabled(true);
        vga_enable_cursor(true);
        vga_clear();
        net_http_get(url, false);
        vga_puts("\n[Pressione qualquer tecla para voltar ao Navegador]");
        kbd_getc();
    }

    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}

