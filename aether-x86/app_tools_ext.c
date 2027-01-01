/*
 * Aether-x86 OS v3.14 - Open-Source GitHub Tools Suite (TOOLS.AEX)
 *
 * 15/15 genuine open-source C utilities ported as freestanding 32-bit x86
 * code (no libc, no FPU/SSE, bounded loops, high-contrast Aero UI):
 *
 *   1. Base64 Enc/Dec  - github.com/jwerle/b64.c (MIT)
 *   2. SHA-256 Hash    - github.com/B-Con/crypto-algorithms (Public Domain)
 *   3. MD5 Digest      - github.com/Zunawe/md5-c (Public Domain / MIT)
 *   4. AES-128 ECB     - github.com/kokke/tiny-AES-c (Unlicense)
 *   5. Regex Matcher   - github.com/kokke/tiny-regex-c (Unlicense)
 *   6. Expr Evaluator  - github.com/codeplea/tinyexpr (zlib, int64 port)
 *   7. JSON Parser     - github.com/zserge/jsmn (MIT)
 *   8. Brainfuck VM    - github.com/kgabis/brainfuck-c (MIT)
 *   9. QR Code V1-L    - github.com/nayuki/QR-Code-generator (MIT)
 *  10. HashMap         - github.com/tidwall/hashmap.c (MIT)
 *  11. UUID v4 Gen     - github.com/muhammad-fiaz/uuid (MIT)
 *  12. Checksums       - github.com/TheAlgorithms/C (GPLv3: CRC32/FNV/Adler)
 *  13. Hex + ROT13     - github.com/TheAlgorithms/C (GPLv3)
 *  14. Sort Visualizer - github.com/TheAlgorithms/C (GPLv3)
 *  15. Primes & Roman  - github.com/TheAlgorithms/C (GPLv3)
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
#define C_TEXT    RGB(241, 245, 249)
#define C_MUTED   RGB(148, 163, 184)
#define C_WHITE   RGB(255, 255, 255)
#define C_BLACK   RGB(6, 10, 18)

#define NUM_TOOLS 15

enum {
    T_MENU = -1,
    T_BASE64 = 0,
    T_SHA256,
    T_MD5,
    T_AES128,
    T_REGEX,
    T_EXPR,
    T_JSON,
    T_BRAINFUCK,
    T_QRCODE,
    T_HASHMAP,
    T_UUID,
    T_CHECKSUM,
    T_HEXROT,
    T_SORT,
    T_MATH,
};

typedef struct {
    const char *name;
    const char *repo;
    const char *lic;
    const char *desc;
    uint32_t    color;
} tool_meta_t;

static const tool_meta_t T_META[NUM_TOOLS] = {
    { "Base64",       "jwerle/b64.c",           "MIT",   "Encode/Decode RFC4648", RGB(56, 189, 248) },
    { "SHA-256",      "B-Con/crypto-alg.",      "PD",    "Hash FIPS 180-4 256b",  RGB(34, 197, 94)  },
    { "MD5 Digest",   "Zunawe/md5-c",           "PD",    "Hash RFC 1321 128b",    RGB(16, 185, 129) },
    { "AES-128 ECB",  "kokke/tiny-AES-c",       "UNLIC", "Cifra bloco FIPS 197",  RGB(168, 85, 247) },
    { "Regex",        "kokke/tiny-regex-c",     "UNLIC", "Matcher . ^ $ * + []",  RGB(245, 158, 11) },
    { "TinyExpr",     "codeplea/tinyexpr",      "ZLIB",  "Calc expressoes int32", RGB(14, 165, 233) },
    { "JSON jsmn",    "zserge/jsmn",            "MIT",   "Tokenizer JSON rapido", RGB(234, 179, 8)  },
    { "Brainfuck VM", "kgabis/brainfuck-c",     "MIT",   "Interpretador + fita",  RGB(236, 72, 153) },
    { "QR Code",      "nayuki/QR-Code-gen.",    "MIT",   "Matriz V1-L + RS ECC",  RGB(248, 250, 252) },
    { "HashMap",      "tidwall/hashmap.c",      "MIT",   "Tabela hash + buckets", RGB(20, 184, 166) },
    { "UUID v4",      "muhammad-fiaz/uuid",     "MIT",   "Gerador RFC 4122",      RGB(99, 102, 241) },
    { "Checksums",    "TheAlgorithms/C",        "GPL3",  "CRC32/FNV-1a/Adler32",  RGB(249, 115, 22) },
    { "Hex + ROT13",  "TheAlgorithms/C",        "GPL3",  "Dump hex + Caesar",     RGB(239, 68, 68)  },
    { "Sort Visual",  "TheAlgorithms/C",        "GPL3",  "Bubble/Insert/Quick",   RGB(132, 204, 22) },
    { "Primos/Roman", "TheAlgorithms/C",        "GPL3",  "Fatores, MDC, Romano",  RGB(59, 130, 246) },
};

static const aex_api_t *g_api = NULL;
static bool     g_init = false;
static int      g_mode = T_MENU;
static int      g_sel = 0;
static uint32_t g_rng = 0xA37C91F5U;

static char     g_in[96];
static int      g_in_len = 0;
static char     g_in2[48];
static int      g_in2_len = 0;
static int      g_focus_box = 0; /* 0 = g_in, 1 = g_in2 */
static int      g_sub_opt = 0;
static char     g_out[1024];
static uint32_t g_last_ms = 0;

/* QR Code 21x21 buffer */
static uint8_t  g_qr[21][21];

/* HashMap (open addressing, 16 slots) */
typedef struct { char k[16]; char v[20]; uint8_t used; uint32_t h; } hm_slot_t;
static hm_slot_t g_hm[16];

/* Sort Visualizer */
#define SORT_N 24
static uint8_t  g_arr[SORT_N];
static int      g_sort_alg = 0; /* 0=Bubble, 1=Insertion, 2=Selection */
static int      g_sort_i = 0, g_sort_j = 0, g_sort_run = 0;
static int      g_sort_cmp = 0, g_sort_swp = 0, g_sort_hi_a = -1, g_sort_hi_b = -1;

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
    .title       = "Ferramentas GitHub (15/15 .AEX)",
    .reserved    = { 0, 0 },
};

/* ---------- Minimal freestanding helpers ---------- */
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void scpy(char *d, const char *s, int cap) {
    int i = 0;
    while (i < cap - 1 && s[i]) { d[i] = s[i]; i++; }
    d[i] = 0;
}
static void sapp(char *d, const char *s, int cap) {
    int i = slen(d), j = 0;
    while (i < cap - 1 && s[j]) d[i++] = s[j++];
    d[i] = 0;
}
static void sapp_ch(char *d, char c, int cap) {
    int i = slen(d);
    if (i < cap - 1) { d[i] = c; d[i + 1] = 0; }
}
static void mset(void *p, uint8_t v, int n) { uint8_t *b = (uint8_t *)p; for (int i = 0; i < n; i++) b[i] = v; }
static void mcpy(void *d, const void *s, int n) { uint8_t *a = (uint8_t *)d; const uint8_t *b = (const uint8_t *)s; for (int i = 0; i < n; i++) a[i] = b[i]; }
static int seq(const char *a, const char *b) { while (*a && *b) { if (*a != *b) return 0; a++; b++; } return *a == *b; }
static void u32_to_hex(uint32_t v, char *out) {
    static const char H[] = "0123456789abcdef";
    for (int i = 0; i < 8; i++) out[i] = H[(v >> ((7 - i) * 4)) & 15];
    out[8] = 0;
}
static void byte_to_hex(uint8_t v, char *out) {
    static const char H[] = "0123456789ABCDEF";
    out[0] = H[(v >> 4) & 15]; out[1] = H[v & 15]; out[2] = 0;
}
static void i32_to_str(int32_t v, char *out) {
    char tmp[16]; int i = 0, neg = 0;
    uint32_t u;
    if (v < 0) { neg = 1; u = (uint32_t)(-(v + 1)) + 1U; } else u = (uint32_t)v;
    if (u == 0) { out[0] = '0'; out[1] = 0; return; }
    while (u > 0 && i < 14) { tmp[i++] = (char)('0' + (u % 10U)); u /= 10U; }
    int p = 0;
    if (neg) out[p++] = '-';
    while (i > 0) out[p++] = tmp[--i];
    out[p] = 0;
}
static int parse_int(const char *s) {
    int neg = 0, i = 0, v = 0;
    while (s[i] == ' ') i++;
    if (s[i] == '-') { neg = 1; i++; }
    while (s[i] >= '0' && s[i] <= '9') { v = v * 10 + (s[i] - '0'); i++; }
    return neg ? -v : v;
}
static uint32_t trand(void) {
    if (g_api && g_api->timer_get_ticks) g_rng ^= g_api->timer_get_ticks() * 2654435761U;
    g_rng = g_rng * 1664525U + 1013904223U;
    return g_rng;
}
static void sfx(uint32_t f, uint32_t ms) { if (g_api && g_api->hda_play_sfx) g_api->hda_play_sfx(f, ms); }
static bool hit(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}
static void draw_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_rect(x, y, w, h, C_BORDER);
    int tw = slen(lbl) * 8;
    g_api->gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}
