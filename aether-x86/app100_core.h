#ifndef AETHER_APP100_CORE_H
#define AETHER_APP100_CORE_H

#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define C_BG      RGB(15, 23, 42)
#define C_BAR     RGB(22, 32, 52)
#define C_PANEL   RGB(30, 41, 59)
#define C_CARD    RGB(24, 36, 58)
#define C_CARD_HI RGB(38, 56, 90)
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

#define TOTAL_100_APPS 100
#define APPS_PER_PAGE  20

typedef struct {
    const char *name;
    const char *desc;
    const char *src;
    const char *lic;
    uint8_t     cat; /* 0..4 */
    uint32_t    color;
} app100_meta_t;

static const app100_meta_t G_META[TOTAL_100_APPS] = {
    /* Cat 0: Matematica & Engenharia (0..19) */
    { "Bhaskara 2o Grau",  "Raizes ax2+bx+c=0",     "TheAlgorithms/C",   "GPL3",  0, RGB(56,189,248) },
    { "Fatorial & Comb.",  "n!, nPr e nCr",         "TheAlgorithms/C",   "GPL3",  0, RGB(14,165,233) },
    { "MMC & MDC Triplo",  "Divisores de 3 nums",   "TheAlgorithms/C",   "GPL3",  0, RGB(34,197,94)  },
    { "Fibonacci & Phi",   "Serie e Razao Aurea",   "TheAlgorithms/C",   "GPL3",  0, RGB(250,204,21) },
    { "Sistema 2x2",       "Cramer ax+by=c",        "TheAlgorithms/C",   "GPL3",  0, RGB(168,85,247) },
    { "Juros Compostos",   "Capital e tabela mes",  "TheAlgorithms/C",   "GPL3",  0, RGB(16,185,129) },
    { "Tabela Verdade",    "Portas AND/OR/XOR",     "TheAlgorithms/C",   "GPL3",  0, RGB(249,115,22) },
    { "Bases Numericas",   "DEC/HEX/BIN/OCT/Gray",  "prog-calculator",   "MIT",   0, RGB(59,130,246) },
    { "Regra de 3 & %",    "Proporcao e variacao",  "TheAlgorithms/C",   "GPL3",  0, RGB(236,72,153) },
    { "Geometria Plana",   "Area e perimetro 2D",   "TheAlgorithms/C",   "GPL3",  0, RGB(20,184,166) },
    { "Geometria 3D",      "Volume e area solidos", "TheAlgorithms/C",   "GPL3",  0, RGB(99,102,241) },
    { "Estatistica",       "Media, Mediana, Desv",  "TheAlgorithms/C",   "GPL3",  0, RGB(132,204,22) },
    { "Prog. P.A. & P.G.", "Termo an e Soma Sn",    "TheAlgorithms/C",   "GPL3",  0, RGB(245,158,11) },
    { "Matriz 2x2",        "Det, Traco e Inversa",  "TheAlgorithms/C",   "GPL3",  0, RGB(6,182,212)  },
    { "Derivada Polinom.", "f(x), f'(x) e f''(x)",  "TheAlgorithms/C",   "GPL3",  0, RGB(239,68,68)  },
    { "Num. Complexos",    "Soma, mult e modulo",   "TheAlgorithms/C",   "GPL3",  0, RGB(168,85,247) },
    { "Pitagoras & Trig.", "Hipotenusa e sin/cos",  "TheAlgorithms/C",   "GPL3",  0, RGB(56,189,248) },
    { "Crivo Eratostenes", "Primos 1..100 visual",  "TheAlgorithms/C",   "GPL3",  0, RGB(34,197,94)  },
    { "Simplif. Fracoes",  "Irredutivel e Misto",   "TheAlgorithms/C",   "GPL3",  0, RGB(249,115,22) },
    { "Regressao Linear",  "Ajuste reta 4 pontos",  "TheAlgorithms/C",   "GPL3",  0, RGB(59,130,246) },

    /* Cat 1: Dev, Strings & Cripto (20..39) */
    { "Cifra Vigenere",    "Cripto texto c/ chave", "TheAlgorithms/C",   "GPL3",  1, RGB(168,85,247) },
    { "Cifra XOR Hex",     "XOR byte + dump hex",   "tinyxxd/x-encrypt", "MIT",   1, RGB(56,189,248) },
    { "Morse + Audio",     "Codigo .- e som HDA",   "ITU-R M.1677",      "PD",    1, RGB(34,197,94)  },
    { "URL Encoder",       "Percent %20 RFC3986",   "IETF RFC 3986",     "PD",    1, RGB(14,165,233) },
    { "Gerador Senhas",    "PRNG + bits entropia",  "TheAlgorithms/C",   "GPL3",  1, RGB(245,158,11) },
    { "Forca de Senha",    "Analise e crack tier",  "c-utils/auth",      "MIT",   1, RGB(239,68,68)  },
    { "ASCII <-> Binario", "Bits 8b por caractere", "programmer-calc",   "MIT",   1, RGB(20,184,166) },
    { "Case Converter",    "snake/camel/UPPER",     "c-utils/str",       "MIT",   1, RGB(99,102,241) },
    { "Analisador Texto",  "Chars, vogais, hist.",  "krep/wc-style",     "MIT",   1, RGB(132,204,22) },
    { "Diff Comparador",   "Compara Texto A vs B",  "TheAlgorithms/C",   "GPL3",  1, RGB(249,115,22) },
    { "Calc IPv4 / CIDR",  "Rede, Bcast e Hosts",   "IETF RFC 4632",     "PD",    1, RGB(59,130,246) },
    { "Bitwise 16-bit",    "LEDs AND/OR/XOR/ROL",   "prog-calculator",   "MIT",   1, RGB(56,189,248) },
    { "Validador CPF",     "Checa e gera CPF Mod11", "BR Mod11 Spec",     "PD",    1, RGB(34,197,94)  },
    { "Validador Luhn",    "Check Mod-10 cartao",   "TheAlgorithms/C",   "GPL3",  1, RGB(236,72,153) },
    { "Entropia Texto",    "Freq. bytes e bits",    "TheAlgorithms/C",   "GPL3",  1, RGB(6,182,212)  },
    { "Compressor RLE",    "AAABBC -> 3A2B1C",      "TheAlgorithms/C",   "GPL3",  1, RGB(16,185,129) },
    { "Atbash & Rail",     "Espelho e Zig-Zag",     "TheAlgorithms/C",   "GPL3",  1, RGB(168,85,247) },
    { "Slug & FNV-1a",     "URL slug + hash 32b",   "isthe.com/fnv",     "PD",    1, RGB(250,204,21) },
    { "Unix Timestamp",    "Epoch <-> Data/RTC",    "ISO-8601/POSIX",    "PD",    1, RGB(14,165,233) },
    { "Inspetor IEEE754",  "Bits Sinal/Exp/Mant.",  "IEEE-754 Spec",     "PD",    1, RGB(249,115,22) },

    /* Cat 2: Jogos & Puzzles Novos (40..59) */
    { "Simon Genius",      "Memoria cores + som",   "console-games",     "MIT",   2, RGB(239,68,68)  },
    { "Torre de Hanoi",    "3..6 discos interat.",  "TheAlgorithms/C",   "GPL3",  2, RGB(245,158,11) },
    { "Jogo Nim vs IA",    "Palitos estrategia",    "nbsdgames",         "BSD",   2, RGB(34,197,94)  },
    { "Lights Out 5x5",    "Apague todas as luzes", "rosettacode.org",   "GFDL",  2, RGB(250,204,21) },
    { "Batalha Solo 8x8",  "Cace 5 navios ocultos", "BattleShip-C",      "MIT",   2, RGB(56,189,248) },
    { "Dados RPG Tray",    "d4/d6/d8/d10/d12/d20",  "terminal-games",    "MIT",   2, RGB(168,85,247) },
    { "Flood-It 10x10",    "Inunde em <= 22 jog.",  "nbsdgames",         "BSD",   2, RGB(236,72,153) },
    { "Whac-A-Mole",       "Acerte toupeiras 30s",  "c_games",           "MIT",   2, RGB(249,115,22) },
    { "Memoria 4x4",       "8 pares de simbolos",   "Cgame",             "MIT",   2, RGB(20,184,166) },
    { "Math Blitz",        "Combine soma alvo",     "Cgame",             "MIT",   2, RGB(59,130,246) },
    { "Teste de Stroop",   "Cor da tinta vs nome",  "PsychLab-C",        "PD",    2, RGB(132,204,22) },
    { "Tempo Reacao ms",   "Reflexo em milisseg.",  "console-games",     "MIT",   2, RGB(34,197,94)  },
    { "Digitacao WPM",     "Velocidade teclado PT", "Crossline/WPM",     "MIT",   2, RGB(14,165,233) },
    { "PPT Lagarto Spock", "5 opcoes vs CPU",       "c_games",           "MIT",   2, RGB(99,102,241) },
    { "Damas 8x8 vs IA",   "Capturas e Dama real",  "terminal-games",    "MIT",   2, RGB(220,38,38)  },
    { "Gomoku 9x9 vs IA",  "5 em linha contra IA",  "nbsdgames",         "BSD",   2, RGB(56,189,248) },
    { "Nonogram 5x5",      "Picross logica visual", "rosettacode.org",   "GFDL",  2, RGB(168,85,247) },
    { "Flip-Flop Byte",    "Monte byte alvo 8-bit", "Puzzle-Lock",       "MIT",   2, RGB(16,185,129) },
    { "Caca ao Tesouro",   "Radar Quente/Frio 8x8", "c_games",           "MIT",   2, RGB(250,204,21) },
    { "Yahtzee 5 Dados",   "Poker de dados 5x",     "rosettacode.org",   "GFDL",  2, RGB(249,115,22) },

    /* Cat 3: Produtividade, Financas & Saude (60..79) */
    { "Timer Pomodoro",    "Foco 25m / Pausa 5m",   "cli-timer",         "MIT",   3, RGB(239,68,68)  },
    { "Checklist Tarefas", "Adicionar e marcar",    "todocli-c",         "MIT",   3, RGB(34,197,94)  },
    { "Notas Post-it",     "4 blocos coloridos",    "Newtrodit/Notes",   "MIT",   3, RGB(250,204,21) },
    { "Cambio Moedas",     "USD/EUR/GBP/ARS/JPY",   "FinMath-C",         "MIT",   3, RGB(16,185,129) },
    { "SAC vs Price",      "Compara financiamento", "FinMath-C",         "MIT",   3, RGB(59,130,246) },
    { "Racha Conta",       "Gorjeta e por pessoa",  "bcal/FinMath",      "GPL3",  3, RGB(245,158,11) },
    { "Desconto & Margem", "Lucro e preco final",   "FinMath-C",         "MIT",   3, RGB(20,184,166) },
    { "Orcamento 50-30-20","Divisao renda mensal",  "FinMath-C",         "MIT",   3, RGB(56,189,248) },
    { "TMB & Calorias",    "Mifflin-St Jeor kcal",  "Mifflin-StJeor",    "PD",    3, RGB(249,115,22) },
    { "Hidratacao Agua",   "Meta ml diaria + copos","HealthCalc-C",      "MIT",   3, RGB(14,165,233) },
    { "Zonas Cardiacas",   "Karvonen Z1..Z5 bpm",   "Karvonen Spec",     "PD",    3, RGB(239,68,68)  },
    { "Pace de Corrida",   "min/km e km/h splits",  "HealthCalc-C",      "MIT",   3, RGB(132,204,22) },
    { "Alarme Regressivo", "Contagem + som HDA",    "cli-timer",         "MIT",   3, RGB(168,85,247) },
    { "Idade Exata RTC",   "Dias vividos e niver",  "Fliegel-vanFland",  "PD",    3, RGB(236,72,153) },
    { "Dif. Entre Datas",  "Dias e dia da semana",  "Fliegel-vanFland",  "PD",    3, RGB(99,102,241) },
    { "Relogio Mundial",   "6 fusos ao vivo (RTC)", "POSIX/TZ",          "PD",    3, RGB(56,189,248) },
    { "Conv. Energia",     "J/cal/kcal/Wh/BTU",     "GNU Units Spec",    "GPL3",  3, RGB(245,158,11) },
    { "Conv. Pressao",     "Pa/bar/psi/atm/mmHg",   "GNU Units Spec",    "GPL3",  3, RGB(6,182,212)  },
    { "Conv. Dados MB/GB", "Bytes, MiB e tempo",    "jarun/bcal",        "GPL3",  3, RGB(34,197,94)  },
    { "Conv. Angulos",     "Graus/Rad/Grados/Arco", "TheAlgorithms/C",   "GPL3",  3, RGB(16,185,129) },

    /* Cat 4: Criativo, Som, Ciencia & Sistema (80..99) */
    { "Mixer RGB & Hex",   "Sliders R/G/B e #HEX",  "paleta",            "MIT",   4, RGB(236,72,153) },
    { "Paleta Harmonica",  "Triade/Analoga/Compl.", "paleta",            "MIT",   4, RGB(168,85,247) },
    { "Contraste WCAG",    "Ratio AA/AAA acessib.", "W3C WCAG 2.1",      "W3C",   4, RGB(59,130,246) },
    { "Drum Sequencer",    "4x8 passos c/ som HDA", "libdmusic/PCM",     "MIT",   4, RGB(249,115,22) },
    { "Gerador Tons Hz",   "100..2000Hz HDA real",  "Intel HDA PCM",     "PD",    4, RGB(34,197,94)  },
    { "Metronomo BPM",     "40..200 BPM c/ pend.",  "cli-timer",         "MIT",   4, RGB(250,204,21) },
    { "Acordes & Escalas", "Notas + arpejo HDA",    "OpenMusic-C",       "MIT",   4, RGB(56,189,248) },
    { "Gravidade Bolas",   "Fisica elastica clique","sandbox",           "MIT",   4, RGB(14,165,233) },
    { "Fogo DOOM 2D",      "Simulacao chamas viva", "fire/DoomFire",     "MIT",   4, RGB(239,68,68)  },
    { "Automato 1D",       "Wolfram Rule 30/90/110","rosettacode.org",   "GFDL",  4, RGB(132,204,22) },
    { "Tartaruga Logo",    "Comandos F/R/L vetor",  "wefx/Logo-C",       "MIT",   4, RGB(20,184,166) },
    { "Tabela Periodica",  "Elementos H..Kr click", "IUPAC Data",        "PD",    4, RGB(99,102,241) },
    { "Lei de Ohm & Res.", "V/I/R + faixas cor",    "OhmCalc-C",         "MIT",   4, RGB(245,158,11) },
    { "Divisor Tensao",    "Vout + esquema R1/R2",  "OhmCalc-C",         "MIT",   4, RGB(16,185,129) },
    { "Braille Visual",    "Texto em celulas 6pt",  "Unicode U+2800",    "PD",    4, RGB(56,189,248) },
    { "Aspect Ratio DPI",  "16:9, MP e PPI tela",   "DisplayCalc-C",     "MIT",   4, RGB(6,182,212)  },
    { "Teste Dead-Pixel",  "RGB/Branco/Grid LCD",   "crosshair/LCD",     "MIT",   4, RGB(248,250,252) },
    { "Testador Mouse CPS","Cliques/seg e botoes",  "remote-input",      "MIT",   4, RGB(34,197,94)  },
    { "Testador Teclado",  "ASCII, Hex, Bin ao vivo","remote-input",     "MIT",   4, RGB(168,85,247) },
    { "Inspetor Ao Vivo",  "CPU/Heap/FAT32/Net",    "htop/bwm-ng",       "GPL2",  4, RGB(14,165,233) },
};