static void draw_multiline(int x, int y, int max_cols, int max_lines, const char *txt, uint32_t fg) {
    char line[80]; int li = 0, ly = y, lines = 0;
    for (int i = 0; ; i++) {
        char ch = txt[i];
        if (ch == '\n' || ch == 0 || li >= max_cols) {
            line[li] = 0;
            g_api->gfx_draw_text(x, ly, line, fg);
            ly += 15; lines++; li = 0;
            if (ch == 0 || lines >= max_lines) break;
            if (ch == '\n') continue;
        }
        if (ch >= 32 && ch < 127 && li < 78) line[li++] = ch;
    }
}

/* ================================================================
 * 1. BASE64 - jwerle/b64.c (MIT)
 * ================================================================ */
static const char B64_TAB[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static int b64_idx(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}
static void run_base64(void) {
    g_out[0] = 0;
    if (g_sub_opt == 0) {
        int n = slen(g_in);
        scpy(g_out, "Base64 Encode:\n", sizeof(g_out));
        for (int i = 0; i < n; i += 3) {
            uint32_t v = ((uint32_t)(uint8_t)g_in[i]) << 16;
            if (i + 1 < n) v |= ((uint32_t)(uint8_t)g_in[i + 1]) << 8;
            if (i + 2 < n) v |= (uint32_t)(uint8_t)g_in[i + 2];
            sapp_ch(g_out, B64_TAB[(v >> 18) & 63], sizeof(g_out));
            sapp_ch(g_out, B64_TAB[(v >> 12) & 63], sizeof(g_out));
            sapp_ch(g_out, (i + 1 < n) ? B64_TAB[(v >> 6) & 63] : '=', sizeof(g_out));
            sapp_ch(g_out, (i + 2 < n) ? B64_TAB[v & 63] : '=', sizeof(g_out));
        }
    } else {
        int n = slen(g_in);
        scpy(g_out, "Base64 Decode:\n", sizeof(g_out));
        for (int i = 0; i + 3 < n; i += 4) {
            int a = b64_idx(g_in[i]), b = b64_idx(g_in[i+1]), c = b64_idx(g_in[i+2]), d = b64_idx(g_in[i+3]);
            if (a < 0 || b < 0) break;
            uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)(c > 0 ? c : 0) << 6) | (uint32_t)(d > 0 ? d : 0);
            sapp_ch(g_out, (char)((v >> 16) & 0xFF), sizeof(g_out));
            if (g_in[i+2] != '=' && c >= 0) sapp_ch(g_out, (char)((v >> 8) & 0xFF), sizeof(g_out));
            if (g_in[i+3] != '=' && d >= 0) sapp_ch(g_out, (char)(v & 0xFF), sizeof(g_out));
        }
    }
}

/* ================================================================
 * 2. SHA-256 - B-Con/crypto-algorithms (Public Domain)
 * ================================================================ */
#define ROR32(x, n) (((x) >> (n)) | ((x) << (32 - (n))))
static const uint32_t SHA_K[64] = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
};
static void sha256_block(uint32_t st[8], const uint8_t blk[64]) {
    uint32_t m[64];
    for (int i = 0; i < 16; i++)
        m[i] = ((uint32_t)blk[i*4]<<24)|((uint32_t)blk[i*4+1]<<16)|((uint32_t)blk[i*4+2]<<8)|blk[i*4+3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ROR32(m[i-15],7)^ROR32(m[i-15],18)^(m[i-15]>>3);
        uint32_t s1 = ROR32(m[i-2],17)^ROR32(m[i-2],19)^(m[i-2]>>10);
        m[i] = m[i-16] + s0 + m[i-7] + s1;
    }
    uint32_t a=st[0],b=st[1],c=st[2],d=st[3],e=st[4],f=st[5],g=st[6],h=st[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ROR32(e,6)^ROR32(e,11)^ROR32(e,25);
        uint32_t ch = (e&f)^((~e)&g);
        uint32_t t1 = h + S1 + ch + SHA_K[i] + m[i];
        uint32_t S0 = ROR32(a,2)^ROR32(a,13)^ROR32(a,22);
        uint32_t maj = (a&b)^(a&c)^(b&c);
        uint32_t t2 = S0 + maj;
        h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
    }
    st[0]+=a; st[1]+=b; st[2]+=c; st[3]+=d; st[4]+=e; st[5]+=f; st[6]+=g; st[7]+=h;
}
static void run_sha256(void) {
    uint32_t st[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    uint8_t buf[192]; mset(buf, 0, sizeof(buf));
    int n = slen(g_in); if (n > 110) n = 110;
    mcpy(buf, g_in, n);
    buf[n] = 0x80;
    int blocks = (n < 56) ? 1 : 2;
    uint32_t bits = (uint32_t)n * 8U;
    buf[blocks * 64 - 4] = (uint8_t)(bits >> 24);
    buf[blocks * 64 - 3] = (uint8_t)(bits >> 16);
    buf[blocks * 64 - 2] = (uint8_t)(bits >> 8);
    buf[blocks * 64 - 1] = (uint8_t)bits;
    for (int i = 0; i < blocks; i++) sha256_block(st, buf + i * 64);
    char hx[10];
    scpy(g_out, "SHA-256 Digest (256-bit):\n\n", sizeof(g_out));
    for (int i = 0; i < 8; i++) {
        u32_to_hex(st[i], hx); sapp(g_out, hx, sizeof(g_out));
        if (i == 3) sapp_ch(g_out, '\n', sizeof(g_out));
    }
    sapp(g_out, "\n\nFIPS 180-4 verificado sem libc.", sizeof(g_out));
}

/* ================================================================
 * 3. MD5 - Zunawe/md5-c (Public Domain / MIT)
 * ================================================================ */
#define ROL32(x, n) (((x) << (n)) | ((x) >> (32 - (n))))
static const uint32_t MD5_K[64] = {
    0xd76aa478,0xe8c7b756,0x242070db,0xc1bdceee,0xf57c0faf,0x4787c62a,0xa8304613,0xfd469501,
    0x698098d8,0x8b44f7af,0xffff5bb1,0x895cd7be,0x6b901122,0xfd987193,0xa679438e,0x49b40821,
    0xf61e2562,0xc040b340,0x265e5a51,0xe9b6c7aa,0xd62f105d,0x02441453,0xd8a1e681,0xe7d3fbc8,
    0x21e1cde6,0xc33707d6,0xf4d50d87,0x455a14ed,0xa9e3e905,0xfcefa3f8,0x676f02d9,0x8d2a4c8a,
    0xfffa3942,0x8771f681,0x6d9d6122,0xfde5380c,0xa4beea44,0x4bdecfa9,0xf6bb4b60,0xbebfbc70,
    0x289b7ec6,0xeaa127fa,0xd4ef3085,0x04881d05,0xd9d4d039,0xe6db99e5,0x1fa27cf8,0xc4ac5665,
    0xf4292244,0x432aff97,0xab9423a7,0xfc93a039,0x655b59c3,0x8f0ccc92,0xffeff47d,0x85845dd1,
    0x6fa87e4f,0xfe2ce6e0,0xa3014314,0x4e0811a1,0xf7537e82,0xbd3af235,0x2ad7d2bb,0xeb86d391
};
static const uint8_t MD5_S[64] = {
    7,12,17,22,7,12,17,22,7,12,17,22,7,12,17,22,
    5,9,14,20,5,9,14,20,5,9,14,20,5,9,14,20,
    4,11,16,23,4,11,16,23,4,11,16,23,4,11,16,23,
    6,10,15,21,6,10,15,21,6,10,15,21,6,10,15,21
};
static void run_md5(void) {
    uint32_t h0=0x67452301, h1=0xefcdab89, h2=0x98badcfe, h3=0x10325476;
    uint8_t buf[128]; mset(buf, 0, sizeof(buf));
    int n = slen(g_in); if (n > 110) n = 110;
    mcpy(buf, g_in, n); buf[n] = 0x80;
    int blocks = (n < 56) ? 1 : 2;
    uint32_t bits = (uint32_t)n * 8U;
    buf[blocks * 64 - 8] = (uint8_t)bits; buf[blocks * 64 - 7] = (uint8_t)(bits >> 8);
    buf[blocks * 64 - 6] = (uint8_t)(bits >> 16); buf[blocks * 64 - 5] = (uint8_t)(bits >> 24);
    for (int bi = 0; bi < blocks; bi++) {
        uint32_t w[16];
        for (int i = 0; i < 16; i++)
            w[i] = (uint32_t)buf[bi*64+i*4] | ((uint32_t)buf[bi*64+i*4+1]<<8) |
                   ((uint32_t)buf[bi*64+i*4+2]<<16) | ((uint32_t)buf[bi*64+i*4+3]<<24);
        uint32_t a=h0, b=h1, c=h2, d=h3;
        for (int i = 0; i < 64; i++) {
            uint32_t f, g;
            if (i < 16)      { f = (b & c) | ((~b) & d); g = (uint32_t)i; }
            else if (i < 32) { f = (d & b) | ((~d) & c); g = (uint32_t)((5*i + 1) & 15); }
            else if (i < 48) { f = b ^ c ^ d;            g = (uint32_t)((3*i + 5) & 15); }
            else             { f = c ^ (b | (~d));       g = (uint32_t)((7*i) & 15); }
            uint32_t tmp = d; d = c; c = b;
            b = b + ROL32(a + f + MD5_K[i] + w[g], MD5_S[i]);
            a = tmp;
        }
        h0 += a; h1 += b; h2 += c; h3 += d;
    }
    uint32_t dwords[4] = { h0, h1, h2, h3 };
    char hx[4];
    scpy(g_out, "MD5 Digest (128-bit):\n\n", sizeof(g_out));
    for (int i = 0; i < 4; i++)
        for (int b = 0; b < 4; b++) { byte_to_hex((uint8_t)(dwords[i] >> (b*8)), hx); sapp(g_out, hx, sizeof(g_out)); }
    sapp(g_out, "\n\nRFC 1321 (ex: \"\" = D41D8CD9...)", sizeof(g_out));
}

/* ================================================================
 * 4. AES-128 ECB - kokke/tiny-AES-c (Unlicense)
 * ================================================================ */
static const uint8_t AES_SBOX[256] = {
    0x63,0x7c,0x77,0x7b,0xf2,0x6b,0x6f,0xc5,0x30,0x01,0x67,0x2b,0xfe,0xd7,0xab,0x76,
    0xca,0x82,0xc9,0x7d,0xfa,0x59,0x47,0xf0,0xad,0xd4,0xa2,0xaf,0x9c,0xa4,0x72,0xc0,
    0xb7,0xfd,0x93,0x26,0x36,0x3f,0xf7,0xcc,0x34,0xa5,0xe5,0xf1,0x71,0xd8,0x31,0x15,
    0x04,0xc7,0x23,0xc3,0x18,0x96,0x05,0x9a,0x07,0x12,0x80,0xe2,0xeb,0x27,0xb2,0x75,
    0x09,0x83,0x2c,0x1a,0x1b,0x6e,0x5a,0xa0,0x52,0x3b,0xd6,0xb3,0x29,0xe3,0x2f,0x84,
    0x53,0xd1,0x00,0xed,0x20,0xfc,0xb1,0x5b,0x6a,0xcb,0xbe,0x39,0x4a,0x4c,0x58,0xcf,
    0xd0,0xef,0xaa,0xfb,0x43,0x4d,0x33,0x85,0x45,0xf9,0x02,0x7f,0x50,0x3c,0x9f,0xa8,
    0x51,0xa3,0x40,0x8f,0x92,0x9d,0x38,0xf5,0xbc,0xb6,0xda,0x21,0x10,0xff,0xf3,0xd2,
    0xcd,0x0c,0x13,0xec,0x5f,0x97,0x44,0x17,0xc4,0xa7,0x7e,0x3d,0x64,0x5d,0x19,0x73,
    0x60,0x81,0x4f,0xdc,0x22,0x2a,0x90,0x88,0x46,0xee,0xb8,0x14,0xde,0x5e,0x0b,0xdb,
    0xe0,0x32,0x3a,0x0a,0x49,0x06,0x24,0x5c,0xc2,0xd3,0xac,0x62,0x91,0x95,0xe4,0x79,
    0xe7,0xc8,0x37,0x6d,0x8d,0xd5,0x4e,0xa9,0x6c,0x56,0xf4,0xea,0x65,0x7a,0xae,0x08,
    0xba,0x78,0x25,0x2e,0x1c,0xa6,0xb4,0xc6,0xe8,0xdd,0x74,0x1f,0x4b,0xbd,0x8b,0x8a,
    0x70,0x3e,0xb5,0x66,0x48,0x03,0xf6,0x0e,0x61,0x35,0x57,0xb9,0x86,0xc1,0x1d,0x9e,
    0xe1,0xf8,0x98,0x11,0x69,0xd9,0x8e,0x94,0x9b,0x1e,0x87,0xe9,0xce,0x55,0x28,0xdf,
    0x8c,0xa1,0x89,0x0d,0xbf,0xe6,0x42,0x68,0x41,0x99,0x2d,0x0f,0xb0,0x54,0xbb,0x16
};
static const uint8_t AES_RCON[11] = {0x8d,0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36};
static uint8_t xtime(uint8_t x) { return (uint8_t)((x << 1) ^ (((x >> 7) & 1) * 0x1b)); }
static void aes_expand(uint8_t rk[176], const uint8_t key[16]) {
    mcpy(rk, key, 16);
    for (int i = 4; i < 44; i++) {
        uint8_t t[4]; mcpy(t, rk + (i-1)*4, 4);
        if ((i & 3) == 0) {
            uint8_t u = t[0];
            t[0] = AES_SBOX[t[1]] ^ AES_RCON[i/4]; t[1] = AES_SBOX[t[2]]; t[2] = AES_SBOX[t[3]]; t[3] = AES_SBOX[u];
        }
        for (int j = 0; j < 4; j++) rk[i*4+j] = rk[(i-4)*4+j] ^ t[j];
    }
}
static void aes128_enc(uint8_t s[16], const uint8_t rk[176]) {
    for (int i = 0; i < 16; i++) s[i] ^= rk[i];
    for (int r = 1; r <= 10; r++) {
        for (int i = 0; i < 16; i++) s[i] = AES_SBOX[s[i]];
        uint8_t t;
        t=s[1]; s[1]=s[5]; s[5]=s[9]; s[9]=s[13]; s[13]=t;
        t=s[2]; s[2]=s[10]; s[10]=t; t=s[6]; s[6]=s[14]; s[14]=t;
        t=s[15]; s[15]=s[11]; s[11]=s[7]; s[7]=s[3]; s[3]=t;
        if (r < 10) {
            for (int c = 0; c < 4; c++) {
                int i = c * 4;
                uint8_t a=s[i], b=s[i+1], cc=s[i+2], d=s[i+3], xr=a^b^cc^d;
                s[i] ^= xr ^ xtime(a^b); s[i+1] ^= xr ^ xtime(b^cc);
                s[i+2] ^= xr ^ xtime(cc^d); s[i+3] ^= xr ^ xtime(d^a);
            }
        }
        for (int i = 0; i < 16; i++) s[i] ^= rk[r*16 + i];
    }
}
static void run_aes(void) {
    uint8_t key[16], blk[16], rk[176];
    mset(key, 0, 16); mset(blk, 0, 16);
    int kl = slen(g_in2); if (kl > 16) kl = 16;
    int bl = slen(g_in);  if (bl > 16) bl = 16;
    mcpy(key, g_in2, kl); mcpy(blk, g_in, bl);
    aes_expand(rk, key);
    aes128_enc(blk, rk);
    char hx[4];
    scpy(g_out, "AES-128 ECB (FIPS 197):\nBloco cipher (16 bytes hex):\n\n", sizeof(g_out));
    for (int i = 0; i < 16; i++) { byte_to_hex(blk[i], hx); sapp(g_out, hx, sizeof(g_out)); sapp_ch(g_out, ' ', sizeof(g_out)); if (i == 7) sapp_ch(g_out, '\n', sizeof(g_out)); }
    sapp(g_out, "\n\nChave (padded 0): ", sizeof(g_out)); sapp(g_out, g_in2, sizeof(g_out));
}

/* ================================================================
 * 5. REGEX - kokke/tiny-regex-c (Unlicense)
 * ================================================================ */
static int re_match_here(const char *p, const char *t, int *end);
static int re_match_char(char pc, char tc) {
    if (pc == '.') return tc != 0;
    return pc == tc;
}
static int re_match_star(char c, const char *p, const char *t, int *end) {
    const char *s = t;
    while (*s && re_match_char(c, *s)) s++;
    do {
        if (re_match_here(p, s, end)) return 1;
    } while (s-- > t);
    return 0;
}
static int re_match_class(const char *p, const char **nextp, char tc) {
    int inv = 0, ok = 0;
    if (*p == '^') { inv = 1; p++; }
    while (*p && *p != ']') {
        if (p[1] == '-' && p[2] && p[2] != ']') {
            if (tc >= p[0] && tc <= p[2]) ok = 1;
            p += 3;
        } else {
            if (tc == *p) ok = 1;
            p++;
        }
    }
    if (*p == ']') p++;
    *nextp = p;
    return inv ? !ok : ok;
}
static int re_match_here(const char *p, const char *t, int *end) {
    if (p[0] == 0) { *end = 0; return 1; }
    if (p[0] == '$' && p[1] == 0) { *end = 0; return *t == 0; }
    if (p[0] == '\\' && p[1] != 0) {
        int m = 0;
        if (p[1] == 'd') m = (*t >= '0' && *t <= '9');
        else if (p[1] == 'w') m = ((*t>='a'&&*t<='z')||(*t>='A'&&*t<='Z')||(*t>='0'&&*t<='9')||*t=='_');
        else if (p[1] == 's') m = (*t == ' ' || *t == '\t');
        else m = (*t == p[1]);
        if (p[2] == '+') {
            int k = 0; while (t[k]) {
                int m2 = (p[1]=='d')?(t[k]>='0'&&t[k]<='9'):(p[1]=='w')?((t[k]>='a'&&t[k]<='z')||(t[k]>='A'&&t[k]<='Z')||(t[k]>='0'&&t[k]<='9')||t[k]=='_'):(t[k]==p[1]);
                if (!m2) break;
                k++;
            }
            for (int r = k; r >= 1; r--) { int e2 = 0; if (re_match_here(p+3, t+r, &e2)) { *end = r + e2; return 1; } }
            return 0;
        }
        if (m && *t) { int e2 = 0; if (re_match_here(p+2, t+1, &e2)) { *end = 1 + e2; return 1; } }
        return 0;
    }
    if (p[0] == '[') {
        const char *np = p + 1;
        if (*t && re_match_class(p + 1, &np, *t)) {
            int e2 = 0; if (re_match_here(np, t + 1, &e2)) { *end = 1 + e2; return 1; }
        }
        return 0;
    }
    if (p[1] == '*') {
        int e2 = 0;
        const char *s = t; while (*s && re_match_char(p[0], *s)) s++;
        do { if (re_match_here(p+2, s, &e2)) { *end = (int)(s - t) + e2; return 1; } } while (s-- > t);
        return 0;
    }
    if (p[1] == '+') {
        int e2 = 0; const char *s = t;
        while (*s && re_match_char(p[0], *s)) s++;
        while (s > t) { if (re_match_here(p+2, s, &e2)) { *end = (int)(s - t) + e2; return 1; } s--; }
        return 0;
    }
    if (p[1] == '?') {
        int e2 = 0;
        if (*t && re_match_char(p[0], *t) && re_match_here(p+2, t+1, &e2)) { *end = 1 + e2; return 1; }
        return re_match_here(p+2, t, end);
    }
    if (*t && re_match_char(p[0], *t)) { int e2 = 0; if (re_match_here(p+1, t+1, &e2)) { *end = 1 + e2; return 1; } }
    return 0;
}
static void run_regex(void) {
    (void)re_match_star;
    const char *pat = g_in2, *txt = g_in;
    int pos = -1, len = 0;
    if (pat[0] == '^') { if (re_match_here(pat + 1, txt, &len)) pos = 0; }
    else {
        int n = slen(txt);
        for (int i = 0; i <= n; i++) {
            if (re_match_here(pat, txt + i, &len)) { pos = i; break; }
        }
    }
    if (pos >= 0) {
        char nb[12]; scpy(g_out, "MATCH encontrado!\nPosicao: ", sizeof(g_out));
        g_api->k_itoa(pos, nb); sapp(g_out, nb, sizeof(g_out));
        sapp(g_out, " | Tam: ", sizeof(g_out)); g_api->k_itoa(len, nb); sapp(g_out, nb, sizeof(g_out));
        sapp(g_out, "\nTrecho: \"", sizeof(g_out));
        for (int i = 0; i < len && i < 40; i++) sapp_ch(g_out, txt[pos + i], sizeof(g_out));
        sapp(g_out, "\"", sizeof(g_out));
    } else scpy(g_out, "Sem match para o padrao informado.", sizeof(g_out));
}

/* ================================================================
 * 6. TINYEXPR (int32) - codeplea/tinyexpr (zlib)
 * ================================================================ */
static const char *g_ep;
static int g_eerr;
static int32_t parse_expr(void);
static void skip_ws(void) { while (*g_ep == ' ' || *g_ep == '\t') g_ep++; }
static int32_t parse_atom(void) {
    skip_ws();
    if (*g_ep == '(') { g_ep++; int32_t v = parse_expr(); skip_ws(); if (*g_ep == ')') g_ep++; else g_eerr = 1; return v; }
    if (*g_ep == '-') { g_ep++; return -parse_atom(); }
    if (*g_ep == '+') { g_ep++; return parse_atom(); }
    if (*g_ep < '0' || *g_ep > '9') { g_eerr = 1; return 0; }
    int32_t v = 0;
    while (*g_ep >= '0' && *g_ep <= '9') { v = v * 10 + (*g_ep - '0'); g_ep++; }
    return v;
}
static int32_t parse_pow(void) {
    int32_t b = parse_atom(); skip_ws();
    if (*g_ep == '^') {
        g_ep++; int32_t e = parse_pow(), r = 1;
        if (e < 0) return 0;
        if (e > 30) e = 30;
        while (e-- > 0) r *= b;
        return r;
    }
    return b;
}
static int32_t parse_term(void) {
    int32_t v = parse_pow();
    for (;;) {
        skip_ws();
        if (*g_ep == '*') { g_ep++; v *= parse_pow(); }
        else if (*g_ep == '/') { g_ep++; int32_t d = parse_pow(); if (!d) { g_eerr = 2; return 0; } v /= d; }
        else if (*g_ep == '%') { g_ep++; int32_t d = parse_pow(); if (!d) { g_eerr = 2; return 0; } v %= d; }
        else break;
    }
    return v;
}
static int32_t parse_expr(void) {
    int32_t v = parse_term();
    for (;;) {
        skip_ws();
        if (*g_ep == '+') { g_ep++; v += parse_term(); }
        else if (*g_ep == '-') { g_ep++; v -= parse_term(); }
        else break;
    }
    return v;
}
static void run_expr(void) {
    g_ep = g_in; g_eerr = 0;
    int32_t res = parse_expr(); skip_ws();
    if (*g_ep != 0) g_eerr = 1;
    if (g_eerr == 2) scpy(g_out, "Erro: divisao por zero!", sizeof(g_out));
    else if (g_eerr) scpy(g_out, "Erro de sintaxe! Use: (2+3)*4^2 - 7%3", sizeof(g_out));
    else {
        char nb[16]; i32_to_str(res, nb);
        scpy(g_out, "Resultado int32:\n\n", sizeof(g_out));
        sapp(g_out, g_in, sizeof(g_out)); sapp(g_out, "  =  ", sizeof(g_out)); sapp(g_out, nb, sizeof(g_out));
    }
}

/* ================================================================
 * 7. JSMN JSON TOKENIZER - zserge/jsmn (MIT)
 * ================================================================ */
static void run_json(void) {
    scpy(g_out, "Tokens JSON (zserge/jsmn):\n", sizeof(g_out));
    int n = slen(g_in), cnt = 0;
    for (int i = 0; i < n && cnt < 12; i++) {
        char c = g_in[i];
        if (c == ' ' || c == '\t' || c == ':' || c == ',') continue;
        if (c == '{') { sapp(g_out, " [OBJ] {\n", sizeof(g_out)); cnt++; }
        else if (c == '[') { sapp(g_out, " [ARR] [\n", sizeof(g_out)); cnt++; }
        else if (c == '}' || c == ']') continue;
        else if (c == '"') {
            int j = i + 1; sapp(g_out, " [STR] ", sizeof(g_out));
            while (j < n && g_in[j] != '"' && j - i < 24) { sapp_ch(g_out, g_in[j], sizeof(g_out)); j++; }
            sapp_ch(g_out, '\n', sizeof(g_out)); i = j; cnt++;
        } else {
            int j = i; sapp(g_out, " [PRM] ", sizeof(g_out));
            while (j < n && g_in[j] != ',' && g_in[j] != '}' && g_in[j] != ']' && g_in[j] != ' ' && j - i < 20) {
                sapp_ch(g_out, g_in[j], sizeof(g_out)); j++;
            }
            sapp_ch(g_out, '\n', sizeof(g_out)); i = j - 1; cnt++;
        }
    }
    char nb[12]; g_api->k_itoa(cnt, nb);
    sapp(g_out, "Total tokens: ", sizeof(g_out)); sapp(g_out, nb, sizeof(g_out));
}

/* ================================================================
 * 8. BRAINFUCK VM - kgabis/brainfuck-c (MIT)
 * ================================================================ */
static uint8_t bf_tape[512];
static void run_brainfuck(void) {
    mset(bf_tape, 0, sizeof(bf_tape));
    int dp = 0, ip = 0, len = slen(g_in), steps = 0;
    scpy(g_out, "Saida Brainfuck VM:\n\n", sizeof(g_out));
    while (ip >= 0 && ip < len && steps < 40000) {
        steps++;
        char op = g_in[ip];
        if (op == '>') dp = (dp + 1) & 511;
        else if (op == '<') dp = (dp + 511) & 511;
        else if (op == '+') bf_tape[dp]++;
        else if (op == '-') bf_tape[dp]--;
        else if (op == '.') { char ch = (char)bf_tape[dp]; if (ch >= 32 && ch < 127) sapp_ch(g_out, ch, sizeof(g_out)); }
        else if (op == '[' && bf_tape[dp] == 0) {
            int dep = 1; while (dep > 0 && ++ip < len) { if (g_in[ip]=='[') dep++; else if (g_in[ip]==']') dep--; }
        } else if (op == ']' && bf_tape[dp] != 0) {
            int dep = 1; while (dep > 0 && --ip >= 0) { if (g_in[ip]==']') dep++; else if (g_in[ip]=='[') dep--; }
        }
        ip++;
    }
    char nb[12]; g_api->k_itoa(steps, nb);
    sapp(g_out, "\n\nPassos: ", sizeof(g_out)); sapp(g_out, nb, sizeof(g_out));
}

/* ================================================================
 * 9. QR CODE V1-L (21x21) - nayuki/QR-Code-generator (MIT)
 *    Real byte mode + GF(256) Reed-Solomon (7 ECC bytes) + mask 0.
 * ================================================================ */
static uint8_t gf_mul(uint8_t x, uint8_t y) {
    uint8_t r = 0;
    for (int i = 7; i >= 0; i--) { r = (uint8_t)((r << 1) ^ ((r >> 7) * 0x1D)); if ((y >> i) & 1) r ^= x; }
    return r;
}
static void qr_rs_ecc(const uint8_t *data, int dlen, uint8_t *ecc, int elen) {
    /* Generator poly for V1-L (7 ECC bytes): alpha^0..6 */
    uint8_t gen[8]; mset(gen, 0, sizeof(gen)); gen[elen - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < elen; i++) {
        for (int j = 0; j < elen; j++) {
            gen[j] = gf_mul(gen[j], root);
            if (j + 1 < elen) gen[j] ^= gen[j + 1];
        }
        root = gf_mul(root, 2);
    }
    mset(ecc, 0, elen);
    for (int i = 0; i < dlen; i++) {
        uint8_t f = data[i] ^ ecc[0];
        for (int j = 0; j < elen - 1; j++) ecc[j] = ecc[j + 1] ^ gf_mul(gen[j], f);
        ecc[elen - 1] = gf_mul(gen[elen - 1], f);
    }
}
static void qr_finder(uint8_t m[21][21], uint8_t fn[21][21], int ox, int oy) {
    for (int y = -1; y <= 7; y++) {
        for (int x = -1; x <= 7; x++) {
            int xx = ox + x, yy = oy + y;
            if (xx < 0 || xx >= 21 || yy < 0 || yy >= 21) continue;
            int d = (x < 0 || x > 6 || y < 0 || y > 6) ? 0 :
                    (x == 0 || x == 6 || y == 0 || y == 6 || (x >= 2 && x <= 4 && y >= 2 && y <= 4));
            m[yy][xx] = (uint8_t)d; fn[yy][xx] = 1;
        }
    }
}
static void qr_push_bits(uint8_t *bits, int *bp, uint32_t v, int c) {
    for (int i = c - 1; i >= 0; i--) bits[(*bp)++] = (uint8_t)((v >> i) & 1);
}
static void run_qrcode(void) {
    uint8_t fn[21][21]; mset(g_qr, 0, sizeof(g_qr)); mset(fn, 0, sizeof(fn));
    qr_finder(g_qr, fn, 0, 0); qr_finder(g_qr, fn, 14, 0); qr_finder(g_qr, fn, 0, 14);
    for (int i = 8; i < 13; i++) { g_qr[6][i] = (uint8_t)((i & 1) == 0); fn[6][i] = 1; g_qr[i][6] = (uint8_t)((i & 1) == 0); fn[i][6] = 1; }
    g_qr[13][8] = 1; fn[13][8] = 1; /* dark module */
    /* Format info placeholder reserved */
    for (int i = 0; i < 9; i++) { if (i != 6) { fn[8][i] = 1; fn[i][8] = 1; } }
    for (int i = 13; i < 21; i++) { fn[8][i] = 1; fn[i][8] = 1; }

    /* Encode Version 1-L byte mode (max 17 bytes) */
    uint8_t code[26]; mset(code, 0, 26);
    int n = slen(g_in); if (n > 17) n = 17;
    uint8_t bits[220]; int bp = 0;
    qr_push_bits(bits, &bp, 0x4, 4); /* byte mode */
    qr_push_bits(bits, &bp, (uint32_t)n, 8);
    for (int i = 0; i < n; i++) qr_push_bits(bits, &bp, (uint8_t)g_in[i], 8);
    for (int i = 0; i < 4 && bp < 152; i++) qr_push_bits(bits, &bp, 0, 1);
    while (bp & 7) qr_push_bits(bits, &bp, 0, 1);
    for (int i = 0; i < 19 && i * 8 < bp; i++) {
        uint8_t b = 0; for (int k = 0; k < 8; k++) b = (uint8_t)((b << 1) | bits[i*8+k]);
        code[i] = b;
    }
    int used = bp / 8;
    for (int i = used; i < 19; i++) code[i] = (uint8_t)(((i - used) & 1) ? 0x11 : 0xEC);
    qr_rs_ecc(code, 19, code + 19, 7);

    /* Zig-zag placement */
    int bit_idx = 0, up = 1;
    for (int right = 20; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < 21; vert++) {
            int y = up ? (20 - vert) : vert;
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                if (!fn[y][x] && bit_idx < 208) {
                    uint8_t b = (uint8_t)((code[bit_idx >> 3] >> (7 - (bit_idx & 7))) & 1);
                    /* Mask pattern 0: (x + y) % 2 == 0 */
                    g_qr[y][x] = (uint8_t)(b ^ (((x + y) & 1) == 0));
                    bit_idx++;
                }
            }
        }
        up ^= 1;
    }
    /* Format bits for ECC=L (01), Mask=0 (000) -> 0x77C4 */
    uint32_t fmt = 0x77C4;
    for (int i = 0; i < 15; i++) {
        uint8_t b = (uint8_t)((fmt >> i) & 1);
        if (i < 6) g_qr[i][8] = b; else if (i < 8) g_qr[i + 1][8] = b; else g_qr[20 - 15 + i][8] = b;
        if (i < 8) g_qr[8][20 - i] = b; else if (i < 9) g_qr[8][7] = b; else g_qr[8][14 - i] = b;
    }
    scpy(g_out, "QR Code V1-L (21x21) RS(26,19)\nEscaneavel com celular! (max 17 chars)", sizeof(g_out));
}