static const char *G_CAT_NAMES[5] = {
    "Mat/Eng", "Dev/Crip", "Jogos", "Prod/Fin", "Som/Cien"
};

/* Global Runtime State */
static const aex_api_t *g_api = NULL;
static bool     g_inited = false;
static int      g_cur_app = -1; /* -1 = Hub Grid, 0..99 = Active App */
static int      g_cat = 0;      /* 0..4 or 5=Todos/Search */
static int      g_page = 0;
static char     g_search[24];
static int      g_search_len = 0;
static bool     g_search_focus = false;
static uint32_t g_rng = 0x7A91E43DU;
static uint32_t g_last_tick_ms = 0;

/* Shared Editable Text/Number Fields (used by Cat 0, 1, 3, 4) */
#define MAX_FIELDS 6
static char g_f[MAX_FIELDS][64];
static int  g_f_focus = 0;
static int  g_f_count = 0;
static int  g_opt_a = 0;
static int  g_opt_b = 0;
static int  g_opt_c = 0;

/* Shared Dynamic Buffers (Union keeps .bss compact < 24 KB!) */
typedef union {
    struct { uint8_t elim[101]; int step_p; bool done; } sieve;
    struct { int seq[32]; int len, pos, best; uint8_t state, lit; uint32_t next_ms; } simon;
    struct { int pegs[3][6]; int cnt[3]; int sel_peg, moves, n_discs; bool won; } hanoi;
    struct { int rows[3]; int turn; bool over, cpu_won; } nim;
    struct { uint8_t g[5][5]; int moves, lvl; bool won; } lights;
    struct { uint8_t sea[8][8]; int shots, hits, sunk; bool over; } bship;
    struct { int sides, qty, rolls[6], total, hist[6]; } dice;
    struct { uint8_t g[10][10]; int moves; bool won; } flood;
    struct { int active, score, miss; uint32_t end_ms, next_ms; bool running; } mole;
    struct { uint8_t val[16], rev[16]; int first, second, moves, matches; uint32_t hide_ms; } mem;
    struct { uint8_t num[16], sel[16]; int target, score, round; uint32_t end_ms; } mblitz;
    struct { int word_i, ink_i, score, round; uint32_t sum_ms, q_ms; bool done; } stroop;
    struct { int st, tries; uint32_t go_ms, last_ms, sum_ms, best_ms; } react;
    struct { int sent_i, pos, errs, wpm, acc; uint32_t start_ms; bool done; } type;
    struct { int my, cpu, w, l, t; } rps;
    struct { int8_t b[8][8]; int sr, sc, turn, winner; } checkers;
    struct { uint8_t b[9][9]; int turn, winner, moves; } gomoku;
    struct { uint8_t g[5][5]; int puz; bool won; } nono;
    struct { uint8_t target, cur; int round, score; } flip;
    struct { int tr, tc, tries; int8_t dist[8][8]; bool found; } treas;
    struct { int d[5], hold[5], rolls, score[6], used[6]; } yahtzee;
    struct { int sec_left, mode, cycles; bool run; uint32_t last_s; } pomo;
    struct { char items[8][36]; uint8_t done[8]; int count; } todo;
    struct { char txt[4][128]; int slot; } sticky;
    struct { int glasses, goal_ml; } water;
    struct { int sec_left, init_sec; bool run, ringing; uint32_t last_s; } alarm;
    struct { uint8_t pat[4][8]; int step, bpm; bool play; uint32_t next_ms; } drum;
    struct { int bpm, beat, sig; bool run; uint32_t next_ms; } metro;
    struct {
        int x[12], y[12], vx[12], vy[12]; uint32_t col[12];
        int cnt, grav; bool pause;
    } balls;
    struct { uint8_t heat[40 * 24]; int intensity; } fire;
    struct { uint8_t row[64][64]; int cur_r, rule; bool run; } ca1d;
    struct { int sel_z; } ptable;
    struct { int clicks, cps_x10, last_x, last_y, btn; uint32_t win_ms; int hist[10]; uint32_t h_ms[10]; } mtest;
    struct { uint8_t keys[8]; int cnt; uint8_t last_k; } ktest;
} app100_u;