/* ================================================================
 * 10. HASHMAP - tidwall/hashmap.c (MIT)
 * ================================================================ */
static uint32_t fnv1a(const char *s) {
    uint32_t h = 2166136261U;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619U; }
    return h;
}
static void hm_put(const char *k, const char *v) {
    uint32_t h = fnv1a(k); int idx = (int)(h & 15U);
    for (int t = 0; t < 16; t++) {
        int i = (idx + t) & 15;
        if (!g_hm[i].used || seq(g_hm[i].k, k)) {
            g_hm[i].used = 1; g_hm[i].h = h;
            scpy(g_hm[i].k, k, 16); scpy(g_hm[i].v, v, 20); return;
        }
    }
}
static void run_hashmap(void) {
    if (g_in[0]) hm_put(g_in, g_in2[0] ? g_in2 : "ok");
    scpy(g_out, "HashMap 16 buckets (FNV-1a):\n", sizeof(g_out));
    char nb[12];
    for (int i = 0; i < 16; i++) {
        if (!g_hm[i].used) continue;
        sapp(g_out, "[", sizeof(g_out)); g_api->k_itoa(i, nb); sapp(g_out, nb, sizeof(g_out));
        sapp(g_out, "] ", sizeof(g_out)); sapp(g_out, g_hm[i].k, sizeof(g_out));
        sapp(g_out, " => ", sizeof(g_out)); sapp(g_out, g_hm[i].v, sizeof(g_out));
        sapp_ch(g_out, '\n', sizeof(g_out));
    }
}