static app100_u g_u;

/* ---- Utility & Math Helpers (Zero 64-bit libgcc divisions!) ---- */
static uint32_t rng_next(void) {
    g_rng = g_rng * 1664525U + 1013904223U;
    return g_rng;
}

static int32_t iabs32(int32_t v) { return v < 0 ? -v : v; }

static uint32_t isqrt32(uint32_t n) {
    uint32_t r = 0, bit = 1U << 30;
    while (bit > n) bit >>= 2;
    while (bit != 0) {
        if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

static uint32_t u64_div32(uint64_t n, uint32_t d) {
    if (d == 0) return 0;
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1ULL);
        if (r >= d) { r -= d; q |= (1ULL << i); }
    }
    return (uint32_t)q;
}

static uint32_t gcd32(uint32_t a, uint32_t b) {
    while (b) { uint32_t t = a % b; a = b; b = t; }
    return a ? a : 1U;
}

static void sfx(uint32_t hz, uint32_t ms) {
    if (g_api && g_api->hda_play_sfx) g_api->hda_play_sfx(hz, ms);
}

static bool hit(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}

static void app_set_field(int idx, const char *s) {
    if (idx < 0 || idx >= MAX_FIELDS) return;
    g_api->k_strncpy(g_f[idx], s, sizeof(g_f[idx]));
}

static void fmt_fixed2(int32_t val_x100, char *out) {
    char nb[16];
    if (val_x100 < 0) { *out++ = '-'; val_x100 = -val_x100; }
    int32_t ip = val_x100 / 100;
    int32_t fp = val_x100 % 100;
    g_api->k_itoa(ip, nb);
    g_api->k_strcpy(out, nb);
    g_api->k_strcat(out, ".");
    if (fp < 10) g_api->k_strcat(out, "0");
    g_api->k_itoa(fp, nb);
    g_api->k_strcat(out, nb);
}

static int32_t parse_fixed2(const char *s) {
    int32_t sign = 1, ip = 0, fp = 0, fdiv = 1;
    while (*s == ' ') s++;
    if (*s == '-') { sign = -1; s++; }
    else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') { ip = ip * 10 + (*s - '0'); s++; }
    if (*s == '.' || *s == ',') {
        s++;
        while (*s >= '0' && *s <= '9' && fdiv < 100) {
            fp = fp * 10 + (*s - '0');
            fdiv *= 10;
            s++;
        }
        if (fdiv == 10) fp *= 10;
    }
    return sign * (ip * 100 + fp);
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 4, bg);
    g_api->gfx_rect(x, y, w, h, C_BORDER);
    int tw = (int)g_api->k_strlen(lbl) * 8;
    int tx = x + (w - tw) / 2;
    if (tx < x + 3) tx = x + 3;
    g_api->gfx_set_clip(x + 2, y + 1, w - 4, h - 2);
    g_api->gfx_draw_text_bold(tx, y + (h - 14) / 2, lbl, fg);
    g_api->gfx_reset_clip();
}