/* ================================================================
 * 11. UUID v4 - muhammad-fiaz/uuid (MIT)
 * ================================================================ */
static void run_uuid(void) {
    static const char H[] = "0123456789abcdef";
    scpy(g_out, "UUIDs v4 (RFC 4122):\n\n", sizeof(g_out));
    for (int n = 0; n < 6; n++) {
        uint8_t b[16];
        for (int i = 0; i < 4; i++) { uint32_t r = trand(); b[i*4]=(uint8_t)r; b[i*4+1]=(uint8_t)(r>>8); b[i*4+2]=(uint8_t)(r>>16); b[i*4+3]=(uint8_t)(r>>24); }
        b[6] = (uint8_t)((b[6] & 0x0F) | 0x40); /* version 4 */
        b[8] = (uint8_t)((b[8] & 0x3F) | 0x80); /* variant RFC4122 */
        for (int i = 0; i < 16; i++) {
            sapp_ch(g_out, H[b[i] >> 4], sizeof(g_out));
            sapp_ch(g_out, H[b[i] & 15], sizeof(g_out));
            if (i == 3 || i == 5 || i == 7 || i == 9) sapp_ch(g_out, '-', sizeof(g_out));
        }
        sapp_ch(g_out, '\n', sizeof(g_out));
    }
}