static void draw_field(int idx, int x, int y, int w, const char *lbl) {
    g_api->gfx_draw_text(x, y + 4, lbl, C_MUTED);
    int lw = (int)g_api->k_strlen(lbl) * 8 + 6;
    int bx = x + lw, bw = w - lw;
    if (bw < 40) bw = 40;
    g_api->gfx_fill_rect(bx, y, bw, 22, RGB(12, 18, 30));
    g_api->gfx_rect(bx, y, bw, 22, g_f_focus == idx ? C_ACCENT : C_BORDER);
    g_api->gfx_set_clip(bx + 4, y + 2, bw - 8, 18);
    g_api->gfx_draw_text(bx + 5, y + 4, g_f[idx], C_WHITE);
    g_api->gfx_reset_clip();
}

static bool hit_field(const mouse_state_t *ms, int idx, int x, int y, int w, const char *lbl) {
    int lw = (int)g_api->k_strlen(lbl) * 8 + 6;
    int bx = x + lw, bw = w - lw;
    if (bw < 40) bw = 40;
    if (hit(ms, bx, y, bw, 22)) { g_f_focus = idx; return true; }
    return false;
}

static void draw_card(int x, int y, int w, int h, const char *title) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 5, C_CARD);
    g_api->gfx_rect(x, y, w, h, C_BORDER);
    if (title && title[0]) g_api->gfx_draw_text_bold(x + 10, y + 8, title, C_ACCENT);
}

static void field_handle_key(uint8_t k, bool numeric_only) {
    if (g_f_focus < 0 || g_f_focus >= g_f_count) return;
    char *s = g_f[g_f_focus];
    int len = (int)g_api->k_strlen(s);
    if (k == '\t') {
        if (g_f_count > 1) g_f_focus = (g_f_focus + 1) % g_f_count;
        return;
    }
    if (k == '\b' || k == 127) {
        if (len > 0) s[len - 1] = '\0';
        return;
    }
    if (len >= 58) return;
    if (numeric_only) {
        if ((k >= '0' && k <= '9') || k == '-' || k == '.' || k == ',') {
            s[len] = (char)k; s[len + 1] = '\0';
        }
    } else if (k >= 32 && k < 127) {
        s[len] = (char)k; s[len + 1] = '\0';
    }
}

#endif