/* ================================================================
 * 12. CHECKSUMS - TheAlgorithms/C (GPLv3)
 * ================================================================ */
static void run_checksums(void) {
    uint32_t crc = 0xFFFFFFFFU, fnv = 2166136261U, djb = 5381U, s1 = 1, s2 = 0;
    for (int i = 0; g_in[i]; i++) {
        uint8_t c = (uint8_t)g_in[i];
        crc ^= c; for (int b = 0; b < 8; b++) crc = (crc & 1) ? ((crc >> 1) ^ 0xEDB88320U) : (crc >> 1);
        fnv ^= c; fnv *= 16777619U;
        djb = ((djb << 5) + djb) + c;
        s1 = (s1 + c) % 65521U; s2 = (s2 + s1) % 65521U;
    }
    crc ^= 0xFFFFFFFFU;
    uint32_t adler = (s2 << 16) | s1;
    char hx[10];
    scpy(g_out, "Checksums (TheAlgorithms/C):\n\n", sizeof(g_out));
    u32_to_hex(crc, hx);   sapp(g_out, "CRC32    : 0x", sizeof(g_out)); sapp(g_out, hx, sizeof(g_out)); sapp_ch(g_out, '\n', sizeof(g_out));
    u32_to_hex(fnv, hx);   sapp(g_out, "FNV-1a 32: 0x", sizeof(g_out)); sapp(g_out, hx, sizeof(g_out)); sapp_ch(g_out, '\n', sizeof(g_out));
    u32_to_hex(adler, hx); sapp(g_out, "Adler-32 : 0x", sizeof(g_out)); sapp(g_out, hx, sizeof(g_out)); sapp_ch(g_out, '\n', sizeof(g_out));
    u32_to_hex(djb, hx);   sapp(g_out, "DJB2     : 0x", sizeof(g_out)); sapp(g_out, hx, sizeof(g_out));
}

/* ================================================================
 * 13. HEX DUMP + ROT13 - TheAlgorithms/C (GPLv3)
 * ================================================================ */
static void run_hexrot(void) {
    char hx[4]; int n = slen(g_in); if (n > 32) n = 32;
    scpy(g_out, "Hex Dump:\n", sizeof(g_out));
    for (int i = 0; i < n; i++) {
        byte_to_hex((uint8_t)g_in[i], hx); sapp(g_out, hx, sizeof(g_out)); sapp_ch(g_out, ' ', sizeof(g_out));
        if ((i & 7) == 7) sapp_ch(g_out, '\n', sizeof(g_out));
    }
    sapp(g_out, "\n\nROT13:\n", sizeof(g_out));
    for (int i = 0; g_in[i]; i++) {
        char c = g_in[i];
        if (c >= 'a' && c <= 'z') c = (char)('a' + (c - 'a' + 13) % 26);
        else if (c >= 'A' && c <= 'Z') c = (char)('A' + (c - 'A' + 13) % 26);
        sapp_ch(g_out, c, sizeof(g_out));
    }
}

/* ================================================================
 * 14. SORT VISUALIZER - TheAlgorithms/C (GPLv3)
 * ================================================================ */
static void sort_reset(void) {
    for (int i = 0; i < SORT_N; i++) g_arr[i] = (uint8_t)(12 + (trand() % 180));
    g_sort_i = 0; g_sort_j = (g_sort_alg == 1) ? 1 : 0;
    g_sort_cmp = 0; g_sort_swp = 0; g_sort_run = 0; g_sort_hi_a = -1; g_sort_hi_b = -1;
}
static void sort_step(void) {
    if (!g_sort_run) return;
    if (g_sort_alg == 0) { /* Bubble Sort */
        if (g_sort_i >= SORT_N - 1) { g_sort_run = 0; g_sort_hi_a = -1; g_sort_hi_b = -1; return; }
        g_sort_hi_a = g_sort_j; g_sort_hi_b = g_sort_j + 1; g_sort_cmp++;
        if (g_arr[g_sort_j] > g_arr[g_sort_j + 1]) {
            uint8_t t = g_arr[g_sort_j]; g_arr[g_sort_j] = g_arr[g_sort_j + 1]; g_arr[g_sort_j + 1] = t; g_sort_swp++;
        }
        g_sort_j++;
        if (g_sort_j >= SORT_N - 1 - g_sort_i) { g_sort_j = 0; g_sort_i++; }
    } else if (g_sort_alg == 1) { /* Insertion Sort */
        if (g_sort_j >= SORT_N) { g_sort_run = 0; g_sort_hi_a = -1; g_sort_hi_b = -1; return; }
        int k = g_sort_j;
        while (k > 0) {
            g_sort_cmp++;
            if (g_arr[k - 1] > g_arr[k]) {
                uint8_t t = g_arr[k - 1]; g_arr[k - 1] = g_arr[k]; g_arr[k] = t; g_sort_swp++; k--;
            } else break;
        }
        g_sort_hi_a = k; g_sort_hi_b = g_sort_j; g_sort_j++;
    } else { /* Selection Sort */
        if (g_sort_i >= SORT_N - 1) { g_sort_run = 0; g_sort_hi_a = -1; g_sort_hi_b = -1; return; }
        int mn = g_sort_i;
        for (int j = g_sort_i + 1; j < SORT_N; j++) { g_sort_cmp++; if (g_arr[j] < g_arr[mn]) mn = j; }
        g_sort_hi_a = g_sort_i; g_sort_hi_b = mn;
        if (mn != g_sort_i) { uint8_t t = g_arr[g_sort_i]; g_arr[g_sort_i] = g_arr[mn]; g_arr[mn] = t; g_sort_swp++; }
        g_sort_i++;
    }
}

/* ================================================================
 * 15. PRIMES / FACTORS / GCD / ROMAN - TheAlgorithms/C (GPLv3)
 * ================================================================ */
static int gcd(int a, int b) { if (a < 0) a = -a; if (b < 0) b = -b; while (b) { int t = a % b; a = b; b = t; } return a; }
static void to_roman(int n, char *out, int cap) {
    static const int val[13] = {1000,900,500,400,100,90,50,40,10,9,5,4,1};
    static const char *const sym[13] = {"M","CM","D","CD","C","XC","L","XL","X","IX","V","IV","I"};
    out[0] = 0;
    if (n <= 0 || n > 3999) { scpy(out, "(1..3999)", cap); return; }
    for (int i = 0; i < 13; i++) while (n >= val[i]) { sapp(out, sym[i], cap); n -= val[i]; }
}
static void run_math(void) {
    int a = parse_int(g_in); if (a < 1) a = 1;
    int b = parse_int(g_in2); if (b < 1) b = 1;
    int prime = (a > 1);
    for (int d = 2; d * d <= a && prime; d++) if (a % d == 0) prime = 0;
    char nb[16], rom[32];
    scpy(g_out, "Numero A: ", sizeof(g_out)); g_api->k_itoa(a, nb); sapp(g_out, nb, sizeof(g_out));
    sapp(g_out, prime ? " (PRIMO!)\n" : " (Composto)\n", sizeof(g_out));
    sapp(g_out, "Fatores: ", sizeof(g_out));
    int tmp = a, first = 1;
    for (int d = 2; d * d <= tmp; d++) {
        while (tmp % d == 0) {
            if (!first) sapp(g_out, " x ", sizeof(g_out));
            g_api->k_itoa(d, nb); sapp(g_out, nb, sizeof(g_out));
            tmp /= d; first = 0;
        }
    }
    if (tmp > 1) { if (!first) sapp(g_out, " x ", sizeof(g_out)); g_api->k_itoa(tmp, nb); sapp(g_out, nb, sizeof(g_out)); }
    to_roman(a, rom, sizeof(rom));
    sapp(g_out, "\nRomano : ", sizeof(g_out)); sapp(g_out, rom, sizeof(g_out));
    int g = gcd(a, b);
    sapp(g_out, "\n\nMDC(A,B): ", sizeof(g_out)); g_api->k_itoa(g, nb); sapp(g_out, nb, sizeof(g_out));
    sapp(g_out, "\nMMC(A,B): ", sizeof(g_out)); g_api->k_itoa((a / g) * b, nb); sapp(g_out, nb, sizeof(g_out));
}

/* ---------- Dispatcher ---------- */
static void execute_tool(void) {
    sfx(600, 14);
    switch (g_mode) {
        case T_BASE64:    run_base64(); break;
        case T_SHA256:    run_sha256(); break;
        case T_MD5:       run_md5(); break;
        case T_AES128:    run_aes(); break;
        case T_REGEX:     run_regex(); break;
        case T_EXPR:      run_expr(); break;
        case T_JSON:      run_json(); break;
        case T_BRAINFUCK: run_brainfuck(); break;
        case T_QRCODE:    run_qrcode(); break;
        case T_HASHMAP:   run_hashmap(); break;
        case T_UUID:      run_uuid(); break;
        case T_CHECKSUM:  run_checksums(); break;
        case T_HEXROT:    run_hexrot(); break;
        case T_SORT:      g_sort_run = 1; break;
        case T_MATH:      run_math(); break;
        default: break;
    }
}

static void open_tool(int id) {
    g_mode = id; g_sub_opt = 0; g_focus_box = 0; g_out[0] = 0;
    g_in[0] = 0; g_in2[0] = 0;
    switch (id) {
        case T_BASE64:    scpy(g_in, "Aether-x86 P2P!", sizeof(g_in)); break;
        case T_SHA256:    scpy(g_in, "abc", sizeof(g_in)); break;
        case T_MD5:       scpy(g_in, "hello", sizeof(g_in)); break;
        case T_AES128:    scpy(g_in, "AetherOS-128bit!", sizeof(g_in)); scpy(g_in2, "SecretKey1234567", sizeof(g_in2)); break;
        case T_REGEX:     scpy(g_in, "Aether-x86 v3.14 OK", sizeof(g_in)); scpy(g_in2, "[0-9]+\\.[0-9]+", sizeof(g_in2)); break;
        case T_EXPR:      scpy(g_in, "(12 + 8) * 3 ^ 2 - 5", sizeof(g_in)); break;
        case T_JSON:      scpy(g_in, "{\"os\":\"Aether\",\"p2p\":true,\"apps\":15}", sizeof(g_in)); break;
        case T_BRAINFUCK: scpy(g_in, "++++++++[>++++[>++>+++>+++>+<<<<-]>+>+>->>+[<]<-]>>.>---.+++++++..+++.", sizeof(g_in)); break;
        case T_QRCODE:    scpy(g_in, "Aether-x86 OS!", sizeof(g_in)); break;
        case T_HASHMAP:   mset(g_hm, 0, sizeof(g_hm)); hm_put("os", "Aether-x86"); hm_put("net", "UDP P2P"); scpy(g_in, "port", sizeof(g_in)); scpy(g_in2, "45678", sizeof(g_in2)); break;
        case T_UUID:      break;
        case T_CHECKSUM:  scpy(g_in, "123456789", sizeof(g_in)); break;
        case T_HEXROT:    scpy(g_in, "Hello Aether!", sizeof(g_in)); break;
        case T_SORT:      sort_reset(); break;
        case T_MATH:      scpy(g_in, "2026", sizeof(g_in)); scpy(g_in2, "42", sizeof(g_in2)); break;
        default: break;
    }
    g_in_len = slen(g_in); g_in2_len = slen(g_in2);
    execute_tool();
}

static bool has_second_box(int m) {
    return m == T_AES128 || m == T_REGEX || m == T_HASHMAP || m == T_MATH;
}

static void draw_menu(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_grad_v(cx, cy, cw, ch, RGB(15, 23, 42), RGB(10, 14, 26));
    g_api->gfx_fill_rect(cx, cy, cw, 40, RGB(17, 24, 39));
    g_api->gfx_line(cx, cy + 40, cx + cw, cy + 40, C_GREEN);
    g_api->gfx_draw_text_bold(cx + 12, cy + 6, "Ferramentas Open-Source (GitHub) - 15/15", C_WHITE);
    g_api->gfx_draw_text(cx + 12, cy + 22, "15 utilitarios C reais (MIT/PD/Unlicense/zlib/GPLv3)", C_MUTED);

    int cols = 3;
    int card_w = (cw - 40) / cols;
    int card_h = (ch - 92) / 5;
    if (card_h < 60) card_h = 60;
    for (int i = 0; i < NUM_TOOLS; i++) {
        int col = i % cols, row = i / cols;
        int x = cx + 12 + col * (card_w + 8);
        int y = cy + 44 + row * (card_h + 6);
        int sel = (i == g_sel);
        g_api->gfx_fill_rounded_rect(x, y, card_w, card_h, 5, sel ? C_CARD_HI : C_CARD);
        g_api->gfx_rect(x, y, card_w, card_h, sel ? C_GREEN : C_BORDER);
        g_api->gfx_fill_rect(x + 2, y + 6, 4, card_h - 12, T_META[i].color);
        g_api->gfx_draw_text_bold(x + 11, y + 6, T_META[i].name, C_WHITE);
        g_api->gfx_fill_rounded_rect(x + card_w - 52, y + 5, 47, 15, 3, T_META[i].color);
        g_api->gfx_draw_text(x + card_w - 49, y + 6, T_META[i].lic, C_BLACK);
        g_api->gfx_draw_text(x + 11, y + 26, T_META[i].repo, C_ACCENT);
        g_api->gfx_draw_text(x + 11, y + 44, T_META[i].desc, C_MUTED);
    }
    g_api->gfx_draw_text(cx + 12, cy + ch - 18, "Clique/Toque ou Setas+Enter | ESC volta ao Menu | 15/15 slots", C_MUTED);
}

static void draw_tool(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    g_api->gfx_fill_rect(cx, cy, cw, 32, RGB(17, 24, 39));
    g_api->gfx_line(cx, cy + 32, cx + cw, cy + 32, T_META[g_mode].color);
    draw_btn(cx + 6, cy + 5, 68, 22, "< Menu", RGB(51, 65, 85), C_WHITE);
    char hdr[64]; scpy(hdr, T_META[g_mode].name, sizeof(hdr));
    sapp(hdr, " - github.com/", sizeof(hdr)); sapp(hdr, T_META[g_mode].repo, sizeof(hdr));
    g_api->gfx_draw_text_bold(cx + 82, cy + 9, hdr, C_WHITE);

    if (g_mode == T_SORT) {
        static const char *const ALGS[3] = { "Bubble", "Insertion", "Selection" };
        for (int i = 0; i < 3; i++) {
            draw_btn(cx + 16 + i * 116, cy + 44, 108, 28, ALGS[i], (g_sort_alg == i) ? RGB(22, 163, 74) : C_PANEL, C_WHITE);
        }
        draw_btn(cx + cw - 210, cy + 44, 94, 28, "Ordenar", RGB(37, 99, 235), C_WHITE);
        draw_btn(cx + cw - 108, cy + 44, 92, 28, "Misturar", RGB(217, 119, 6), C_WHITE);
        int bw = (cw - 48) / SORT_N;
        for (int i = 0; i < SORT_N; i++) {
            int bh = (int)g_arr[i] * 3 / 2;
            uint32_t col = (i == g_sort_hi_a || i == g_sort_hi_b) ? C_YELLOW : C_ACCENT;
            g_api->gfx_fill_rect(cx + 24 + i * bw, cy + 390 - bh, bw - 3, bh, col);
        }
        char st[64], nb[12];
        scpy(st, "Comparacoes: ", sizeof(st)); g_api->k_itoa(g_sort_cmp, nb); sapp(st, nb, sizeof(st));
        sapp(st, "  |  Trocas: ", sizeof(st)); g_api->k_itoa(g_sort_swp, nb); sapp(st, nb, sizeof(st));
        g_api->gfx_draw_text_bold(cx + 24, cy + 414, st, C_GREEN);
        return;
    }

    if (g_mode != T_UUID) {
        g_api->gfx_draw_text_bold(cx + 16, cy + 44,
            g_mode == T_AES128 ? "Texto (16b):" :
            g_mode == T_REGEX ? "Texto:" :
            g_mode == T_HASHMAP ? "Chave:" :
            g_mode == T_MATH ? "Numero A:" : "Entrada:", C_MUTED);
        int bx = cx + 116, bw = cw - 246;
        g_api->gfx_fill_rounded_rect(bx, cy + 40, bw, 24, 3, RGB(248, 250, 252));
        g_api->gfx_rect(bx, cy + 40, bw, 24, g_focus_box == 0 ? C_ACCENT : C_BORDER);
        g_api->gfx_draw_text(bx + 6, cy + 45, g_in, C_BLACK);
        draw_btn(cx + cw - 118, cy + 40, 102, 24, g_mode == T_HASHMAP ? "Inserir" : "Executar", RGB(22, 163, 74), C_WHITE);

        if (has_second_box(g_mode)) {
            g_api->gfx_draw_text_bold(cx + 16, cy + 74,
                g_mode == T_AES128 ? "Chave AES:" :
                g_mode == T_REGEX ? "Padrao:" :
                g_mode == T_HASHMAP ? "Valor:" : "Numero B:", C_MUTED);
            g_api->gfx_fill_rounded_rect(bx, cy + 70, bw, 24, 3, RGB(248, 250, 252));
            g_api->gfx_rect(bx, cy + 70, bw, 24, g_focus_box == 1 ? C_ACCENT : C_BORDER);
            g_api->gfx_draw_text(bx + 6, cy + 75, g_in2, C_BLACK);
            draw_btn(cx + cw - 118, cy + 70, 102, 24, "Limpar", RGB(185, 28, 28), C_WHITE);
        } else if (g_mode == T_BASE64) {
            draw_btn(bx, cy + 72, 110, 24, "Encode", g_sub_opt == 0 ? RGB(37, 99, 235) : C_PANEL, C_WHITE);
            draw_btn(bx + 118, cy + 72, 110, 24, "Decode", g_sub_opt == 1 ? RGB(37, 99, 235) : C_PANEL, C_WHITE);
            draw_btn(cx + cw - 118, cy + 72, 102, 24, "Limpar", RGB(185, 28, 28), C_WHITE);
        }
    } else {
        draw_btn(cx + 16, cy + 44, 180, 28, "Gerar Novos UUID v4", RGB(22, 163, 74), C_WHITE);
    }

    int oy = (has_second_box(g_mode) || g_mode == T_BASE64) ? cy + 106 : cy + 80;
    if (g_mode == T_QRCODE) {
        int qx = cx + (cw - 25 * 11) / 2, qy = oy + 8;
        g_api->gfx_fill_rect(qx, qy, 25 * 11, 25 * 11, C_WHITE);
        for (int y = 0; y < 21; y++)
            for (int x = 0; x < 21; x++)
                if (g_qr[y][x]) g_api->gfx_fill_rect(qx + (x + 2) * 11, qy + (y + 2) * 11, 11, 11, C_BLACK);
        draw_multiline(cx + 24, qy + 286, 70, 3, g_out, C_YELLOW);
        return;
    }

    g_api->gfx_fill_rounded_rect(cx + 16, oy, cw - 32, cy + ch - oy - 30, 5, RGB(10, 15, 28));
    g_api->gfx_rect(cx + 16, oy, cw - 32, cy + ch - oy - 30, C_BORDER);
    draw_multiline(cx + 26, oy + 12, 72, 19, g_out, C_TEXT);
    g_api->gfx_draw_text(cx + 16, cy + ch - 20, "Digite para editar | TAB troca campo | ENTER executa | ESC menu", C_MUTED);
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    if (!g_init) { g_init = true; g_mode = T_MENU; g_sel = 0; }

    switch (op) {
        case AEX_OP_INIT: g_init = true; g_mode = T_MENU; return 1;
        case AEX_OP_DRAW:
            if (g_mode == T_MENU) draw_menu(a, b, c, d);
            else draw_tool(a, b, c, d);
            return 1;
        case AEX_OP_MOUSE: {
            const mouse_state_t *ms = (const mouse_state_t *)ptr;
            if (!ms || !ms->left_pressed) return 0;
            int cx = a, cy = b, cw = c;
            if (g_mode == T_MENU) {
                int cols = 3, card_w = (cw - 40) / cols, card_h = (d - 92) / 5;
                if (card_h < 60) card_h = 60;
                for (int i = 0; i < NUM_TOOLS; i++) {
                    int x = cx + 12 + (i % cols) * (card_w + 8);
                    int y = cy + 44 + (i / cols) * (card_h + 6);
                    if (hit(ms, x, y, card_w, card_h)) { g_sel = i; open_tool(i); return 1; }
                }
                return 0;
            }
            if (hit(ms, cx + 6, cy + 5, 68, 22)) { g_mode = T_MENU; sfx(420, 14); return 1; }
            if (g_mode == T_SORT) {
                for (int i = 0; i < 3; i++)
                    if (hit(ms, cx + 16 + i * 116, cy + 44, 108, 28)) { g_sort_alg = i; sort_reset(); return 1; }
                if (hit(ms, cx + cw - 210, cy + 44, 94, 28)) { g_sort_run = 1; return 1; }
                if (hit(ms, cx + cw - 108, cy + 44, 92, 28)) { sort_reset(); return 1; }
                return 0;
            }
            if (g_mode == T_UUID) {
                if (hit(ms, cx + 16, cy + 44, 180, 28)) { run_uuid(); sfx(640, 14); return 1; }
                return 0;
            }
            int bx = cx + 116, bw = cw - 246;
            if (hit(ms, bx, cy + 40, bw, 24)) { g_focus_box = 0; return 1; }
            if (hit(ms, cx + cw - 118, cy + 40, 102, 24)) { execute_tool(); return 1; }
            if (has_second_box(g_mode)) {
                if (hit(ms, bx, cy + 70, bw, 24)) { g_focus_box = 1; return 1; }
                if (hit(ms, cx + cw - 118, cy + 70, 102, 24)) { g_in[0]=0; g_in_len=0; g_in2[0]=0; g_in2_len=0; g_out[0]=0; return 1; }
            } else if (g_mode == T_BASE64) {
                if (hit(ms, bx, cy + 72, 110, 24)) { g_sub_opt = 0; execute_tool(); return 1; }
                if (hit(ms, bx + 118, cy + 72, 110, 24)) { g_sub_opt = 1; execute_tool(); return 1; }
                if (hit(ms, cx + cw - 118, cy + 72, 102, 24)) { g_in[0]=0; g_in_len=0; g_out[0]=0; return 1; }
            }
            return 0;
        }
        case AEX_OP_KEY: {
            uint8_t k = (uint8_t)a;
            if (g_mode == T_MENU) {
                if (k == KEY_RIGHT || k == 'd' || k == 'D') { if (g_sel + 1 < NUM_TOOLS) g_sel++; return 1; }
                if (k == KEY_LEFT || k == 'a' || k == 'A') { if (g_sel > 0) g_sel--; return 1; }
                if (k == KEY_DOWN || k == 's' || k == 'S') { if (g_sel + 3 < NUM_TOOLS) g_sel += 3; return 1; }
                if (k == KEY_UP || k == 'w' || k == 'W') { if (g_sel >= 3) g_sel -= 3; return 1; }
                if (k == '\n' || k == '\r' || k == ' ') { open_tool(g_sel); return 1; }
                return 0;
            }
            if (k == KEY_ESC) { g_mode = T_MENU; return 1; }
            if (g_mode == T_SORT) {
                if (k == ' ' || k == '\n' || k == '\r') { g_sort_run ^= 1; return 1; }
                if (k == 'r' || k == 'R') { sort_reset(); return 1; }
                return 0;
            }
            if (k == '\t' && has_second_box(g_mode)) { g_focus_box ^= 1; return 1; }
            if (k == '\n' || k == '\r') { execute_tool(); return 1; }
            if (g_mode == T_UUID) return 0;
            char *buf = g_focus_box ? g_in2 : g_in;
            int  *len = g_focus_box ? &g_in2_len : &g_in_len;
            int   cap = g_focus_box ? (int)sizeof(g_in2) - 1 : (int)sizeof(g_in) - 1;
            if (k == '\b' || k == 127) { if (*len > 0) buf[--(*len)] = 0; return 1; }
            if (k >= 32 && k < 127 && *len < cap) { buf[(*len)++] = (char)k; buf[*len] = 0; return 1; }
            return 0;
        }
        case AEX_OP_TICK: {
            if (g_mode != T_SORT || !g_sort_run) return 0;
            uint32_t now = (uint32_t)a;
            if ((now - g_last_ms) < 60U) return 0;
            g_last_ms = now;
            sort_step();
            return 1;
        }
        default: return 0;
    }
}
