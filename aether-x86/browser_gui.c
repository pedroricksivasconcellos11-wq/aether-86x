/*
 * Aether-x86 OS v3.7 - AetherChrome Graphical Browser
 * Features:
 *  - Multi-tab Chrome UI (5 tabs), Omnibox + clickable TLS 1.2 Padlock & Cert Inspector
 *  - Real MiniJS Inline Script Engine (var/let/const, math, string concat, document.write,
 *    document.title, document.getElementById().innerHTML/textContent, alert, console.log)
 *  - Real 24-bit & 32-bit uncompressed BMP image decoder (inline & fullscreen, HTTP/HTTPS/RAMFS)
 *  - Real AEV1 Video Player (remote HTTPS/HTTP streaming, RAMFS storage, & offline synth demo)
 *    with Play/Pause/Stop/Timeline & synced Intel HDA / PC Speaker audio
 *  - Google Search, AI Studio Companion Portal, AetherTube (YouTube Hub), & Media Storage
 *
 * Memory Map (keeps .bss well under 0x0009FC00 EBDA limit):
 *  - BR_MEDIA_SLOT0: 0x00200000 (512 KB - primary BMP / AEV1 video)
 *  - BR_MEDIA_SLOT1: 0x00280000 (256 KB - secondary inline BMP)
 *  - BR_RAW_ADDR:    0x00300000 (128 KB - HTML/JS document buffer)
 */
#include "browser_gui.h"
#include "kheap.h"
#include "net.h"
#include "tls.h"
#include "http_codec.h"
#include "usb_net.h"
#include "updater.h"
#include "ramfs.h"
#include "fat32.h"
#include "hda.h"
#include "gui.h"
#include "timer.h"
#include "keyboard.h"
#include "string.h"

#ifdef AEX_APP
#include "aex_sdk.h"
#endif

#define BR_MEDIA_SLOT0   0x00200000U
#define BR_MEDIA_CAP0    524288U
#define BR_MEDIA_SLOT1   0x00280000U
#define BR_MEDIA_CAP1    262144U
#define BR_RAW_ADDR      0x00300000U
#define BR_RAW_CAP       131072U

#define BR_MAX_ITEMS     180
#define BR_HIST_MAX      10
#define BR_LINE_TEXT     96
#define BR_HREF_CAP      148
#define BR_MAX_TABS      5
#define BR_MAX_IDS       16
#define BR_JS_MAX_VARS   16

#define AETHER_APP_HOST  "leankernel-os.ai.studio"
#define AETHER_PORTAL_URL "https://" AETHER_APP_HOST "/aether/index.html"
#define AETHER_DEMO_AEV   "https://" AETHER_APP_HOST "/aether/demo.aev"

typedef enum {
    BITEM_H1 = 1,
    BITEM_H2,
    BITEM_TEXT,
    BITEM_BOLD,
    BITEM_LINK,
    BITEM_BULLET,
    BITEM_CODE,
    BITEM_HR,
    BITEM_BTN_NET,
    BITEM_BTN_OTA,
    BITEM_BTN_HTML,
    BITEM_BADGE_OK,
    BITEM_BADGE_WARN,
    BITEM_IMG_ALT,
    BITEM_IMG_BMP,
    BITEM_VIDEO_BOX,
    BITEM_VID_PLAY,
    BITEM_VID_STOP,
    BITEM_VID_SOUND,
    BITEM_TILE,
    BITEM_GOOGLE_LOGO,
    BITEM_GOOGLE_INPUT,
    BITEM_GOOGLE_BTN_SEARCH,
    BITEM_GOOGLE_BTN_LUCKY,
    BITEM_JS_OUT,
} bitem_kind_t;

typedef struct {
    uint8_t  kind;
    int16_t  x;
    int16_t  y;
    int16_t  w;
    int16_t  h;
    uint32_t color; /* Also holds BMP slot index (0 or 1) for BITEM_IMG_BMP */
    char     text[BR_LINE_TEXT];
    char     href[BR_HREF_CAP];
} bitem_t;

typedef struct {
    bool     used;
    char     url[160];
    char     title[36];
    char     hist[BR_HIST_MAX][160];
    int      hist_count;
    int      hist_pos;
    int      scroll_y;
    bool     tls_active;
    bool     tls_verified;
    bool     tls_host_ok;
    bool     tls_date_ok;
    bool     tls_ske_ok;
    char     tls_cipher[44];
    char     tls_cn[64];
    char     tls_issuer[64];
    char     tls_root_ca[36];
} br_tab_t;

typedef struct {
    bool     valid;
    uint32_t size;
    int      w;
    int      h;
    int      bpp;
    uint32_t px_off;
    bool     top_down;
} bmp_info_t;

typedef struct {
    char     magic[4];
    uint16_t width;
    uint16_t height;
    uint16_t fps;
    uint16_t frame_count;
    uint16_t flags;
    uint16_t reserved;
} __attribute__((packed)) aev_hdr_t;

typedef struct {
    bool     active;
    bool     playing;
    bool     procedural;
    bool     sound_on;
    int      w;
    int      h;
    int      fps;
    int      frames;
    int      cur_frame;
    uint32_t last_ms;
    uint32_t data_len;
    char     title[48];
} video_state_t;

typedef struct {
    char id[24];
    int  item_idx;
} dom_id_t;

typedef struct {
    bool used;
    char name[20];
    char val[80];
} js_var_t;

static br_tab_t      g_tabs[BR_MAX_TABS];
static int           g_tab_count = 0;
static int           g_tab_act   = 0;

static char          g_status[88] = "Pronto";
static bool          g_url_editing = false;
static int           g_url_len     = 0;
static int           g_content_h   = 0;
static int           g_hover_idx   = -1;
static int           g_last_vp_w   = 700;
static bool          g_lock_popup  = false;

static char          g_google_query[80] = "";
static bool          g_google_editing   = false;
static int           g_google_len       = 0;

static char         *g_raw = (char *)(uintptr_t)BR_RAW_ADDR;
static bitem_t      *g_items = NULL;
static int           g_item_count = 0;

static bmp_info_t    g_bmp[2];
static uint8_t      *g_img_dyn[2] = { NULL, NULL };
static bool          g_img_is_png[2] = { false, false };
static int           g_bmp_slots_used = 0;
static video_state_t g_vid;
static uint8_t      *g_vid_dyn = NULL;
static uint32_t      g_vid_dyn_len = 0;
#define BR_VID_DYN_CAP (8U * 1024U * 1024U)

static dom_id_t      g_dom_ids[BR_MAX_IDS];
static int           g_dom_id_count = 0;
static js_var_t      g_js_vars[BR_JS_MAX_VARS];
static int           g_js_exec_count = 0;

static uint8_t *media_slot_ptr(int slot) {
    return (uint8_t *)(uintptr_t)(slot == 0 ? BR_MEDIA_SLOT0 : BR_MEDIA_SLOT1);
}

static uint32_t media_slot_cap(int slot) {
    return slot == 0 ? BR_MEDIA_CAP0 : BR_MEDIA_CAP1;
}

static uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static br_tab_t *cur_tab(void) {
    if (g_tab_act < 0) g_tab_act = 0;
    if (g_tab_act >= g_tab_count) g_tab_act = g_tab_count - 1;
    return &g_tabs[g_tab_act];
}

static void reset_media_state(void) {
    for (int i = 0; i < 2; i++) {
        g_bmp[i].valid = false;
        g_img_is_png[i] = false;
        if (g_img_dyn[i]) {
            kfree(g_img_dyn[i]);
            g_img_dyn[i] = NULL;
        }
    }
    g_bmp_slots_used = 0;
    if (g_vid.active && g_vid.sound_on) hda_stop();
    if (g_vid_dyn) {
        kfree(g_vid_dyn);
        g_vid_dyn = NULL;
        g_vid_dyn_len = 0;
    }
    memset(&g_vid, 0, sizeof(g_vid));
    g_vid.sound_on = true;
}

/* -------------------------------------------------------------------------- */
/* Entity & UTF-8 -> ASCII Decoder                                            */
/* -------------------------------------------------------------------------- */
static char map_latin1_to_ascii(uint8_t c) {
    switch (c) {
        case 0xA0: return ' ';
        case 0xA9: return 'c';
        case 0xAE: return 'R';
        case 0xB7: return '-';
        default: return ((c >= 32 && c <= 126) || c >= 0xC0) ? (char)c : ' ';
    }
}

static char decode_next_char(const char *s, uint32_t *idx) {
    uint32_t i = *idx;
    uint8_t b = (uint8_t)s[i];
    if (b == 0) return 0;

    if (b == '&') {
        if (k_strncmp(s + i, "&amp;", 5) == 0)   { *idx = i + 5; return '&'; }
        if (k_strncmp(s + i, "&lt;", 4) == 0)    { *idx = i + 4; return '<'; }
        if (k_strncmp(s + i, "&gt;", 4) == 0)    { *idx = i + 4; return '>'; }
        if (k_strncmp(s + i, "&quot;", 6) == 0)  { *idx = i + 6; return '"'; }
        if (k_strncmp(s + i, "&nbsp;", 6) == 0)  { *idx = i + 6; return ' '; }
        if (k_strncmp(s + i, "&#39;", 5) == 0)   { *idx = i + 5; return '\''; }
        if (k_strncmp(s + i, "&copy;", 6) == 0)  { *idx = i + 6; return 'c'; }
        if (k_strncmp(s + i, "&mdash;", 7) == 0) { *idx = i + 7; return '-'; }
        if (k_strncmp(s + i, "&ndash;", 7) == 0) { *idx = i + 7; return '-'; }
        if (k_strncmp(s + i, "&hellip;", 8) == 0){ *idx = i + 8; return '.'; }
        static const struct { const char *n; uint8_t c; } ent[] = {
            {"aacute",0xE1},{"agrave",0xE0},{"atilde",0xE3},{"acirc",0xE2},{"eacute",0xE9},
            {"ecirc",0xEA},{"iacute",0xED},{"oacute",0xF3},{"otilde",0xF5},{"ocirc",0xF4},
            {"uacute",0xFA},{"ccedil",0xE7},{"Aacute",0xC1},{"Eacute",0xC9},{"Ccedil",0xC7} };
        for (uint32_t e = 0; e < sizeof(ent) / sizeof(ent[0]); e++) {
            uint32_t n = (uint32_t)k_strlen(ent[e].n);
            if (k_strncmp(s + i + 1, ent[e].n, n) == 0 && s[i + 1 + n] == ';') {
                *idx = i + n + 2; return (char)ent[e].c;
            }
        }
    }

    if ((b & 0xE0U) == 0xC0U && s[i + 1]) {
        uint8_t b2 = (uint8_t)s[i + 1];
        uint8_t cp = (uint8_t)(((b & 0x03U) << 6) | (b2 & 0x3FU));
        *idx = i + 2;
        return map_latin1_to_ascii(cp);
    }
    if ((b & 0xF0U) == 0xE0U && s[i + 1] && s[i + 2]) {
        *idx = i + 3;
        if (b == 0xE2 && (uint8_t)s[i + 1] == 0x80) {
            uint8_t q = (uint8_t)s[i + 2];
            if (q == 0x98 || q == 0x99) return '\'';
            if (q == 0x9C || q == 0x9D) return '"';
            if (q == 0xA6) return '.';
        }
        return '-';
    }
    (*idx)++;
    return map_latin1_to_ascii(b);
}

static bool ends_with_ci(const char *s, const char *suf) {
    int sl = (int)k_strlen(s);
    int pl = (int)k_strlen(suf);
    if (sl < pl) return false;
    for (int i = 0; i < pl; i++) {
        if (k_tolower(s[sl - pl + i]) != k_tolower(suf[i])) return false;
    }
    return true;
}

static void add_item_col(uint8_t kind, int x, int y, int w, int h, uint32_t col, const char *txt, const char *href) {
    if (g_item_count >= BR_MAX_ITEMS) return;
    bitem_t *it = &g_items[g_item_count++];
    it->kind  = kind;
    it->x     = (int16_t)x;
    it->y     = (int16_t)y;
    it->w     = (int16_t)w;
    it->h     = (int16_t)h;
    it->color = col;
    k_strncpy(it->text, txt ? txt : "", BR_LINE_TEXT);
    k_strncpy(it->href, href ? href : "", BR_HREF_CAP);
    if (y + h + 18 > g_content_h) g_content_h = y + h + 18;
}

static void add_item(uint8_t kind, int x, int y, int w, int h, const char *txt, const char *href) {
    add_item_col(kind, x, y, w, h, 0, txt, href);
}

static void save_tab_tls(br_tab_t *t) {
    const tls_info_t *ti = tls_get_last_info();
    t->tls_active   = ti->active;
    t->tls_verified = ti->verified_chain;
    t->tls_host_ok  = ti->host_matched;
    t->tls_date_ok  = ti->date_valid;
    t->tls_ske_ok   = ti->ske_verified;
    k_strncpy(t->tls_cipher, ti->cipher_name, sizeof(t->tls_cipher));
    k_strncpy(t->tls_cn, ti->cert_cn, sizeof(t->tls_cn));
    k_strncpy(t->tls_issuer, ti->cert_issuer, sizeof(t->tls_issuer));
    k_strncpy(t->tls_root_ca, ti->root_ca_name, sizeof(t->tls_root_ca));
}

static void clear_tab_tls(br_tab_t *t) {
    t->tls_active   = false;
    t->tls_verified = false;
    t->tls_host_ok  = false;
    t->tls_date_ok  = false;
    t->tls_ske_ok   = false;
    t->tls_cipher[0]  = '\0';
    t->tls_cn[0]      = '\0';
    t->tls_issuer[0]  = '\0';
    t->tls_root_ca[0] = '\0';
}

static void resolve_url(const char *base, const char *href, char *out, int cap) {
    if (k_strncmp(href, "http://", 7) == 0 || k_strncmp(href, "https://", 8) == 0 ||
        k_strncmp(href, "ftp://", 6) == 0 ||
        k_strncmp(href, "about:", 6) == 0 || k_strncmp(href, "chrome://", 9) == 0 ||
        k_strncmp(href, "ramfs:", 6) == 0 || k_strncmp(href, "fat32:", 6) == 0 ||
        k_strncmp(href, "app:", 4) == 0 || k_strncmp(href, "js:", 3) == 0) {
        k_strncpy(out, href, (uint32_t)cap);
        return;
    }
    if (k_strncmp(base, "ftp://", 6) == 0) {
        k_strncpy(out, base, (uint32_t)cap);
        int bl = (int)k_strlen(out);
        while (bl > 6 && out[bl - 1] != '/') bl--;
        if (bl <= 6) {
            k_strncpy(out, base, (uint32_t)cap);
            if ((int)k_strlen(out) + 1 < cap) k_strcat(out, "/");
            bl = (int)k_strlen(out);
        }
        out[bl] = '\0';
        const char *h = href;
        if (h[0] == '/') h++;
        int rem = cap - bl - 1;
        if (rem > 0) k_strncpy(out + bl, h, (uint32_t)rem);
        return;
    }
    http_resolve_url(base, href, out, (uint32_t)cap);
}

/* -------------------------------------------------------------------------- */
/* Real BMP & PNG Image Parser & Renderer (RFC 2083 + RFC 1951 DEFLATE)       */
/* -------------------------------------------------------------------------- */
static uint32_t rd_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static bool png_is_magic(const uint8_t *buf, uint32_t len) {
    static const uint8_t sig[8] = { 0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A };
    if (!buf || len < 8U) return false;
    for (int i = 0; i < 8; i++) if (buf[i] != sig[i]) return false;
    return true;
}

static bool has_png_ext_or_query(const char *url) {
    if (!url) return false;
    const char *q = k_strchr(url, '?');
    if (q && q > url + 4) {
        int l = (int)(q - url);
        if (k_tolower(url[l - 4]) == '.' && k_tolower(url[l - 3]) == 'p' &&
            k_tolower(url[l - 2]) == 'n' && k_tolower(url[l - 1]) == 'g') return true;
    }
    return ends_with_ci(url, ".png");
}

static bool has_bmp_ext_or_query(const char *url) {
    if (!url) return false;
    const char *q = k_strchr(url, '?');
    if (q && q > url + 4) {
        int l = (int)(q - url);
        if (k_tolower(url[l - 4]) == '.' && k_tolower(url[l - 3]) == 'b' &&
            k_tolower(url[l - 2]) == 'm' && k_tolower(url[l - 1]) == 'p') return true;
    }
    return ends_with_ci(url, ".bmp");
}

/* Self-contained RFC 1951 DEFLATE inflater (mirrors kernel http_codec.c) */
#define PNG_HUFF_MAX_BITS 15
#define PNG_HUFF_MAX_SYMS 288

typedef struct {
    uint16_t count[PNG_HUFF_MAX_BITS + 1];
    uint16_t sym[PNG_HUFF_MAX_SYMS];
} png_huff_t;

typedef struct {
    const uint8_t *src;
    uint32_t       src_len;
    uint32_t       byte_pos;
    uint32_t       bit_buf;
    int            bit_cnt;
    bool           err;
} png_br_t;

static void pbr_fill(png_br_t *br, int need) {
    while (br->bit_cnt < need && br->byte_pos < br->src_len) {
        br->bit_buf |= ((uint32_t)br->src[br->byte_pos++]) << br->bit_cnt;
        br->bit_cnt += 8;
    }
}

static uint32_t pbr_bits(png_br_t *br, int n) {
    if (n == 0) return 0;
    pbr_fill(br, n);
    if (br->bit_cnt < n) { br->err = true; return 0; }
    uint32_t v = br->bit_buf & ((1U << n) - 1U);
    br->bit_buf >>= n;
    br->bit_cnt -= n;
    return v;
}

static void pbr_align(png_br_t *br) {
    int d = br->bit_cnt & 7;
    br->bit_buf >>= d;
    br->bit_cnt -= d;
}

static uint16_t pbr_u16(png_br_t *br) {
    uint32_t lo = pbr_bits(br, 8);
    uint32_t hi = pbr_bits(br, 8);
    return (uint16_t)(lo | (hi << 8));
}

static bool png_huff_build(png_huff_t *t, const uint8_t *lens, int nsyms) {
    uint16_t offs[PNG_HUFF_MAX_BITS + 1];
    for (int i = 0; i <= PNG_HUFF_MAX_BITS; i++) t->count[i] = 0;
    for (int s = 0; s < nsyms; s++) {
        if (lens[s] > PNG_HUFF_MAX_BITS) return false;
        t->count[lens[s]]++;
    }
    t->count[0] = 0;
    uint16_t left = 1;
    for (int len = 1; len <= PNG_HUFF_MAX_BITS; len++) {
        left <<= 1;
        if (left < t->count[len]) return false;
        left = (uint16_t)(left - t->count[len]);
    }
    offs[1] = 0;
    for (int len = 1; len < PNG_HUFF_MAX_BITS; len++)
        offs[len + 1] = (uint16_t)(offs[len] + t->count[len]);
    for (int s = 0; s < nsyms; s++)
        if (lens[s] != 0) t->sym[offs[lens[s]]++] = (uint16_t)s;
    return true;
}

static int png_huff_dec(png_br_t *br, const png_huff_t *t) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= PNG_HUFF_MAX_BITS; len++) {
        code |= (int)pbr_bits(br, 1);
        if (br->err) return -1;
        int cnt = t->count[len];
        if (code - cnt < first) return (int)t->sym[index + (code - first)];
        index += cnt;
        first += cnt;
        first <<= 1;
        code <<= 1;
    }
    br->err = true;
    return -1;
}

static void png_fixed_trees(png_huff_t *lit, png_huff_t *dist) {
    uint8_t lens[288], dlens[32];
    int i = 0;
    for (; i <= 143; i++) lens[i] = 8;
    for (; i <= 255; i++) lens[i] = 9;
    for (; i <= 279; i++) lens[i] = 7;
    for (; i <= 287; i++) lens[i] = 8;
    png_huff_build(lit, lens, 288);
    for (int j = 0; j < 32; j++) dlens[j] = 5;
    png_huff_build(dist, dlens, 32);
}

static bool png_dyn_trees(png_br_t *br, png_huff_t *lit, png_huff_t *dist) {
    static const uint8_t CL_ORD[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };
    uint32_t hlit  = pbr_bits(br, 5) + 257U;
    uint32_t hdist = pbr_bits(br, 5) + 1U;
    uint32_t hclen = pbr_bits(br, 4) + 4U;
    if (br->err || hlit > 286U || hdist > 30U || hclen > 19U) return false;

    uint8_t cl_lens[19];
    memset(cl_lens, 0, sizeof(cl_lens));
    for (uint32_t i = 0; i < hclen; i++) cl_lens[CL_ORD[i]] = (uint8_t)pbr_bits(br, 3);
    if (br->err) return false;

    png_huff_t cl_tree;
    if (!png_huff_build(&cl_tree, cl_lens, 19)) return false;

    uint8_t all[288 + 32];
    memset(all, 0, sizeof(all));
    uint32_t total = hlit + hdist, idx = 0;
    while (idx < total) {
        int s = png_huff_dec(br, &cl_tree);
        if (s < 0) return false;
        if (s < 16) {
            all[idx++] = (uint8_t)s;
        } else {
            uint8_t rv = 0;
            uint32_t rc = 0;
            if (s == 16) {
                if (idx == 0) return false;
                rv = all[idx - 1]; rc = pbr_bits(br, 2) + 3U;
            } else if (s == 17) {
                rv = 0; rc = pbr_bits(br, 3) + 3U;
            } else {
                rv = 0; rc = pbr_bits(br, 7) + 11U;
            }
            if (br->err || idx + rc > total) return false;
            for (uint32_t k = 0; k < rc; k++) all[idx++] = rv;
        }
    }
    return png_huff_build(lit, all, (int)hlit) && png_huff_build(dist, all + hlit, (int)hdist);
}

static bool png_zlib_inflate(const uint8_t *zsrc, uint32_t zlen, uint8_t *dst, uint32_t dst_cap, uint32_t *out_len) {
    static const uint16_t LBASE[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t LEXT[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t DBASE[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t DEXT[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };

    if (!zsrc || zlen < 6U) return false;
    uint8_t cmf = zsrc[0], flg = zsrc[1];
    if ((cmf & 0x0FU) != 8U) return false;
    if ((((uint32_t)cmf * 256U) + (uint32_t)flg) % 31U != 0U) return false;
    uint32_t off = 2U;
    if (flg & 0x20U) { if (zlen < 10U) return false; off = 6U; }

    png_huff_t *lit = (png_huff_t *)kmalloc(sizeof(png_huff_t));
    png_huff_t *dist = (png_huff_t *)kmalloc(sizeof(png_huff_t));
    if (!lit || !dist) { if (lit) kfree(lit); if (dist) kfree(dist); return false; }

    png_br_t br;
    memset(&br, 0, sizeof(br));
    br.src = zsrc;
    br.src_len = zlen - 4U; /* strip Adler-32 trailer */
    br.byte_pos = off;

    uint32_t out_pos = 0, bfinal = 0;
    bool ok = true;
    do {
        bfinal = pbr_bits(&br, 1);
        uint32_t btype = pbr_bits(&br, 2);
        if (br.err) { ok = false; break; }
        if (btype == 0U) {
            pbr_align(&br);
            uint16_t len = pbr_u16(&br), nlen = pbr_u16(&br);
            if (br.err || ((uint32_t)len + (uint32_t)nlen) != 0xFFFFU) { ok = false; break; }
            for (uint16_t i = 0; i < len; i++) {
                uint8_t b = (uint8_t)pbr_bits(&br, 8);
                if (br.err || out_pos >= dst_cap) { ok = false; break; }
                dst[out_pos++] = b;
            }
            if (!ok) break;
        } else if (btype == 1U || btype == 2U) {
            if (btype == 1U) png_fixed_trees(lit, dist);
            else if (!png_dyn_trees(&br, lit, dist)) { ok = false; break; }
            for (;;) {
                int sym = png_huff_dec(&br, lit);
                if (sym < 0 || br.err) { ok = false; break; }
                if (sym < 256) {
                    if (out_pos >= dst_cap) { ok = false; break; }
                    dst[out_pos++] = (uint8_t)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li < 0 || li >= 29) { ok = false; break; }
                    uint32_t mlen = LBASE[li] + pbr_bits(&br, LEXT[li]);
                    int ds = png_huff_dec(&br, dist);
                    if (ds < 0 || ds >= 30 || br.err) { ok = false; break; }
                    uint32_t dval = DBASE[ds] + pbr_bits(&br, DEXT[ds]);
                    if (br.err || dval == 0U || dval > out_pos) { ok = false; break; }
                    for (uint32_t k = 0; k < mlen; k++) {
                        if (out_pos >= dst_cap) { ok = false; break; }
                        dst[out_pos] = dst[out_pos - dval];
                        out_pos++;
                    }
                    if (!ok) break;
                }
            }
            if (!ok) break;
        } else {
            ok = false; break;
        }
    } while (!bfinal);

    kfree(lit);
    kfree(dist);
    if (out_len) *out_len = out_pos;
    return ok;
}

static uint8_t png_paeth(int a, int b, int c) {
    int p = a + b - c;
    int pa = p - a; if (pa < 0) pa = -pa;
    int pb = p - b; if (pb < 0) pb = -pb;
    int pc = p - c; if (pc < 0) pc = -pc;
    if (pa <= pb && pa <= pc) return (uint8_t)a;
    if (pb <= pc) return (uint8_t)b;
    return (uint8_t)c;
}

static bool decode_png_into_slot(const uint8_t *raw, uint32_t len, int slot) {
    if (!png_is_magic(raw, len) || slot < 0 || slot > 1) return false;
    uint32_t pos = 8U;
    uint32_t w = 0, h = 0;
    uint8_t depth = 0, ctype = 0, comp = 0, filt = 0, interlace = 0;
    bool got_ihdr = false;
    uint8_t plte[256 * 3];
    uint32_t plte_n = 0;
    uint8_t trns[256];
    bool has_trns = false;
    memset(trns, 255, sizeof(trns));
    memset(plte, 0, sizeof(plte));

    /* Pass 1: total IDAT bytes & metadata */
    uint32_t idat_total = 0;
    while (pos + 12U <= len) {
        uint32_t clen = rd_be32(raw + pos);
        const uint8_t *ct = raw + pos + 4U;
        if (pos + 12U + clen > len) return false;
        if (ct[0] == 'I' && ct[1] == 'H' && ct[2] == 'D' && ct[3] == 'R') {
            if (clen < 13U) return false;
            w = rd_be32(raw + pos + 8U);
            h = rd_be32(raw + pos + 12U);
            depth = raw[pos + 16U];
            ctype = raw[pos + 17U];
            comp  = raw[pos + 18U];
            filt  = raw[pos + 19U];
            interlace = raw[pos + 20U];
            got_ihdr = true;
        } else if (ct[0] == 'P' && ct[1] == 'L' && ct[2] == 'T' && ct[3] == 'E') {
            plte_n = clen / 3U;
            if (plte_n > 256U) plte_n = 256U;
            memcpy(plte, raw + pos + 8U, plte_n * 3U);
        } else if (ct[0] == 't' && ct[1] == 'R' && ct[2] == 'N' && ct[3] == 'S') {
            uint32_t tn = clen < 256U ? clen : 256U;
            memcpy(trns, raw + pos + 8U, tn);
            has_trns = true;
        } else if (ct[0] == 'I' && ct[1] == 'D' && ct[2] == 'A' && ct[3] == 'T') {
            idat_total += clen;
        } else if (ct[0] == 'I' && ct[1] == 'E' && ct[2] == 'N' && ct[3] == 'D') {
            break;
        }
        pos += 12U + clen;
    }

    if (!got_ihdr || idat_total == 0U || comp != 0 || filt != 0 || interlace != 0) return false;
    if (w < 1U || h < 1U || w > 512U || h > 512U) return false;
    if (depth != 8U) return false;
    uint32_t ch = 0;
    if (ctype == 0U) ch = 1U;
    else if (ctype == 2U) ch = 3U;
    else if (ctype == 3U) ch = 1U;
    else if (ctype == 4U) ch = 2U;
    else if (ctype == 6U) ch = 4U;
    else return false;

    uint8_t *idat = (uint8_t *)kmalloc(idat_total);
    if (!idat) return false;
    uint32_t iwr = 0;
    pos = 8U;
    while (pos + 12U <= len) {
        uint32_t clen = rd_be32(raw + pos);
        const uint8_t *ct = raw + pos + 4U;
        if (pos + 12U + clen > len) break;
        if (ct[0] == 'I' && ct[1] == 'D' && ct[2] == 'A' && ct[3] == 'T') {
            memcpy(idat + iwr, raw + pos + 8U, clen);
            iwr += clen;
        } else if (ct[0] == 'I' && ct[1] == 'E' && ct[2] == 'N' && ct[3] == 'D') {
            break;
        }
        pos += 12U + clen;
    }

    uint32_t row_bytes = w * ch;
    uint32_t scan_sz = h * (row_bytes + 1U);
    uint8_t *scan = (uint8_t *)kmalloc(scan_sz);
    if (!scan) { kfree(idat); return false; }

    uint32_t inf_len = 0;
    bool ok = png_zlib_inflate(idat, iwr, scan, scan_sz, &inf_len);
    kfree(idat);
    if (!ok || inf_len < scan_sz) { kfree(scan); return false; }

    /* Unfilter scanlines in-place */
    uint8_t *prev = NULL;
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *row = scan + y * (row_bytes + 1U);
        uint8_t ftype = row[0];
        uint8_t *cur = row + 1U;
        if (ftype == 1U) {
            for (uint32_t x = ch; x < row_bytes; x++) cur[x] = (uint8_t)(cur[x] + cur[x - ch]);
        } else if (ftype == 2U && prev) {
            for (uint32_t x = 0; x < row_bytes; x++) cur[x] = (uint8_t)(cur[x] + prev[x]);
        } else if (ftype == 3U) {
            for (uint32_t x = 0; x < row_bytes; x++) {
                int a = (x >= ch) ? cur[x - ch] : 0;
                int b = prev ? prev[x] : 0;
                cur[x] = (uint8_t)(cur[x] + ((a + b) >> 1));
            }
        } else if (ftype == 4U) {
            for (uint32_t x = 0; x < row_bytes; x++) {
                int a = (x >= ch) ? cur[x - ch] : 0;
                int b = prev ? prev[x] : 0;
                int c = (prev && x >= ch) ? prev[x - ch] : 0;
                cur[x] = (uint8_t)(cur[x] + png_paeth(a, b, c));
            }
        }
        prev = cur;
    }

    /* Convert to top-down 24-bit BGR buffer (compatible with draw_bmp_scaled) */
    uint32_t dst_stride = ((w * 3U) + 3U) & ~3U;
    uint32_t dst_sz = dst_stride * h;
    if (g_img_dyn[slot]) { kfree(g_img_dyn[slot]); g_img_dyn[slot] = NULL; }
    uint8_t *out = (uint8_t *)kmalloc(dst_sz);
    if (!out) { kfree(scan); return false; }

    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *sr = scan + y * (row_bytes + 1U) + 1U;
        uint8_t *dr = out + y * dst_stride;
        for (uint32_t x = 0; x < w; x++) {
            uint8_t r = 255, g = 255, b = 255, a = 255;
            if (ctype == 0U) {
                r = g = b = sr[x];
            } else if (ctype == 2U) {
                r = sr[x * 3U]; g = sr[x * 3U + 1U]; b = sr[x * 3U + 2U];
            } else if (ctype == 3U) {
                uint8_t idx = sr[x];
                if (idx < plte_n) {
                    r = plte[idx * 3U]; g = plte[idx * 3U + 1U]; b = plte[idx * 3U + 2U];
                }
                if (has_trns) a = trns[idx];
            } else if (ctype == 4U) {
                r = g = b = sr[x * 2U]; a = sr[x * 2U + 1U];
            } else { /* 6 RGBA */
                r = sr[x * 4U]; g = sr[x * 4U + 1U]; b = sr[x * 4U + 2U]; a = sr[x * 4U + 3U];
            }
            if (a < 255U) {
                uint32_t ia = 255U - a;
                r = (uint8_t)((r * a + 255U * ia) / 255U);
                g = (uint8_t)((g * a + 255U * ia) / 255U);
                b = (uint8_t)((b * a + 255U * ia) / 255U);
            }
            dr[x * 3U]     = b;
            dr[x * 3U + 1U] = g;
            dr[x * 3U + 2U] = r;
        }
    }
    kfree(scan);

    g_img_dyn[slot]      = out;
    g_img_is_png[slot]   = true;
    g_bmp[slot].valid    = true;
    g_bmp[slot].size     = dst_sz;
    g_bmp[slot].w        = (int)w;
    g_bmp[slot].h        = (int)h;
    g_bmp[slot].bpp      = 24;
    g_bmp[slot].px_off   = 0;
    g_bmp[slot].top_down = true;
    return true;
}

static bool parse_bmp_header(const uint8_t *buf, uint32_t len, bmp_info_t *out) {
    out->valid = false;
    if (len < 54 || buf[0] != 'B' || buf[1] != 'M') return false;
    uint32_t px_off = rd_le32(buf + 10);
    int32_t  w      = (int32_t)rd_le32(buf + 18);
    int32_t  h_raw  = (int32_t)rd_le32(buf + 22);
    uint16_t bpp    = rd_le16(buf + 28);
    uint32_t comp   = rd_le32(buf + 30);
    if (comp != 0 || (bpp != 24 && bpp != 32)) return false;
    bool top_down = (h_raw < 0);
    int32_t h = top_down ? -h_raw : h_raw;
    if (w < 2 || h < 2 || w > 1024 || h > 1024) return false;
    if (px_off >= len) return false;

    out->valid    = true;
    out->size     = len;
    out->w        = w;
    out->h        = h;
    out->bpp      = (int)bpp;
    out->px_off   = px_off;
    out->top_down = top_down;
    return true;
}

static bool load_img_into_slot(const char *url, int slot) {
    if (slot < 0 || slot > 1) return false;
    if (g_img_dyn[slot]) { kfree(g_img_dyn[slot]); g_img_dyn[slot] = NULL; }
    g_img_is_png[slot] = false;
    g_bmp[slot].valid = false;

    uint8_t *dst = media_slot_ptr(slot);
    uint32_t cap = media_slot_cap(slot);
    uint32_t rx  = 0;

    if (k_strncmp(url, "ramfs:", 6) == 0) {
        int idx = ramfs_find(url + 6);
        if (idx < 0) return false;
        const ramfs_file_t *f = ramfs_get(idx);
        if (!f || f->size > cap) return false;
        memcpy(dst, f->data, f->size);
        rx = f->size;
    } else if (k_strncmp(url, "fat32:", 6) == 0) {
        if (!fat32_is_mounted() || !fat32_read_file(url + 6, dst, cap, &rx)) return false;
    } else if (k_strncmp(url, "http://", 7) == 0 || k_strncmp(url, "https://", 8) == 0) {
        int st = 0;
        if (!net_http_download(url, dst, cap - 1U, &rx, &st, true, false) || st != 200) {
            return false;
        }
    } else {
        return false;
    }

    if (png_is_magic(dst, rx)) return decode_png_into_slot(dst, rx, slot);
    return parse_bmp_header(dst, rx, &g_bmp[slot]);
}

static void draw_bmp_scaled(int slot, int dx, int dy, int dw, int dh) {
    if (slot < 0 || slot > 1 || !g_bmp[slot].valid) return;
    const bmp_info_t *bi = &g_bmp[slot];
    const uint8_t *buf = g_img_dyn[slot] ? g_img_dyn[slot] : media_slot_ptr(slot);
    uint32_t bpp_bytes = (uint32_t)(bi->bpp / 8);
    uint32_t row_stride = (((uint32_t)bi->w * bpp_bytes) + 3U) & ~3U;

    for (int py = 0; py < dh; py++) {
        int sy = (py * bi->h) / dh;
        int src_row = bi->top_down ? sy : (bi->h - 1 - sy);
        uint32_t roff = bi->px_off + (uint32_t)src_row * row_stride;
        if (roff + (uint32_t)bi->w * bpp_bytes > bi->size) continue;
        const uint8_t *row = buf + roff;
        for (int px = 0; px < dw; px++) {
            int sx = (px * bi->w) / dw;
            const uint8_t *c = row + (uint32_t)sx * bpp_bytes;
            gfx_fill_rect(dx + px, dy + py, 1, 1, RGB(c[2], c[1], c[0]));
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Real AEV1 Video Renderer & Procedural Synthwave Demo                       */
/* -------------------------------------------------------------------------- */
static uint32_t rgb332_to_rgb(uint8_t p) {
    uint32_t r = ((uint32_t)(p >> 5) & 7U) * 36U;
    uint32_t g = ((uint32_t)(p >> 2) & 7U) * 36U;
    uint32_t b = ((uint32_t)p & 3U) * 85U;
    return RGB(r, g, b);
}

static void draw_video_frame(int dx, int dy, int dw, int dh) {
    if (!g_vid.active) return;

    if (g_vid.procedural) {
        int f = g_vid.cur_frame;
        int pw = 4, ph = 3;
        for (int py = 0; py < dh; py += ph) {
            int ny = (py * 54) / dh;
            for (int px = 0; px < dw; px += pw) {
                int nx = (px * 96) / dw;
                uint32_t col;
                if (ny < 30) {
                    int r = 18 + (ny * ny * 210) / 900;
                    int g = 18 + (ny * 95) / 30;
                    int b = 90 + (30 - ny) * 4;
                    int sx = 48 + ((f % 16) < 8 ? (f % 8) * 3 - 12 : (16 - (f % 16)) * 3 - 12);
                    int dx2 = nx - sx, dy2 = ny - 20;
                    int d2 = dx2 * dx2 + dy2 * dy2;
                    if (d2 < 120) {
                        col = ((ny + f) % 3 == 0 && d2 > 36) ? RGB(240, 120, 40) : RGB(255, 224, 72);
                    } else if (d2 > 180 && d2 < 235) {
                        col = RGB(56, 230, 255);
                    } else if (((nx * 37 + ny * 73) % 131) == 0 && ny < 16) {
                        col = RGB(255, 255, 255);
                    } else {
                        col = RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
                    }
                } else {
                    int dz = ny - 29;
                    int gx = ((nx - 48) * 20) / (dz + 4);
                    int gz = (200 / (dz + 4)) + f * 2;
                    if ((gx + 200) % 18 < 2 || gz % 10 < 2) {
                        col = RGB(40, 175 + dz * 3, 255);
                    } else {
                        col = RGB(16, 12, 48 + dz * 2);
                    }
                }
                gfx_fill_rect(dx + px, dy + py, pw, ph, col);
            }
        }
        return;
    }

    const uint8_t *base = (g_vid_dyn ? g_vid_dyn : media_slot_ptr(0)) + sizeof(aev_hdr_t);
    uint32_t fsz = (uint32_t)(g_vid.w * g_vid.h);
    int fi = g_vid.cur_frame;
    if (fi < 0) fi = 0;
    if (fi >= g_vid.frames) fi = g_vid.frames - 1;
    uint32_t foff = (uint32_t)fi * fsz;
    if (sizeof(aev_hdr_t) + foff + fsz > g_vid.data_len) return;
    const uint8_t *frame = base + foff;

    int step_x = dw / g_vid.w; if (step_x < 1) step_x = 1;
    int step_y = dh / g_vid.h; if (step_y < 1) step_y = 1;
    for (int y = 0; y < g_vid.h; y++) {
        const uint8_t *row = frame + y * g_vid.w;
        int oy = dy + (y * dh) / g_vid.h;
        int oh = ((y + 1) * dh) / g_vid.h - (y * dh) / g_vid.h;
        if (oh < 1) oh = 1;
        for (int x = 0; x < g_vid.w; x++) {
            int ox = dx + (x * dw) / g_vid.w;
            int ow = ((x + 1) * dw) / g_vid.w - (x * dw) / g_vid.w;
            if (ow < 1) ow = 1;
            gfx_fill_rect(ox, oy, ow, oh, rgb332_to_rgb(row[x]));
        }
    }
    (void)step_x; (void)step_y;
}

/* -------------------------------------------------------------------------- */
/* Upgraded MiniJS v2 Engine (Precedence, if/else, for/while, Math.*, DOM)    */
/* -------------------------------------------------------------------------- */
static int g_js_steps = 0;
#define JS_MAX_STEPS 512

static void js_reset(void) {
    memset(g_js_vars, 0, sizeof(g_js_vars));
    g_dom_id_count = 0;
    g_js_exec_count = 0;
    g_js_steps = 0;
}

static void js_set_var(const char *name, const char *val) {
    for (int i = 0; i < BR_JS_MAX_VARS; i++) {
        if (g_js_vars[i].used && k_strcmp(g_js_vars[i].name, name) == 0) {
            k_strncpy(g_js_vars[i].val, val, sizeof(g_js_vars[i].val));
            return;
        }
    }
    for (int i = 0; i < BR_JS_MAX_VARS; i++) {
        if (!g_js_vars[i].used) {
            g_js_vars[i].used = true;
            k_strncpy(g_js_vars[i].name, name, sizeof(g_js_vars[i].name));
            k_strncpy(g_js_vars[i].val, val, sizeof(g_js_vars[i].val));
            return;
        }
    }
}

static const char *js_get_var(const char *name) {
    for (int i = 0; i < BR_JS_MAX_VARS; i++) {
        if (g_js_vars[i].used && k_strcmp(g_js_vars[i].name, name) == 0) return g_js_vars[i].val;
    }
    return NULL;
}

static void js_register_id(const char *id, int item_idx) {
    if (!id || !id[0] || g_dom_id_count >= BR_MAX_IDS) return;
    k_strncpy(g_dom_ids[g_dom_id_count].id, id, sizeof(g_dom_ids[0].id));
    g_dom_ids[g_dom_id_count].item_idx = item_idx;
    g_dom_id_count++;
}

static int js_find_id(const char *id) {
    for (int i = 0; i < g_dom_id_count; i++) {
        if (k_strcmp(g_dom_ids[i].id, id) == 0) return g_dom_ids[i].item_idx;
    }
    return -1;
}

static bool js_is_int(const char *s) {
    if (!s || !s[0]) return false;
    int i = (s[0] == '-') ? 1 : 0;
    if (!s[i]) return false;
    for (; s[i]; i++) if (s[i] < '0' || s[i] > '9') return false;
    return true;
}

static int32_t js_isqrt(int32_t n) {
    if (n <= 0) return 0;
    int32_t x = n, y = (x + 1) / 2;
    while (y < x) { x = y; y = (x + n / x) / 2; }
    return x;
}

typedef struct {
    bool    is_num;
    int32_t num;
    char    str[112];
} js_val_t;

static void jv_set_num(js_val_t *v, int32_t n) {
    v->is_num = true;
    v->num = n;
    k_itoa(n, v->str);
}

static void jv_set_str(js_val_t *v, const char *s) {
    v->is_num = false;
    k_strncpy(v->str, s ? s : "", sizeof(v->str) - 1U);
    v->str[sizeof(v->str) - 1U] = '\0';
    v->num = js_is_int(v->str) ? (int32_t)k_atoi(v->str) : (v->str[0] ? 1 : 0);
}

static int32_t jv_as_num(const js_val_t *v) {
    if (v->is_num) return v->num;
    return js_is_int(v->str) ? (int32_t)k_atoi(v->str) : 0;
}

static bool jv_truthy(const js_val_t *v) {
    if (v->is_num) return v->num != 0;
    if (k_strcmp(v->str, "false") == 0 || k_strcmp(v->str, "0") == 0 || v->str[0] == '\0') return false;
    return true;
}

static void jsp_skip(const char **p) {
    while (**p == ' ' || **p == '\t' || **p == '\r' || **p == '\n') (*p)++;
}

static bool jsp_ident_ch(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$';
}

static void jsp_or(const char **p, js_val_t *out, int depth);

static void jsp_primary(const char **p, js_val_t *out, int depth) {
    jv_set_num(out, 0);
    if (depth > 16) return;
    jsp_skip(p);
    char c = **p;
    if (!c) return;

    if (c == '(') {
        (*p)++;
        jsp_or(p, out, depth + 1);
        jsp_skip(p);
        if (**p == ')') (*p)++;
        return;
    }
    if (c == '"' || c == '\'') {
        char q = *(*p)++;
        char buf[112]; int bi = 0;
        while (**p && **p != q && bi < 110) {
            if (**p == '\\' && (*p)[1]) {
                (*p)++;
                if (**p == 'n') buf[bi++] = ' ';
                else buf[bi++] = **p;
                (*p)++;
            } else {
                buf[bi++] = *(*p)++;
            }
        }
        buf[bi] = '\0';
        if (**p == q) (*p)++;
        jv_set_str(out, buf);
        jsp_skip(p);
        if (k_strncmp(*p, ".length", 7) == 0) {
            *p += 7;
            jv_set_num(out, (int32_t)k_strlen(buf));
        }
        return;
    }
    if (c >= '0' && c <= '9') {
        int32_t v = 0;
        if (c == '0' && ((*p)[1] == 'x' || (*p)[1] == 'X')) {
            *p += 2;
            while ((**p >= '0' && **p <= '9') || (**p >= 'a' && **p <= 'f') || (**p >= 'A' && **p <= 'F')) {
                char hc = *(*p)++;
                int d = (hc >= '0' && hc <= '9') ? (hc - '0') : (k_tolower(hc) - 'a' + 10);
                v = (v << 4) | d;
            }
        } else {
            while (**p >= '0' && **p <= '9') { v = v * 10 + (*(*p)++ - '0'); }
        }
        jv_set_num(out, v);
        return;
    }
    if (jsp_ident_ch(c)) {
        char id[32]; int ii = 0;
        while ((jsp_ident_ch(**p) || **p == '.') && ii < 30) id[ii++] = *(*p)++;
        id[ii] = '\0';
        if (k_strcmp(id, "true") == 0)  { jv_set_num(out, 1); return; }
        if (k_strcmp(id, "false") == 0) { jv_set_num(out, 0); return; }
        if (k_strcmp(id, "null") == 0 || k_strcmp(id, "undefined") == 0) { jv_set_str(out, ""); return; }
        /* Math.* functions */
        if (k_strncmp(id, "Math.", 5) == 0) {
            jsp_skip(p);
            if (**p == '(') {
                (*p)++;
                js_val_t a, b; jv_set_num(&a, 0); jv_set_num(&b, 0);
                jsp_or(p, &a, depth + 1);
                jsp_skip(p);
                bool has_b = false;
                if (**p == ',') { (*p)++; jsp_or(p, &b, depth + 1); has_b = true; jsp_skip(p); }
                if (**p == ')') (*p)++;
                int32_t na = jv_as_num(&a), nb = has_b ? jv_as_num(&b) : 0;
                if (k_strcmp(id + 5, "abs") == 0) jv_set_num(out, na < 0 ? -na : na);
                else if (k_strcmp(id + 5, "sqrt") == 0) jv_set_num(out, js_isqrt(na));
                else if (k_strcmp(id + 5, "floor") == 0) jv_set_num(out, na);
                else if (k_strcmp(id + 5, "min") == 0) jv_set_num(out, has_b ? (na < nb ? na : nb) : na);
                else if (k_strcmp(id + 5, "max") == 0) jv_set_num(out, has_b ? (na > nb ? na : nb) : na);
                else jv_set_num(out, na);
                return;
            }
        }
        /* <var>.length */
        char *dot = (char *)k_strchr(id, '.');
        if (dot && k_strcmp(dot, ".length") == 0) {
            *dot = '\0';
            const char *vv = js_get_var(id);
            jv_set_num(out, vv ? (int32_t)k_strlen(vv) : 0);
            return;
        }
        const char *vv = js_get_var(id);
        if (vv) {
            if (js_is_int(vv)) jv_set_num(out, (int32_t)k_atoi(vv));
            else jv_set_str(out, vv);
        } else {
            jv_set_str(out, id);
        }
    }
}

static void jsp_unary(const char **p, js_val_t *out, int depth) {
    jsp_skip(p);
    if (**p == '-' && (*p)[1] != '-') {
        (*p)++;
        jsp_unary(p, out, depth + 1);
        jv_set_num(out, -jv_as_num(out));
        return;
    }
    if (**p == '+' && (*p)[1] != '+') {
        (*p)++;
        jsp_unary(p, out, depth + 1);
        jv_set_num(out, jv_as_num(out));
        return;
    }
    if (**p == '!' && (*p)[1] != '=') {
        (*p)++;
        jsp_unary(p, out, depth + 1);
        jv_set_num(out, jv_truthy(out) ? 0 : 1);
        return;
    }
    jsp_primary(p, out, depth + 1);
}

static void jsp_mul(const char **p, js_val_t *out, int depth) {
    jsp_unary(p, out, depth + 1);
    for (;;) {
        jsp_skip(p);
        char op = **p;
        if (op != '*' && op != '/' && op != '%') break;
        (*p)++;
        js_val_t rhs; jsp_unary(p, &rhs, depth + 1);
        int32_t a = jv_as_num(out), b = jv_as_num(&rhs);
        if (op == '*') jv_set_num(out, a * b);
        else if (op == '/') jv_set_num(out, b != 0 ? (a / b) : 0);
        else jv_set_num(out, b != 0 ? (a % b) : 0);
    }
}

static void jsp_add(const char **p, js_val_t *out, int depth) {
    jsp_mul(p, out, depth + 1);
    for (;;) {
        jsp_skip(p);
        char op = **p;
        if (op != '+' && op != '-') break;
        if ((*p)[1] == op || (*p)[1] == '=') break;
        (*p)++;
        js_val_t rhs; jsp_mul(p, &rhs, depth + 1);
        if (op == '+') {
            if (out->is_num && rhs.is_num) {
                jv_set_num(out, out->num + rhs.num);
            } else {
                char buf[112];
                k_strncpy(buf, out->str, 110);
                uint32_t l = (uint32_t)k_strlen(buf);
                if (l < 110) k_strncpy(buf + l, rhs.str, 110 - l);
                buf[110] = '\0';
                jv_set_str(out, buf);
            }
        } else {
            jv_set_num(out, jv_as_num(out) - jv_as_num(&rhs));
        }
    }
}

static void jsp_cmp(const char **p, js_val_t *out, int depth) {
    jsp_add(p, out, depth + 1);
    for (;;) {
        jsp_skip(p);
        int op = 0;
        if ((*p)[0] == '<' && (*p)[1] == '=') { op = 1; *p += 2; }
        else if ((*p)[0] == '>' && (*p)[1] == '=') { op = 2; *p += 2; }
        else if ((*p)[0] == '<') { op = 3; (*p)++; }
        else if ((*p)[0] == '>') { op = 4; (*p)++; }
        else break;
        js_val_t rhs; jsp_add(p, &rhs, depth + 1);
        int32_t a = jv_as_num(out), b = jv_as_num(&rhs);
        int r = (op == 1) ? (a <= b) : (op == 2) ? (a >= b) : (op == 3) ? (a < b) : (a > b);
        jv_set_num(out, r);
    }
}

static void jsp_eq(const char **p, js_val_t *out, int depth) {
    jsp_cmp(p, out, depth + 1);
    for (;;) {
        jsp_skip(p);
        int op = 0;
        if ((*p)[0] == '=' && (*p)[1] == '=' && (*p)[2] == '=') { op = 1; *p += 3; }
        else if ((*p)[0] == '!' && (*p)[1] == '=' && (*p)[2] == '=') { op = 2; *p += 3; }
        else if ((*p)[0] == '=' && (*p)[1] == '=') { op = 1; *p += 2; }
        else if ((*p)[0] == '!' && (*p)[1] == '=') { op = 2; *p += 2; }
        else break;
        js_val_t rhs; jsp_cmp(p, &rhs, depth + 1);
        bool eq = (out->is_num && rhs.is_num) ? (out->num == rhs.num) : (k_strcmp(out->str, rhs.str) == 0);
        jv_set_num(out, (op == 1 ? eq : !eq) ? 1 : 0);
    }
}

static void jsp_and(const char **p, js_val_t *out, int depth) {
    jsp_eq(p, out, depth + 1);
    jsp_skip(p);
    while ((*p)[0] == '&' && (*p)[1] == '&') {
        *p += 2;
        js_val_t rhs; jsp_eq(p, &rhs, depth + 1);
        jv_set_num(out, (jv_truthy(out) && jv_truthy(&rhs)) ? 1 : 0);
        jsp_skip(p);
    }
}

static void jsp_or(const char **p, js_val_t *out, int depth) {
    jsp_and(p, out, depth + 1);
    jsp_skip(p);
    while ((*p)[0] == '|' && (*p)[1] == '|') {
        *p += 2;
        js_val_t rhs; jsp_and(p, &rhs, depth + 1);
        jv_set_num(out, (jv_truthy(out) || jv_truthy(&rhs)) ? 1 : 0);
        jsp_skip(p);
    }
}

static void js_eval_expr(const char *expr, char *out, int cap) {
    js_val_t v;
    const char *p = expr;
    jsp_or(&p, &v, 0);
    k_strncpy(out, v.str, (uint32_t)(cap - 1));
    out[cap - 1] = '\0';
}

static char *br_strrchr(char *s, char ch) {
    char *last = NULL;
    if (!s) return NULL;
    while (*s) { if (*s == ch) last = s; s++; }
    return last;
}

static bool js_read_paren(const char *code, uint32_t len, uint32_t *pos, char *out, int cap) {
    while (*pos < len && (code[*pos] == ' ' || code[*pos] == '\t' || code[*pos] == '\r' || code[*pos] == '\n')) (*pos)++;
    if (*pos >= len || code[*pos] != '(') return false;
    (*pos)++;
    int depth = 1, n = 0;
    while (*pos < len && depth > 0) {
        char c = code[(*pos)++];
        if (c == '(') depth++;
        else if (c == ')') { depth--; if (depth == 0) break; }
        if (n < cap - 1) out[n++] = c;
    }
    out[n] = '\0';
    return true;
}

static bool js_read_block(const char *code, uint32_t len, uint32_t *pos, uint32_t *bstart, uint32_t *blen) {
    while (*pos < len && (code[*pos] == ' ' || code[*pos] == '\t' || code[*pos] == '\r' || code[*pos] == '\n')) (*pos)++;
    if (*pos >= len) return false;
    if (code[*pos] == '{') {
        (*pos)++;
        *bstart = *pos;
        int depth = 1;
        while (*pos < len && depth > 0) {
            if (code[*pos] == '{') depth++;
            else if (code[*pos] == '}') { depth--; if (depth == 0) break; }
            (*pos)++;
        }
        *blen = *pos - *bstart;
        if (*pos < len && code[*pos] == '}') (*pos)++;
        return true;
    }
    *bstart = *pos;
    while (*pos < len && code[*pos] != ';' && code[*pos] != '\n') (*pos)++;
    *blen = *pos - *bstart;
    if (*pos < len && (code[*pos] == ';' || code[*pos] == '\n')) (*pos)++;
    return true;
}

static void minijs_exec_stmt(char *tr, int usable_w, int *y_io) {
    br_tab_t *t = cur_tab();
    if (!tr || !tr[0]) return;
    if (g_js_steps++ >= JS_MAX_STEPS) return;

    /* 1. var / let / const name = expr */
    if (k_strncmp(tr, "var ", 4) == 0 || k_strncmp(tr, "let ", 4) == 0 || k_strncmp(tr, "const ", 6) == 0) {
        char *p = (tr[0] == 'c') ? (tr + 6) : (tr + 4);
        while (*p == ' ') p++;
        char name[20]; int ni = 0;
        while (*p && jsp_ident_ch(*p) && ni < 19) name[ni++] = *p++;
        name[ni] = '\0';
        char *eq = (char *)k_strchr(p, '=');
        if (name[0] && eq) {
            char val[112];
            js_eval_expr(eq + 1, val, sizeof(val));
            js_set_var(name, val);
            g_js_exec_count++;
        }
        return;
    }

    /* 2. document.title = expr */
    if (k_strncmp(tr, "document.title", 14) == 0) {
        char *eq = (char *)k_strchr(tr + 14, '=');
        if (eq) {
            char val[48];
            js_eval_expr(eq + 1, val, sizeof(val));
            k_strncpy(t->title, val, sizeof(t->title));
            g_js_exec_count++;
        }
        return;
    }

    /* 3. document.write(expr) */
    if (k_strncmp(tr, "document.write(", 15) == 0) {
        char *close = br_strrchr(tr, ')');
        if (close && close > tr + 15) {
            *close = '\0';
            char val[BR_LINE_TEXT];
            js_eval_expr(tr + 15, val, sizeof(val));
            if (val[0]) {
                add_item(BITEM_JS_OUT, 16, *y_io + 2, usable_w, 22, val, NULL);
                *y_io += 28;
                g_js_exec_count++;
            }
        }
        return;
    }

    /* 4. document.getElementById("id").innerHTML / .textContent = expr */
    if (k_strncmp(tr, "document.getElementById(", 24) == 0) {
        char *p = tr + 24;
        while (*p == ' ' || *p == '"' || *p == '\'') p++;
        char id[24]; int ii = 0;
        while (*p && *p != '"' && *p != '\'' && *p != ')' && ii < 23) id[ii++] = *p++;
        id[ii] = '\0';
        char *eq = (char *)k_strchr(p, '=');
        if (id[0] && eq) {
            char val[BR_LINE_TEXT];
            js_eval_expr(eq + 1, val, sizeof(val));
            int idx = js_find_id(id);
            if (idx >= 0 && idx < g_item_count) {
                k_strncpy(g_items[idx].text, val, BR_LINE_TEXT);
                g_items[idx].kind = BITEM_JS_OUT;
                g_items[idx].w = (int16_t)(usable_w);
                g_items[idx].h = 22;
            } else if (val[0]) {
                add_item(BITEM_JS_OUT, 16, *y_io + 2, usable_w, 22, val, NULL);
                *y_io += 28;
            }
            g_js_exec_count++;
        }
        return;
    }

    /* 5. alert(expr) / console.log(expr) */
    if (k_strncmp(tr, "alert(", 6) == 0 || k_strncmp(tr, "console.log(", 12) == 0) {
        int off = (tr[0] == 'a') ? 6 : 12;
        char *close = br_strrchr(tr, ')');
        if (close && close > tr + off) {
            *close = '\0';
            char val[BR_LINE_TEXT];
            js_eval_expr(tr + off, val, sizeof(val));
            if (val[0]) {
                char line[BR_LINE_TEXT];
                k_strcpy(line, tr[0] == 'a' ? "[alert] " : "[log] ");
                uint32_t l = (uint32_t)k_strlen(line);
                k_strncpy(line + l, val, (uint32_t)(BR_LINE_TEXT - 1 - l));
                add_item(BITEM_JS_OUT, 16, *y_io + 2, usable_w, 22, line, NULL);
                *y_io += 26;
                k_strncpy(g_status, line, sizeof(g_status) - 1U);
                g_js_exec_count++;
            }
        }
        return;
    }

    /* 6. ++name / --name */
    if ((tr[0] == '+' && tr[1] == '+') || (tr[0] == '-' && tr[1] == '-')) {
        char *p = k_trim(tr + 2);
        const char *vv = js_get_var(p);
        int32_t nv = (vv ? (int32_t)k_atoi(vv) : 0) + (tr[0] == '+' ? 1 : -1);
        char nb[20]; k_itoa(nv, nb);
        js_set_var(p, nb);
        g_js_exec_count++;
        return;
    }

    /* 7. name++, name--, compound assign (+=, -=, *=, /=), and name = expr */
    if (jsp_ident_ch(tr[0])) {
        char name[20]; int ni = 0;
        char *p = tr;
        while (*p && jsp_ident_ch(*p) && ni < 19) name[ni++] = *p++;
        name[ni] = '\0';
        while (*p == ' ') p++;
        if ((p[0] == '+' && p[1] == '+') || (p[0] == '-' && p[1] == '-')) {
            const char *vv = js_get_var(name);
            int32_t nv = (vv ? (int32_t)k_atoi(vv) : 0) + (p[0] == '+' ? 1 : -1);
            char nb[20]; k_itoa(nv, nb);
            js_set_var(name, nb);
            g_js_exec_count++;
        } else if ((p[0] == '+' || p[0] == '-' || p[0] == '*' || p[0] == '/') && p[1] == '=') {
            char op = p[0];
            char rv[112]; js_eval_expr(p + 2, rv, sizeof(rv));
            const char *cur = js_get_var(name);
            if (op == '+' && cur && (!js_is_int(cur) || !js_is_int(rv))) {
                char buf[112]; k_strncpy(buf, cur, 110);
                uint32_t l = (uint32_t)k_strlen(buf);
                if (l < 110) k_strncpy(buf + l, rv, 110 - l);
                buf[110] = '\0';
                js_set_var(name, buf);
            } else {
                int32_t a = cur ? (int32_t)k_atoi(cur) : 0;
                int32_t b = (int32_t)k_atoi(rv);
                int32_t r = (op == '+') ? (a + b) : (op == '-') ? (a - b) : (op == '*') ? (a * b) : (b ? a / b : 0);
                char nb[20]; k_itoa(r, nb);
                js_set_var(name, nb);
            }
            g_js_exec_count++;
        } else if (p[0] == '=' && p[1] != '=') {
            char val[112]; js_eval_expr(p + 1, val, sizeof(val));
            js_set_var(name, val);
            g_js_exec_count++;
        }
    }
}

static void minijs_exec_block(const char *code, uint32_t len, int usable_w, int *y_io) {
    uint32_t pos = 0;
    char stmt[220];

    while (pos < len && g_js_steps < JS_MAX_STEPS) {
        while (pos < len && (code[pos] == ' ' || code[pos] == '\t' || code[pos] == '\r' || code[pos] == '\n')) pos++;
        if (pos >= len) break;
        if (pos + 1 < len && code[pos] == '/' && code[pos + 1] == '/') {
            while (pos < len && code[pos] != '\n') pos++;
            continue;
        }
        if (pos + 1 < len && code[pos] == '/' && code[pos + 1] == '*') {
            pos += 2;
            while (pos + 1 < len && !(code[pos] == '*' && code[pos + 1] == '/')) pos++;
            if (pos + 1 < len) pos += 2;
            continue;
        }

        /* if (cond) { ... } else { ... } */
        if (pos + 2 <= len && k_strncmp(code + pos, "if", 2) == 0 &&
            (pos + 2 == len || !jsp_ident_ch(code[pos + 2]))) {
            pos += 2;
            char cond[128];
            if (!js_read_paren(code, len, &pos, cond, sizeof(cond))) continue;
            uint32_t bs = 0, bl = 0;
            if (!js_read_block(code, len, &pos, &bs, &bl)) continue;
            js_val_t cv; const char *cp = cond; jsp_or(&cp, &cv, 0);
            bool taken = jv_truthy(&cv);
            if (taken) minijs_exec_block(code + bs, bl, usable_w, y_io);
            while (pos < len && (code[pos] == ' ' || code[pos] == '\t' || code[pos] == '\r' || code[pos] == '\n')) pos++;
            if (pos + 4 <= len && k_strncmp(code + pos, "else", 4) == 0 &&
                (pos + 4 == len || !jsp_ident_ch(code[pos + 4]))) {
                pos += 4;
                uint32_t es = 0, el = 0;
                if (js_read_block(code, len, &pos, &es, &el) && !taken) {
                    minijs_exec_block(code + es, el, usable_w, y_io);
                }
            }
            continue;
        }

        /* while (cond) { ... } */
        if (pos + 5 <= len && k_strncmp(code + pos, "while", 5) == 0 &&
            (pos + 5 == len || !jsp_ident_ch(code[pos + 5]))) {
            pos += 5;
            char cond[128];
            if (!js_read_paren(code, len, &pos, cond, sizeof(cond))) continue;
            uint32_t bs = 0, bl = 0;
            if (!js_read_block(code, len, &pos, &bs, &bl)) continue;
            for (int iter = 0; iter < 64 && g_js_steps < JS_MAX_STEPS; iter++) {
                js_val_t cv; const char *cp = cond; jsp_or(&cp, &cv, 0);
                if (!jv_truthy(&cv)) break;
                minijs_exec_block(code + bs, bl, usable_w, y_io);
            }
            continue;
        }

        /* for (init; cond; step) { ... } */
        if (pos + 3 <= len && k_strncmp(code + pos, "for", 3) == 0 &&
            (pos + 3 == len || !jsp_ident_ch(code[pos + 3]))) {
            pos += 3;
            char hdr[160];
            if (!js_read_paren(code, len, &pos, hdr, sizeof(hdr))) continue;
            uint32_t bs = 0, bl = 0;
            if (!js_read_block(code, len, &pos, &bs, &bl)) continue;
            char *s1 = (char *)k_strchr(hdr, ';');
            char *s2 = s1 ? (char *)k_strchr(s1 + 1, ';') : NULL;
            if (s1 && s2) {
                *s1 = '\0'; *s2 = '\0';
                char *init = k_trim(hdr);
                char *cond = k_trim(s1 + 1);
                char *step = k_trim(s2 + 1);
                if (init[0]) minijs_exec_stmt(init, usable_w, y_io);
                for (int iter = 0; iter < 64 && g_js_steps < JS_MAX_STEPS; iter++) {
                    if (cond[0]) {
                        js_val_t cv; const char *cp = cond; jsp_or(&cp, &cv, 0);
                        if (!jv_truthy(&cv)) break;
                    }
                    minijs_exec_block(code + bs, bl, usable_w, y_io);
                    if (step[0]) {
                        char step_cp[80]; k_strncpy(step_cp, step, 79);
                        minijs_exec_stmt(step_cp, usable_w, y_io);
                    }
                }
            }
            continue;
        }

        int sl = 0;
        while (pos < len && code[pos] != ';' && code[pos] != '\n' && sl < (int)sizeof(stmt) - 1) {
            stmt[sl++] = code[pos++];
        }
        stmt[sl] = '\0';
        if (pos < len && (code[pos] == ';' || code[pos] == '\n')) pos++;
        minijs_exec_stmt(k_trim(stmt), usable_w, y_io);
    }
}

/* -------------------------------------------------------------------------- */
/* Chrome New Tab, Google, AI Studio, YouTube (AetherTube), Media Storage     */
/* -------------------------------------------------------------------------- */
static void build_new_tab(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    js_reset();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;
    k_strcpy(t->title, "Nova guia");
    clear_tab_tls(t);

    int vp = g_last_vp_w > 320 ? g_last_vp_w : 640;
    int cx = vp / 2;

    add_item(BITEM_GOOGLE_LOGO, cx - 72, 24, 150, 48, "Google", NULL);

    int sw = vp > 560 ? 480 : (vp - 48);
    add_item(BITEM_GOOGLE_INPUT, cx - sw / 2, 82, sw, 32, g_google_query, NULL);
    add_item(BITEM_GOOGLE_BTN_SEARCH, cx - 144, 124, 138, 28, "Pesquisa Google", NULL);
    add_item(BITEM_GOOGLE_BTN_LUCKY,  cx + 6,   124, 138, 28, "Estou com sorte", NULL);

    static const struct {
        const char *label;
        const char *url;
        uint32_t    col;
    } tiles[8] = {
        { "Jogos Arcade", "about:games",                          RGB(22, 163, 74)  },
        { "Apps Nativos", "about:apps",                           RGB(37, 99, 235)  },
        { "YouTube",      "about:youtube",                        RGB(220, 38, 38)  },
        { "Video Demo",   "about:video",                          RGB(147, 51, 234) },
        { "Midia Local",  "about:media",                          RGB(245, 158, 11) },
        { "Lab MiniJS",   "about:js",                             RGB(14, 165, 233) },
        { "Novidades",    "about:docs",                           RGB(6, 182, 212)  },
        { "AI Studio",    AETHER_PORTAL_URL,                      RGB(100, 116, 139) },
    };

    int tw = 114, th = 68, gap = 14;
    int grid_w = 4 * tw + 3 * gap;
    int gx0 = cx - grid_w / 2;
    if (gx0 < 12) gx0 = 12;
    int gy0 = 172;
    for (int i = 0; i < 8; i++) {
        int col = i % 4;
        int row = i / 4;
        add_item_col(BITEM_TILE, gx0 + col * (tw + gap), gy0 + row * (th + gap),
                     tw, th, tiles[i].col, tiles[i].label, tiles[i].url);
    }

    int y = gy0 + 2 * (th + gap) + 12;
    const net_config_t *nc = net_get_config();
    if (nc->ip != 0 && net_link_up()) {
        char buf[90], ipb[20];
        k_format_ip(nc->ip, ipb);
        k_strcpy(buf, "Online: ");
        k_strcat(buf, nc->nic_name);
        k_strcat(buf, " ("); k_strcat(buf, ipb);
        k_strcat(buf, ") | TLS 1.2 + MiniJS + BMP + AEV1");
        add_item(BITEM_BADGE_OK, 18, y, vp - 48, 26, buf, NULL);
    } else {
        add_item(BITEM_BADGE_WARN, 18, y, vp - 48, 26,
                 "Offline - Jogos, Apps, Video e MiniJS funcionam offline!", NULL);
        add_item(BITEM_BTN_NET, 18, y + 34, 280, 28, "Conectar Rede USB / DHCP", NULL);
    }
}

static void build_video_player(const char *title, bool procedural, int w, int h, int fps, int frames, uint32_t data_len) {
    br_tab_t *t = cur_tab();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;
    k_strncpy(t->title, title, sizeof(t->title));

    g_vid.active     = true;
    g_vid.playing    = true;
    g_vid.procedural = procedural;
    g_vid.w          = w;
    g_vid.h          = h;
    g_vid.fps        = fps > 0 ? fps : 8;
    g_vid.frames     = frames > 0 ? frames : 1;
    g_vid.cur_frame  = 0;
    g_vid.last_ms    = timer_get_ms();
    g_vid.data_len   = data_len;
    k_strncpy(g_vid.title, title, sizeof(g_vid.title));

    if (g_vid.sound_on) hda_play_track(1);

    int vp = g_last_vp_w > 360 ? g_last_vp_w : 640;
    int vw = 384, vh = 216;
    if (vw > vp - 40) { vw = vp - 40; vh = (vw * 9) / 16; }
    int vx = (vp - vw) / 2;
    if (vx < 14) vx = 14;

    add_item(BITEM_H2, 16, 10, vp - 32, 22, title, NULL);
    add_item(BITEM_VIDEO_BOX, vx, 36, vw, vh, title, NULL);
    int by = 36 + vh + 16;
    add_item(BITEM_VID_PLAY,  vx,       by, 112, 28, "Pausar", NULL);
    add_item(BITEM_VID_STOP,  vx + 120, by, 86,  28, "Parar", NULL);
    add_item(BITEM_VID_SOUND, vx + 214, by, 126, 28, g_vid.sound_on ? "Som: LIGADO" : "Som: MUDO", NULL);
    by += 38;
    add_item(BITEM_LINK, 16, by, 220, 18, "<- Voltar para AetherTube", "about:youtube");
    add_item(BITEM_LINK, 250, by, 220, 18, "Abrir Midia Local (RAMFS)", "about:media");
    k_strcpy(g_status, procedural ? "Reproduzindo video interno (offline) + audio" : "Reproduzindo video real AEV1 + audio");
}

static void build_youtube_portal(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    js_reset();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;
    clear_tab_tls(t);
    k_strcpy(t->title, "AetherTube");

    int vp = g_last_vp_w > 320 ? g_last_vp_w : 640;
    int y = 12;
    add_item(BITEM_H1, 16, y, vp - 32, 34, "AetherTube - Videos", NULL); y += 38;
    add_item(BITEM_BADGE_OK, 16, y, vp - 32, 24,
             "PLAYER AEV1 REAL: Disco FAT32 (/VIDEOS) + HTTPS + Audio", NULL); y += 32;

    add_item(BITEM_BOLD, 16, y, 480, 18, "1. Videos reais no disco FAT32 (/VIDEOS):", NULL); y += 21;
    int vfound = 0;
    if (fat32_is_mounted()) {
        fat32_entry_t entries[12];
        int n = fat32_list("/VIDEOS", entries, 12);
        for (int i = 0; i < n; i++) {
            if (entries[i].is_dir) continue;
            if (!ends_with_ci(entries[i].name, ".aev") && !ends_with_ci(entries[i].name, ".bmp") && !ends_with_ci(entries[i].name, ".png")) continue;
            char line[BR_LINE_TEXT], kb[12], href[BR_HREF_CAP];
            k_utoa(entries[i].size / 1024U, kb, 10);
            k_strcpy(line, "> "); k_strcat(line, entries[i].name);
            k_strcat(line, " ("); k_strcat(line, kb); k_strcat(line, " KB - FAT32)");
            k_strcpy(href, "fat32:/VIDEOS/"); k_strcat(href, entries[i].name);
            add_item(ends_with_ci(entries[i].name, ".aev") ? BITEM_BTN_NET : BITEM_LINK,
                     16, y, ends_with_ci(entries[i].name, ".aev") ? 360 : 340,
                     ends_with_ci(entries[i].name, ".aev") ? 26 : 19, line, href);
            y += ends_with_ci(entries[i].name, ".aev") ? 32 : 22;
            vfound++;
        }
    }
    if (vfound == 0) {
        add_item(BITEM_TEXT, 22, y, vp - 36, 18, "(Nenhum .AEV/.BMP/.PNG encontrado em /VIDEOS no FAT32)", NULL);
        y += 22;
    }

    y += 4;
    add_item(BITEM_BOLD, 16, y, 480, 18, "2. Demo animada instantanea & Midia:", NULL); y += 21;
    add_item(BITEM_BTN_HTML, 16, y, 252, 26, "Synthwave Demo Offline", "about:video");
    add_item(BITEM_BTN_HTML, 278, y, 210, 26, "Abrir Midia Local", "about:media");
    y += 34;

    add_item(BITEM_HR, 16, y, vp - 32, 1, "", NULL); y += 10;
    add_item(BITEM_H2, 16, y, vp - 32, 20, "Como assistir YouTube de verdade?", NULL); y += 22;
    add_item(BITEM_TEXT, 16, y, vp - 32, 18, "YouTube usa H.264/VP9/AV1 + DRM + JS (~250 MB). No OS (384 KB):", NULL); y += 19;
    add_item(BITEM_TEXT, 16, y, vp - 32, 18, "Use a aba 'Navegador' no Studio para YouTube e web completa", NULL); y += 19;
    add_item(BITEM_TEXT, 16, y, vp - 32, 18, "ou converta qualquer MP4/WebM para .AEV1 e salve em /VIDEOS!", NULL); y += 22;
    add_item(BITEM_LINK, 16, y, 360, 18, "Drivers Compaq C700 (DriverScape) ->", "https://www.driverscape.com/manufacturers/hp/laptops-desktops/compaq-presario-c700"); y += 20;
    add_item(BITEM_LINK, 16, y, 320, 18, "Demo online HTTPS (demo.aev) ->", AETHER_DEMO_AEV);
    k_strcpy(g_status, "AetherTube pronto (FAT32 /VIDEOS ativo)");
}

static void build_media_storage(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    js_reset();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;
    clear_tab_tls(t);
    k_strcpy(t->title, "Midia Local (RAMFS)");

    int vp = g_last_vp_w > 320 ? g_last_vp_w : 640;
    int y = 14;
    add_item(BITEM_H1, 16, y, vp - 32, 34, "Armazenamento Local", NULL); y += 40;
    add_item(BITEM_TEXT, 16, y, vp - 32, 18, "Clique em qualquer imagem (.BMP), video (.AEV) ou texto (.TXT/.HTML):", NULL); y += 24;

    int found = 0;
    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
        const ramfs_file_t *f = ramfs_get(i);
        if (!f || !f->used) continue;
        found++;
        char line[BR_LINE_TEXT], sz[16], href[BR_HREF_CAP];
        k_utoa(f->size, sz, 10);
        k_strcpy(line, f->name);
        k_strcat(line, "  ("); k_strcat(line, sz); k_strcat(line, " bytes)");
        k_strcpy(href, "ramfs:");
        k_strcat(href, f->name);
        add_item(BITEM_LINK, 22, y, 420, 18, line, href);
        y += 21;
    }
    if (found == 0) {
        add_item(BITEM_TEXT, 22, y, 400, 18, "(Nenhum arquivo no RAMFS ainda)", NULL); y += 24;
    }

    y += 10;
    add_item(BITEM_HR, 16, y, vp - 32, 1, "", NULL); y += 12;
    add_item(BITEM_BOLD, 16, y, 420, 18, "Testar midia online via HTTPS (leankernel-os.ai.studio):", NULL); y += 22;
    add_item(BITEM_LINK, 22, y, 380, 18, "- Imagem BMP: /aether/logo.bmp", "https://" AETHER_APP_HOST "/aether/logo.bmp"); y += 20;
    add_item(BITEM_LINK, 22, y, 380, 18, "- Imagem BMP: /aether/desktop.bmp", "https://" AETHER_APP_HOST "/aether/desktop.bmp"); y += 20;
    add_item(BITEM_LINK, 22, y, 380, 18, "- Video AEV1: /aether/demo.aev", AETHER_DEMO_AEV); y += 20;
    add_item(BITEM_LINK, 22, y, 380, 18, "- Video Demo Offline + Som", "about:video");
    k_strcpy(g_status, "Arquivos do armazenamento local listados");
}

static void add_result_card(int *y_io, const char *title, const char *url_disp, const char *snip, const char *href) {
    int y = *y_io;
    add_item(BITEM_LINK, 16, y, 560, 19, title, href); y += 19;
    add_item_col(BITEM_TEXT, 16, y, 560, 16, RGB(21, 128, 61), url_disp, NULL); y += 17;
    add_item(BITEM_TEXT, 16, y, 560, 18, snip, NULL); y += 26;
    *y_io = y;
}

static void build_google_results(const char *query, int *y_io) {
    char lower[80]; int li = 0;
    for (int i = 0; query[i] && li < (int)sizeof(lower) - 1; i++) lower[li++] = k_tolower(query[i]);
    lower[li] = '\0';

    char ddg_url[140];
    k_strcpy(ddg_url, "https://html.duckduckgo.com/html/?q=");
    for (int i = 0; query[i] && k_strlen(ddg_url) < sizeof(ddg_url) - 2; i++) {
        char chs[2] = { query[i] == ' ' ? '+' : query[i], 0 };
        k_strcat(ddg_url, chs);
    }
    add_item(BITEM_BTN_HTML, 16, *y_io, 270, 26, "Buscar na Web Real (HTTPS)", ddg_url);
    *y_io += 34;

    if (k_strstr(lower, "youtube") || k_strstr(lower, "video") || k_strstr(lower, "filme")) {
        add_result_card(y_io, "AetherTube - Videos AEV1 & Demo + Audio", "about:youtube",
                        "Assista videos reais via HTTPS ou offline no Compaq Presario C700.", "about:youtube");
    }
    if (k_strstr(lower, "jogo") || k_strstr(lower, "game") || k_strstr(lower, "snake") ||
        k_strstr(lower, "2048") || k_strstr(lower, "pong") || k_strstr(lower, "breakout") || k_strstr(lower, "tetris")) {
        add_result_card(y_io, "Central de Jogos Arcade - 11 Jogos Nativos (Offline)", "about:games",
                        "Snake Pro, 2048, Breakout, Pong, Tetris Pro, Flappy, Pinball e mais.", "about:games");
    }
    if (k_strstr(lower, "app") || k_strstr(lower, "prog") || k_strstr(lower, "hex") ||
        k_strstr(lower, "bench") || k_strstr(lower, "fractal") || k_strstr(lower, "cal") || k_strstr(lower, "fonte")) {
        add_result_card(y_io, "Catalogo de Aplicativos & Utilitarios Nativos", "about:apps",
                        "Inspetor Hex, Calendario RTC, Fractais 32-bit, Benchmark, Painel e Terminal.", "about:apps");
    }
    if (k_strstr(lower, "js") || k_strstr(lower, "script") || k_strstr(lower, "calc")) {
        add_result_card(y_io, "Laboratorio MiniJS - Avaliador JavaScript Local", "about:js",
                        "Execute expressoes JS direto na barra de endereco com js:2+2*10", "about:js");
    }
    if (k_strstr(lower, "doc") || k_strstr(lower, "ajuda") || k_strstr(lower, "novidad") || k_strstr(lower, "3.11")) {
        add_result_card(y_io, "Notas da Versao Aether-x86 v" AETHER_VERSION_STR, "about:docs",
                        "Novas fontes AA, correcoes de bugs, 8 novos jogos/apps e portais offline.", "about:docs");
    }

    char t1[BR_LINE_TEXT];
    k_strcpy(t1, query); k_strcat(t1, " - Abrir Portal AI Studio & Midia (HTTPS)");
    add_result_card(y_io, t1, AETHER_PORTAL_URL, "Inclui MiniJS ao vivo, imagens BMP e video AEV1 real.", AETHER_PORTAL_URL);
}

static void build_google_portal(const char *query) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    js_reset();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;
    g_google_editing = false;
    clear_tab_tls(t);

    if (!query || !query[0]) {
        k_strcpy(t->title, "Google");
        k_strcpy(g_google_query, "");
        g_google_len = 0;

        int vp = g_last_vp_w > 320 ? g_last_vp_w : 640;
        int cx = vp / 2;
        add_item(BITEM_LINK, vp - 210, 10, 62, 16, "AIStudio", AETHER_PORTAL_URL);
        add_item(BITEM_LINK, vp - 140, 10, 60, 16, "YouTube", "about:youtube");
        add_item(BITEM_LINK, vp - 70,  10, 46, 16, "Midia", "about:media");

        add_item(BITEM_GOOGLE_LOGO, cx - 72, 46, 150, 48, "Google", NULL);
        int sw = vp > 560 ? 480 : (vp - 48);
        add_item(BITEM_GOOGLE_INPUT, cx - sw / 2, 106, sw, 32, g_google_query, NULL);
        add_item(BITEM_GOOGLE_BTN_SEARCH, cx - 146, 150, 140, 28, "Pesquisa Google", NULL);
        add_item(BITEM_GOOGLE_BTN_LUCKY,  cx + 6,   150, 140, 28, "Estou com sorte", NULL);

        int y = 198;
        add_item(BITEM_BOLD, 24, y, 420, 18, "Destaques com MiniJS, Imagens BMP e Videos:", NULL); y += 22;
        add_item(BITEM_LINK, 28, y, 460, 18, "- Portal Google AI Studio (JS + BMP + Video)", AETHER_PORTAL_URL); y += 20;
        add_item(BITEM_LINK, 28, y, 460, 18, "- AetherTube (Assistir demo.aev via HTTPS)", "about:youtube"); y += 20;
        add_item(BITEM_LINK, 28, y, 460, 18, "- Video Offline Animado + Audio Intel HDA", "about:video"); y += 20;
        add_item(BITEM_LINK, 28, y, 460, 18, "- Verificar Atualizacao OTA Oficial", "https://" AETHER_APP_HOST "/ota/manifest.txt");
        k_strcpy(g_status, "Google pronto (MiniJS + Imagens BMP + Video AEV1)");
    } else {
        k_strncpy(g_google_query, query, sizeof(g_google_query) - 1);
        g_google_len = (int)k_strlen(g_google_query);
        char tb[36]; k_strncpy(tb, query, 24); k_strcat(tb, " - Google");
        k_strncpy(t->title, tb, sizeof(t->title));

        int y = 10;
        add_item(BITEM_GOOGLE_LOGO, 14, y, 98, 24, "Google", "about:google");
        add_item(BITEM_GOOGLE_INPUT, 118, y, 360, 26, g_google_query, NULL);
        add_item(BITEM_GOOGLE_BTN_SEARCH, 486, y, 76, 26, "Buscar", NULL);
        y += 34;
        add_item(BITEM_HR, 14, y, 600, 1, "", NULL); y += 8;
        build_google_results(query, &y);
        k_strcpy(g_status, "Resultados da Pesquisa Google");
    }
}

static void build_about_help(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    js_reset();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;
    k_strcpy(t->title, "Ajuda & Recursos v3.10");
    clear_tab_tls(t);

    int y = 14;
    add_item(BITEM_H1, 14, y, 560, 34, "AetherChrome v3.10", NULL); y += 40;
    add_item(BITEM_BADGE_OK, 14, y, 600, 26,
             "HTTPS TLS 1.2 (CA X.509) + GZIP + MiniJS v2 + PNG/BMP + AEV1", NULL); y += 34;
    add_item(BITEM_BULLET, 20, y, 580, 18, "MiniJS v2: precedencia, if/else, for/while, Math.*, DOM e console.log.", NULL); y += 21;
    add_item(BITEM_BULLET, 20, y, 580, 18, "Imagens <img src='...png/.bmp'> renderizam pixels reais (RFC 2083).", NULL); y += 21;
    add_item(BITEM_BULLET, 20, y, 580, 18, "Videos .AEV1 rodam com Play/Pause/Som Intel HDA + PC Speaker.", NULL); y += 21;
    add_item(BITEM_BULLET, 20, y, 580, 18, "Nota honesta: V8/React/Wasm (AI Studio IDE) e H.264/DRM (YouTube)", NULL); y += 19;
    add_item(BITEM_TEXT,   20, y, 580, 18, "exigem ~250 MB; use o portal leve e converta MP4 -> AEV com ffmpeg.", NULL); y += 28;
    add_item(BITEM_LINK, 14, y, 360, 20, "Abrir Portal AI Studio (JS + PNG/BMP + Video) ->", AETHER_PORTAL_URL); y += 22;
    add_item(BITEM_LINK, 14, y, 300, 20, "Abrir AetherTube ->", "about:youtube"); y += 22;
    add_item(BITEM_LINK, 14, y, 300, 20, "<- Voltar para Nova Guia", "about:home");
}

static bool try_render_ota_manifest(const char *body, const char *url) {
    const char *p_code = k_strstr(body, "CODE=");
    const char *p_ver  = k_strstr(body, "VERSION=");
    if (!p_code || !p_ver) return false;

    uint32_t rcode = (uint32_t)k_atoi(p_code + 5);
    char rver[24]; int vi = 0;
    const char *pv = p_ver + 8;
    while (*pv && *pv != '\n' && *pv != '\r' && vi < 22) rver[vi++] = *pv++;
    rver[vi] = '\0';

    br_tab_t *t = cur_tab();
    g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
    k_strcpy(t->title, "Status OTA Aether-x86");

    int y = 14;
    add_item(BITEM_H1, 14, y, 540, 34, "Verificador do Site Oficial", NULL); y += 40;
    add_item(BITEM_CODE, 14, y, 580, 24, url, NULL); y += 32;
    if (rcode <= AETHER_VERSION_CODE) {
        char okb[88];
        k_strcpy(okb, "SISTEMA ATUALIZADO! v" AETHER_VERSION_STR " (servidor: v");
        k_strcat(okb, rver); k_strcat(okb, ")");
        add_item(BITEM_BADGE_OK, 14, y, 580, 26, okb, NULL); y += 34;
        k_strcpy(g_status, "Site verificado: SISTEMA ATUALIZADO!");
    } else {
        char wb[88];
        k_strcpy(wb, "NOVA VERSAO DISPONIVEL: v"); k_strcat(wb, rver);
        add_item(BITEM_BADGE_WARN, 14, y, 580, 26, wb, NULL); y += 34;
        updater_set_url(url);
        add_item(BITEM_BTN_OTA, 14, y, 300, 30, "Atualizar Agora e Reiniciar OS", NULL); y += 38;
        k_strcpy(g_status, "Nova atualizacao disponivel!");
    }
    add_item(BITEM_LINK, 14, y, 220, 20, "<- Nova Guia", "about:home");
    return true;
}

/* -------------------------------------------------------------------------- */
/* HTML5-like Layout Parser with Inline MiniJS & Real BMP Image Loading       */
/* -------------------------------------------------------------------------- */
static void emit_wrapped_text(uint8_t kind, const char *raw_txt, const char *href,
                              const char *elem_id, int max_cols, int *y_io) {
    char buf[BR_LINE_TEXT];
    int len = (int)k_strlen(raw_txt);
    int pos = 0;
    int scale = (kind == BITEM_H1) ? 2 : 1;
    int line_h = (kind == BITEM_H1) ? 34 : ((kind == BITEM_H2) ? 23 : 19);
    int char_px = 8 * scale;
    int cols = max_cols / scale;
    if (cols < 20) cols = 20;
    if (cols >= BR_LINE_TEXT) cols = BR_LINE_TEXT - 1;
    bool first = true;

    while (pos < len && g_item_count < BR_MAX_ITEMS) {
        while (pos < len && raw_txt[pos] == ' ') pos++;
        if (pos >= len) break;

        int take = cols;
        if (pos + take >= len) {
            take = len - pos;
        } else {
            int brk = take;
            while (brk > 8 && raw_txt[pos + brk] != ' ') brk--;
            if (brk > 8) take = brk;
        }

        int j = 0;
        for (int i = 0; i < take && j < BR_LINE_TEXT - 1; i++) buf[j++] = raw_txt[pos + i];
        while (j > 0 && buf[j - 1] == ' ') j--;
        buf[j] = '\0';

        if (j > 0) {
            int x = (kind == BITEM_BULLET) ? 26 : 16;
            int idx = g_item_count;
            add_item(kind, x, *y_io, j * char_px, line_h, buf, href);
            if (first && elem_id && elem_id[0]) {
                js_register_id(elem_id, idx);
                first = false;
            }
            *y_io += line_h;
        }
        pos += take;
    }
}

static void parse_attr_val(const char *tag_start, const char *attr, char *out, int cap) {
    out[0] = '\0';
    int alen = (int)k_strlen(attr);
    const char *p = tag_start;
    while (*p && *p != '>') {
        if (k_strncmp(p, attr, (uint32_t)alen) == 0 && p[alen] == '=') {
            if (p > tag_start && !k_isspace(p[-1])) { p++; continue; }
            p += alen + 1;
            char q = 0;
            if (*p == '"' || *p == '\'') q = *p++;
            int i = 0;
            while (*p && *p != '>' && (q ? *p != q : !k_isspace(*p)) && i < cap - 1) {
                out[i++] = *p++;
            }
            out[i] = '\0';
            return;
        }
        p++;
    }
}

static char g_hidden[16][24];
static int  g_nhidden;

/* Guarda as classes com display:none declaradas em <style> (".nome{...}") */
static void collect_hidden(const char *h) {
    g_nhidden = 0;
    const char *p = k_strstr(h, "<style");
    const char *end = p ? k_strstr(p, "</style") : NULL;
    for (; p && end && p < end && g_nhidden < 16; p++) {
        if (*p != '.') continue;
        char name[24]; int n = 0;
        const char *q = p + 1;
        while (q < end && n < 23 && (k_isalpha(*q) || k_isdigit(*q) || *q == '-' || *q == '_')) name[n++] = *q++;
        name[n] = 0;
        while (q < end && k_isspace(*q)) q++;
        if (!n || *q != '{') continue;
        for (; q < end && *q != '}'; q++) {
            if (k_strncmp(q, "display:none", 12) == 0 || k_strncmp(q, "display: none", 13) == 0) {
                k_strcpy(g_hidden[g_nhidden++], name);
                break;
            }
        }
    }
}

static bool tag_is_hidden(const char *tag_start) {
    char v[96];
    v[0] = 0;
    parse_attr_val(tag_start, "style", v, sizeof(v));
    if (k_strstr(v, "display:none") || k_strstr(v, "display: none")) return true;
    v[0] = 0;
    parse_attr_val(tag_start, "class", v, sizeof(v));
    for (char *c = v; *c; ) {
        char *e = c;
        while (*e && !k_isspace(*e)) e++;
        for (int i = 0; i < g_nhidden; i++)
            if ((int)k_strlen(g_hidden[i]) == (int)(e - c) && k_strncmp(c, g_hidden[i], (uint32_t)(e - c)) == 0) return true;
        c = *e ? e + 1 : e;
    }
    return false;
}

/* Pula o conteudo ate o fechamento da tag (contando aninhamento) */
static uint32_t skip_element(const char *h, uint32_t i, const char *tag) {
    uint32_t n = (uint32_t)k_strlen(tag);
    int depth = 1;
    for (; h[i] && depth; i++) {
        if (h[i] != '<') continue;
        bool close = h[i + 1] == '/';
        const char *p = h + i + (close ? 2 : 1);
        uint32_t k = 0;
        while (k < n && k_tolower(p[k]) == tag[k]) k++;
        if (k == n && (p[n] == '>' || k_isspace(p[n]))) depth += close ? -1 : 1;
    }
    while (h[i] && h[i - 1] != '>') i++;
    return i;
}

static void parse_html_document(const char *html, const char *base_url, int vp_w) {
    br_tab_t *t = cur_tab();
    js_reset();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;

    int usable_w = vp_w - 44;
    if (usable_w < 240) usable_w = 240;
    int max_cols = usable_w / 8;

    int y = 14;
    bool in_skip  = false;
    bool in_title = false;
    bool in_link  = false;
    uint8_t cur_kind = BITEM_TEXT;
    char cur_href[BR_HREF_CAP] = "";
    char cur_id[24] = "";
    char acc[512];
    int  acc_len = 0;
    int  title_len = 0;

    #define FLUSH_ACC() do { \
        if (acc_len > 0) { \
            acc[acc_len] = '\0'; \
            char *tr = k_trim(acc); \
            if (tr[0]) emit_wrapped_text(cur_kind, tr, in_link ? cur_href : NULL, cur_id, max_cols, &y); \
            acc_len = 0; \
            cur_id[0] = '\0'; \
        } \
    } while (0)

    collect_hidden(html);
    uint32_t i = 0;
    while (html[i] && g_item_count < BR_MAX_ITEMS) {
        if (html[i] == '<' && html[i + 1] == '!' && html[i + 2] == '-' && html[i + 3] == '-') {
            i += 4;
            while (html[i] && !(html[i] == '-' && html[i + 1] == '-' && html[i + 2] == '>')) i++;
            if (html[i]) i += 3;
            continue;
        }

        if (html[i] == '<') {
            const char *tag_start = html + i + 1;
            uint32_t t0 = i + 1;
            char tag[32]; int ti = 0;
            while (html[t0] && html[t0] != '>' && !k_isspace(html[t0]) && ti < 30) {
                tag[ti++] = k_tolower(html[t0++]);
            }
            tag[ti] = '\0';

            char found_href[BR_HREF_CAP]; found_href[0] = '\0';
            char found_alt[BR_LINE_TEXT]; found_alt[0] = '\0';
            char found_src[BR_HREF_CAP];  found_src[0] = '\0';
            char found_id[24];            found_id[0] = '\0';
            if (k_strcmp(tag, "a") == 0) parse_attr_val(tag_start, "href", found_href, sizeof(found_href));
            if (k_strcmp(tag, "img") == 0) {
                parse_attr_val(tag_start, "alt", found_alt, sizeof(found_alt));
                parse_attr_val(tag_start, "src", found_src, sizeof(found_src));
            }
            if (k_strcmp(tag, "script") == 0) {
                parse_attr_val(tag_start, "src", found_src, sizeof(found_src));
            }
            parse_attr_val(tag_start, "id", found_id, sizeof(found_id));

            while (html[i] && html[i] != '>') i++;
            if (html[i] == '>') i++;

            if ((!k_strcmp(tag, "div") || !k_strcmp(tag, "p") || !k_strcmp(tag, "span") ||
                 !k_strcmp(tag, "section") || !k_strcmp(tag, "ul")) && tag_is_hidden(tag_start)) {
                i = skip_element(html, i, tag);
                continue;
            }

            /* Inline <script> execution via MiniJS */
            if (k_strcmp(tag, "script") == 0) {
                FLUSH_ACC();
                uint32_t s_start = i;
                while (html[i]) {
                    if (html[i] == '<' && html[i + 1] == '/' &&
                        (html[i + 2] == 's' || html[i + 2] == 'S') &&
                        (html[i + 3] == 'c' || html[i + 3] == 'C') &&
                        (html[i + 4] == 'r' || html[i + 4] == 'R') &&
                        (html[i + 5] == 'i' || html[i + 5] == 'I') &&
                        (html[i + 6] == 'p' || html[i + 6] == 'P') &&
                        (html[i + 7] == 't' || html[i + 7] == 'T')) {
                        break;
                    }
                    i++;
                }
                uint32_t s_len = i - s_start;
                if (!found_src[0] && s_len > 0 && s_len < 4096) {
                    minijs_exec_block(html + s_start, s_len, usable_w, &y);
                }
                while (html[i] && html[i] != '>') i++;
                if (html[i] == '>') i++;
                continue;
            }

            if (k_strcmp(tag, "style") == 0 || k_strcmp(tag, "head") == 0 ||
                k_strcmp(tag, "svg") == 0 || k_strcmp(tag, "noscript") == 0) {
                in_skip = true;
            } else if (k_strcmp(tag, "/style") == 0 || k_strcmp(tag, "/head") == 0 ||
                       k_strcmp(tag, "/svg") == 0 || k_strcmp(tag, "/noscript") == 0) {
                in_skip = false;
            } else if (k_strcmp(tag, "title") == 0) {
                in_title = true; title_len = 0;
            } else if (k_strcmp(tag, "/title") == 0) {
                in_title = false; t->title[title_len] = '\0';
            } else if (k_strcmp(tag, "h1") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_H1; y += 6;
                if (found_id[0]) k_strncpy(cur_id, found_id, sizeof(cur_id));
            } else if (k_strcmp(tag, "/h1") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_TEXT; y += 8;
            } else if (k_strcmp(tag, "h2") == 0 || k_strcmp(tag, "h3") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_H2; y += 4;
                if (found_id[0]) k_strncpy(cur_id, found_id, sizeof(cur_id));
            } else if (k_strcmp(tag, "/h2") == 0 || k_strcmp(tag, "/h3") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_TEXT; y += 4;
            } else if (k_strcmp(tag, "b") == 0 || k_strcmp(tag, "strong") == 0) {
                if (!in_link) { FLUSH_ACC(); cur_kind = BITEM_BOLD; }
            } else if (k_strcmp(tag, "/b") == 0 || k_strcmp(tag, "/strong") == 0) {
                if (!in_link) { FLUSH_ACC(); cur_kind = BITEM_TEXT; }
            } else if (k_strcmp(tag, "p") == 0 || k_strcmp(tag, "div") == 0 ||
                       k_strcmp(tag, "tr") == 0 || k_strcmp(tag, "header") == 0 ||
                       k_strcmp(tag, "section") == 0 || k_strcmp(tag, "footer") == 0) {
                FLUSH_ACC(); y += 4;
                if (found_id[0]) k_strncpy(cur_id, found_id, sizeof(cur_id));
            } else if (k_strcmp(tag, "/p") == 0 || k_strcmp(tag, "/div") == 0 ||
                       k_strcmp(tag, "/tr") == 0 || k_strcmp(tag, "/header") == 0 ||
                       k_strcmp(tag, "/section") == 0 || k_strcmp(tag, "/footer") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_TEXT; y += 4;
            } else if (k_strcmp(tag, "td") == 0 || k_strcmp(tag, "th") == 0) {
                if (acc_len > 0 && acc_len < (int)sizeof(acc) - 4) {
                    k_strncpy(acc + acc_len, " | ", 4); acc_len += 3;
                }
            } else if (k_strcmp(tag, "br") == 0 || k_strcmp(tag, "br/") == 0) {
                FLUSH_ACC(); y += 6;
            } else if (k_strcmp(tag, "hr") == 0 || k_strcmp(tag, "hr/") == 0) {
                FLUSH_ACC(); add_item(BITEM_HR, 16, y + 4, usable_w, 2, "", NULL); y += 14;
            } else if (k_strcmp(tag, "li") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_BULLET;
            } else if (k_strcmp(tag, "/li") == 0 || k_strcmp(tag, "/ul") == 0 || k_strcmp(tag, "/ol") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_TEXT;
            } else if (k_strcmp(tag, "pre") == 0 || k_strcmp(tag, "code") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_CODE;
            } else if (k_strcmp(tag, "/pre") == 0 || k_strcmp(tag, "/code") == 0) {
                FLUSH_ACC(); cur_kind = BITEM_TEXT;
            } else if (k_strcmp(tag, "img") == 0 && !in_skip) {
                FLUSH_ACC();
                bool loaded = false;
                if (found_src[0] && g_bmp_slots_used < 2 &&
                    (has_bmp_ext_or_query(found_src) || has_png_ext_or_query(found_src))) {
                    char iurl[160];
                    resolve_url(base_url, found_src, iurl, sizeof(iurl));
                    int slot = g_bmp_slots_used;
                    if (load_img_into_slot(iurl, slot)) {
                        g_bmp_slots_used++;
                        int dw = g_bmp[slot].w * (g_bmp[slot].w <= 180 ? 2 : 1);
                        int dh = g_bmp[slot].h * (g_bmp[slot].w <= 180 ? 2 : 1);
                        if (dw > usable_w) { dh = (dh * usable_w) / dw; dw = usable_w; }
                        if (dh > 220) { dw = (dw * 220) / dh; dh = 220; }
                        add_item_col(BITEM_IMG_BMP, 16, y + 4, dw, dh, (uint32_t)slot,
                                     found_alt[0] ? found_alt : (g_img_is_png[slot] ? "PNG" : "BMP"), iurl);
                        y += dh + 12;
                        loaded = true;
                    }
                }
                if (!loaded) {
                    char ib[BR_LINE_TEXT];
                    k_strcpy(ib, "[IMG] ");
                    k_strcat(ib, found_alt[0] ? found_alt : "imagem");
                    add_item(BITEM_IMG_ALT, 16, y + 2, (int)k_strlen(ib) * 8 + 18, 22, ib,
                             found_src[0] ? found_src : NULL);
                    y += 28;
                }
            } else if (k_strcmp(tag, "a") == 0 && found_href[0]) {
                FLUSH_ACC();
                in_link = true;
                cur_kind = BITEM_LINK;
                k_strncpy(cur_href, found_href, BR_HREF_CAP);
            } else if (k_strcmp(tag, "/a") == 0) {
                FLUSH_ACC();
                in_link = false;
                cur_kind = BITEM_TEXT;
                cur_href[0] = '\0';
            }
            continue;
        }

        char c = decode_next_char(html, &i);
        if (in_title) {
            if (c != '\r' && c != '\n' && title_len < (int)sizeof(t->title) - 1) t->title[title_len++] = c;
            continue;
        }
        if (in_skip) continue;
        if (c == '\r' || c == '\n' || c == '\t') c = ' ';
        if (c == ' ' && (acc_len == 0 || acc[acc_len - 1] == ' ')) continue;
        if (acc_len < (int)sizeof(acc) - 1) acc[acc_len++] = c;
        else FLUSH_ACC();
    }
    FLUSH_ACC();
    #undef FLUSH_ACC

    if (g_item_count == 0) {
        add_item(BITEM_TEXT, 16, 18, usable_w, 20, "(Pagina sem texto visivel ou renderizada via JS pesado)", NULL);
    }
    if (!t->title[0]) k_strncpy(t->title, t->url, sizeof(t->title));
}

static void push_history(const char *url) {
    br_tab_t *t = cur_tab();
    if (t->hist_pos >= 0 && k_strcmp(t->hist[t->hist_pos], url) == 0) return;
    if (t->hist_pos + 1 < BR_HIST_MAX) t->hist_pos++;
    else for (int i = 1; i < BR_HIST_MAX; i++) k_strcpy(t->hist[i - 1], t->hist[i]);
    k_strncpy(t->hist[t->hist_pos], url, 160);
    t->hist_count = t->hist_pos + 1;
}

static void open_direct_media(const char *full, bool is_ramfs) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    js_reset();
    g_item_count = 0;
    g_content_h  = 0;
    t->scroll_y  = 0;

    if (has_bmp_ext_or_query(full) || has_png_ext_or_query(full)) {
        if (!load_img_into_slot(full, 0)) {
            add_item(BITEM_BADGE_WARN, 16, 20, 560, 26,
                     "Falha ao abrir imagem (use PNG 8-bit nao-interlaced ou BMP 24/32-bit).", NULL);
            k_strcpy(g_status, "Erro ao abrir imagem PNG/BMP");
            return;
        }
        g_bmp_slots_used = 1;
        if (!is_ramfs && k_strncmp(full, "fat32:", 6) != 0) save_tab_tls(t);
        const char *fmt = g_img_is_png[0] ? "PNG" : "BMP";
        k_strcpy(t->title, g_img_is_png[0] ? "Imagem PNG" : "Imagem BMP");
        int vp = g_last_vp_w > 360 ? g_last_vp_w : 640;
        int dw = g_bmp[0].w * (g_bmp[0].w <= 200 ? 2 : 1);
        int dh = g_bmp[0].h * (g_bmp[0].w <= 200 ? 2 : 1);
        if (dw > vp - 48) { dh = (dh * (vp - 48)) / dw; dw = vp - 48; }
        if (dh > 280) { dw = (dw * 280) / dh; dh = 280; }
        char info[64], wb[12], hb[12];
        k_utoa((uint32_t)g_bmp[0].w, wb, 10);
        k_utoa((uint32_t)g_bmp[0].h, hb, 10);
        k_strcpy(info, "Imagem "); k_strcat(info, fmt); k_strcat(info, " Real: ");
        k_strcat(info, wb); k_strcat(info, "x"); k_strcat(info, hb);
        add_item(BITEM_H2, 16, 12, vp - 32, 22, info, NULL);
        add_item_col(BITEM_IMG_BMP, (vp - dw) / 2, 42, dw, dh, 0, info, full);
        add_item(BITEM_LINK, 16, 52 + dh, 220, 18, "<- Voltar", "about:media");
        k_strcpy(g_status, info);
        return;
    }

    if (ends_with_ci(full, ".aev")) {
        uint8_t *dst = media_slot_ptr(0);
        uint32_t cap = media_slot_cap(0);
        uint32_t rx = 0;
        bool ok = false;
        bool is_fat32 = (k_strncmp(full, "fat32:", 6) == 0);
        if (is_ramfs) {
            int idx = ramfs_find(full + 6);
            if (idx >= 0) {
                const ramfs_file_t *f = ramfs_get(idx);
                if (f && f->size <= cap) { memcpy(dst, f->data, f->size); rx = f->size; ok = true; }
            }
        } else if (is_fat32) {
            k_strcpy(g_status, "Lendo video AEV1 do disco FAT32...");
            fat32_entry_t fst;
            if (fat32_is_mounted() && fat32_stat(full + 6, &fst) && !fst.is_dir &&
                fst.size >= sizeof(aev_hdr_t) && fst.size <= BR_VID_DYN_CAP) {
                if (fst.size > cap) {
                    g_vid_dyn = (uint8_t *)kmalloc(fst.size);
                    if (g_vid_dyn) {
                        dst = g_vid_dyn;
                        cap = fst.size;
                        g_vid_dyn_len = fst.size;
                    }
                }
                ok = fat32_read_file(full + 6, dst, cap, &rx);
            }
        } else {
            uint8_t *dyn = (uint8_t *)kmalloc(2U * 1024U * 1024U);
            if (dyn) {
                g_vid_dyn = dyn;
                dst = dyn;
                cap = 2U * 1024U * 1024U;
                g_vid_dyn_len = cap;
            }
            int st = 0;
            k_strcpy(g_status, "Baixando video AEV1 via HTTPS/HTTP...");
            ok = net_http_download(full, dst, cap - 1U, &rx, &st, true, false) && st == 200;
            if (ok) save_tab_tls(t);
        }
        if (!ok || rx < sizeof(aev_hdr_t)) {
            if (g_vid_dyn) { kfree(g_vid_dyn); g_vid_dyn = NULL; g_vid_dyn_len = 0; }
            add_item(BITEM_BADGE_WARN, 16, 20, 520, 26,
                     is_fat32 ? "Falha ao ler video AEV1 do FAT32." : "Falha ao baixar video AEV1.", NULL);
            k_strcpy(g_status, "Erro ao carregar video AEV1");
            return;
        }
        const aev_hdr_t *hdr = (const aev_hdr_t *)dst;
        if (hdr->magic[0] != 'A' || hdr->magic[1] != 'E' || hdr->magic[2] != 'V' || hdr->magic[3] != '1') {
            if (g_vid_dyn) { kfree(g_vid_dyn); g_vid_dyn = NULL; g_vid_dyn_len = 0; }
            add_item(BITEM_BADGE_WARN, 16, 20, 520, 26, "Formato invalido (esperado cabecalho AEV1).", NULL);
            return;
        }
        build_video_player((is_ramfs || is_fat32) ? (full + 6) : "Video AEV1 (HTTPS)", false,
                           hdr->width, hdr->height, hdr->fps, hdr->frame_count, rx);
        return;
    }
}

static bool launch_app_url(const char *name) {
    if (k_strcasecmp(name, "snake") == 0)          { gui_open_app(WIN_SNAKE); return true; }
    if (k_strcasecmp(name, "2048") == 0)           { gui_open_app(WIN_2048); return true; }
    if (k_strcasecmp(name, "breakout") == 0)       { gui_open_app(WIN_BREAKOUT); return true; }
    if (k_strcasecmp(name, "pong") == 0)           { gui_open_app(WIN_PONG); return true; }
    if (k_strcasecmp(name, "tetris") == 0)         { gui_open_app(WIN_TETRIS); return true; }
    if (k_strcasecmp(name, "flappy") == 0)         { gui_open_app(WIN_FLAPPY); return true; }
    if (k_strcasecmp(name, "pinball") == 0)        { gui_open_app(WIN_PINBALL); return true; }
    if (k_strcasecmp(name, "minicraft") == 0)      { gui_open_app(WIN_MINICRAFT); return true; }
    if (k_strcasecmp(name, "mines") == 0)          { gui_open_app(WIN_MINES); return true; }
    if (k_strcasecmp(name, "solitaire") == 0)      { gui_open_app(WIN_SOLITAIRE); return true; }
    if (k_strcasecmp(name, "hex") == 0)            { gui_open_app(WIN_HEXVIEW); return true; }
    if (k_strcasecmp(name, "calendar") == 0)       { gui_open_app(WIN_CALENDAR); return true; }
    if (k_strcasecmp(name, "fractal") == 0)        { gui_open_app(WIN_FRACTAL); return true; }
    if (k_strcasecmp(name, "bench") == 0)          { gui_open_app(WIN_BENCH); return true; }
    if (k_strcasecmp(name, "piano") == 0)          { gui_open_app(WIN_PIANO); return true; }
    if (k_strcasecmp(name, "paint") == 0)          { gui_open_app(WIN_PAINT); return true; }
    if (k_strcasecmp(name, "calc") == 0)           { gui_open_app(WIN_CALC); return true; }
    if (k_strcasecmp(name, "notepad") == 0)        { gui_open_app(WIN_NOTEPAD); return true; }
    if (k_strcasecmp(name, "files") == 0)          { gui_open_app(WIN_FILES); return true; }
    if (k_strcasecmp(name, "cmd") == 0)            { gui_open_app(WIN_CMD); return true; }
    if (k_strcasecmp(name, "control") == 0)        { gui_open_app(WIN_CONTROL); return true; }
    if (k_strcasecmp(name, "tasks") == 0)          { gui_open_app(WIN_TASKS); return true; }
    if (k_strcasecmp(name, "wifi") == 0)           { gui_open_app(WIN_WIFI); return true; }
    if (k_strcasecmp(name, "cs") == 0)             { gui_open_app(WIN_CS); return true; }
    if (k_strcasecmp(name, "exeport") == 0 || k_strcasecmp(name, "exeporter") == 0) {
        gui_open_app(WIN_EXEPORTR); return true;
    }
    return false;
}

static void build_games_portal(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
    k_strcpy(t->title, "Jogos Arcade Offline");
    k_strcpy(g_status, "11 jogos nativos disponiveis offline!");
    add_item(BITEM_H1, 16, 14, 560, 32, "Central de Jogos Arcade - Aether-x86", NULL);
    add_item(BITEM_TEXT, 16, 48, 580, 18, "Clique em qualquer jogo abaixo para abrir a janela nativa:", NULL);
    static const struct { const char *name; const char *href; uint32_t col; } gm[8] = {
        { "Snake Pro",       "app:snake",     RGB(22, 163, 74)  },
        { "2048 Puzzle",     "app:2048",      RGB(234, 88, 12)  },
        { "Breakout Arcade", "app:breakout",  RGB(37, 99, 235)  },
        { "Pong Classic",    "app:pong",      RGB(14, 116, 144) },
        { "Tetris Pro",      "app:tetris",    RGB(124, 58, 237) },
        { "Flappy Aether",   "app:flappy",    RGB(217, 119, 6)  },
        { "3D Pinball",      "app:pinball",   RGB(185, 28, 28)  },
        { "Minicraft 3D",    "app:minicraft", RGB(21, 128, 61)  },
    };
    for (int i = 0; i < 8; i++) {
        int col = i % 4, row = i / 4;
        add_item_col(BITEM_TILE, 16 + col * 144, 78 + row * 80, 132, 66, gm[i].col, gm[i].name, gm[i].href);
    }
    add_item(BITEM_LINK, 16, 250, 260, 20, "Abrir Campo Minado ->", "app:mines");
    add_item(BITEM_LINK, 16, 274, 260, 20, "Abrir Paciencia ->", "app:solitaire");
    add_item(BITEM_LINK, 16, 304, 220, 20, "<- Voltar para Nova Guia", "about:home");
}

static void build_apps_portal(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
    k_strcpy(t->title, "Aplicativos Nativos");
    k_strcpy(g_status, "Ferramentas e utilitarios portados (offline)");
    add_item(BITEM_H1, 16, 14, 560, 32, "Catalogo de Aplicativos & Programas", NULL);
    add_item(BITEM_TEXT, 16, 48, 580, 18, "Suite nativa 32-bit x86 sem dependencias externas:", NULL);
    static const struct { const char *name; const char *href; uint32_t col; } ap[8] = {
        { "Inspetor Hex",    "app:hex",      RGB(15, 23, 42)   },
        { "Calendario RTC",  "app:calendar", RGB(37, 99, 235)  },
        { "Fractais 32-bit", "app:fractal",  RGB(124, 58, 237) },
        { "Benchmark CPU",   "app:bench",    RGB(220, 38, 38)  },
        { "AetherPiano",     "app:piano",    RGB(217, 119, 6)  },
        { "Paint 32-bit",    "app:paint",    RGB(22, 163, 74)  },
        { "Painel Controle", "app:control",  RGB(14, 116, 144) },
        { "Terminal FAT32",  "app:cmd",      RGB(51, 65, 85)   },
    };
    for (int i = 0; i < 8; i++) {
        int col = i % 4, row = i / 4;
        add_item_col(BITEM_TILE, 16 + col * 144, 78 + row * 80, 132, 66, ap[i].col, ap[i].name, ap[i].href);
    }
    add_item(BITEM_LINK, 16, 250, 260, 20, "Abrir Explorador de Arquivos ->", "app:files");
    add_item(BITEM_LINK, 16, 274, 260, 20, "Abrir Calculadora ->", "app:calc");
    add_item(BITEM_LINK, 16, 304, 220, 20, "<- Voltar para Nova Guia", "about:home");
}

static void build_docs_portal(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
    k_strcpy(t->title, "Novidades v" AETHER_VERSION_STR);
    k_strcpy(g_status, "Aether-x86 OS v" AETHER_VERSION_STR " - Notas da versao");
    add_item(BITEM_H1, 16, 14, 560, 32, "Aether-x86 OS v" AETHER_VERSION_STR " - Novidades", NULL);
    add_item(BITEM_BADGE_OK, 16, 52, 580, 24, "Fontes Anti-Aliased (4-bit) + 8 Novos Apps/Jogos + Correcoes", NULL);
    add_item(BITEM_TEXT, 16, 86, 580, 18, "* Fontes: Moderna (Sans AA), Mono Pro, Elegante (Serif) e Classica", NULL);
    add_item(BITEM_TEXT, 16, 108, 580, 18, "* Jogos novos: Snake Pro, 2048, Breakout Arcade e Pong Classic", NULL);
    add_item(BITEM_TEXT, 16, 130, 580, 18, "* Programas: Inspetor Hex, Calendario RTC, Fractais e Benchmark", NULL);
    add_item(BITEM_TEXT, 16, 152, 580, 18, "* Correcoes: Tetris (ghost/wall-kick/pausa), Flappy e Piano pretas", NULL);
    add_item(BITEM_TEXT, 16, 174, 580, 18, "* Navegador: portais offline, protocolo app:<nome> e js:<expr>", NULL);
    add_item(BITEM_TEXT, 16, 196, 580, 18, "* Dica: clique direito na area de trabalho -> Personalizar p/ fontes!", NULL);
    add_item(BITEM_LINK, 16, 232, 240, 20, "Abrir Painel de Controle ->", "app:control");
    add_item(BITEM_LINK, 16, 256, 240, 20, "Testar MiniJS Lab ->", "about:js");
    add_item(BITEM_LINK, 16, 286, 220, 20, "<- Voltar para Nova Guia", "about:home");
}

static void build_js_lab(void) {
    br_tab_t *t = cur_tab();
    reset_media_state();
    js_reset();
    g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
    const char *demo_html =
        "<html><head><title>Lab MiniJS v2</title></head><body>"
        "<h1>Laboratorio MiniJS v2 Offline</h1>"
        "<p>Precedencia, if/else, loops for/while, Math.* e console.log:</p>"
        "<script>"
        "var x = 2 + 3 * 4;"
        "document.write('Precedencia 2 + 3 * 4 = ' + x);"
        "var soma = 0;"
        "for (let i = 1; i <= 10; i++) { soma += i; }"
        "if (soma === 55) { console.log('for(1..10) = ' + soma + ' OK'); } else { console.log('erro'); }"
        "var r = Math.sqrt(144) + Math.max(5, 8);"
        "document.write('Math.sqrt(144) + Math.max(5,8) = ' + r);"
        "var msg = 'AetherChrome';"
        "document.write('len(' + msg + ') = ' + msg.length);"
        "</script>"
        "<p>Dica: digite <b>js:100+25*4</b> na barra de endereco.</p>"
        "<p><a href=\"js:Math.max(12,48)+Math.sqrt(81)\">Executar js:Math.max(12,48)+Math.sqrt(81)</a></p>"
        "<p><a href=\"js:2048/2\">Executar js:2048/2</a></p>"
        "<p><a href=\"about:home\">Voltar para Nova Guia</a></p>"
        "</body></html>";
    k_strncpy(g_raw, demo_html, BR_RAW_CAP - 1U);
    parse_html_document(g_raw, "about:js", g_last_vp_w);
    k_strcpy(g_status, "MiniJS v2 executado offline!");
}

static void navigate_internal(const char *target, bool record_hist, int redir_depth) {
    br_tab_t *t = cur_tab();
    char clean[160];
    k_strncpy(clean, target, sizeof(clean));
    char *tr = k_trim(clean);
    if (!tr[0]) return;
    g_lock_popup = false;

    if (k_strncmp(tr, "app:", 4) == 0) {
        if (launch_app_url(tr + 4)) {
            k_strcpy(g_status, "Abrindo app nativo: ");
            k_strcat(g_status, tr + 4);
        } else {
            k_strcpy(g_status, "App desconhecido. Veja about:apps");
        }
        return;
    }
    if (k_strncmp(tr, "js:", 3) == 0) {
        char out[128];
        js_eval_expr(tr + 3, out, sizeof(out));
        k_strncpy(t->url, tr, sizeof(t->url)); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        reset_media_state();
        g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
        k_strcpy(t->title, "MiniJS Resultado");
        add_item(BITEM_H1, 16, 18, 520, 32, "Resultado MiniJS", NULL);
        add_item(BITEM_CODE, 16, 58, 540, 26, tr + 3, NULL);
        add_item(BITEM_BADGE_OK, 16, 94, 540, 28, out[0] ? out : "(sem valor)", NULL);
        add_item(BITEM_LINK, 16, 138, 220, 20, "<- Abrir Lab MiniJS", "about:js");
        k_strcpy(g_status, "Expressao MiniJS avaliada!");
        return;
    }
    if (k_strcmp(tr, "about:games") == 0) {
        k_strcpy(t->url, "about:games"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_games_portal();
        return;
    }
    if (k_strcmp(tr, "about:apps") == 0) {
        k_strcpy(t->url, "about:apps"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_apps_portal();
        return;
    }
    if (k_strcmp(tr, "about:docs") == 0) {
        k_strcpy(t->url, "about:docs"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_docs_portal();
        return;
    }
    if (k_strcmp(tr, "about:js") == 0) {
        k_strcpy(t->url, "about:js"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_js_lab();
        return;
    }

    if (k_strcmp(tr, "about:home") == 0 || k_strcmp(tr, "chrome://newtab") == 0) {
        k_strcpy(t->url, "about:home"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_new_tab();
        k_strcpy(g_status, "Nova guia - AetherChrome v" AETHER_VERSION_STR);
        return;
    }
    if (k_strcmp(tr, "about:help") == 0) {
        k_strcpy(t->url, "about:help"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_about_help();
        return;
    }
    if (k_strcmp(tr, "about:youtube") == 0 || k_strstr(tr, "youtube.com") || k_strstr(tr, "youtu.be")) {
        k_strcpy(t->url, "about:youtube"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_youtube_portal();
        return;
    }
    if (k_strcmp(tr, "about:video") == 0) {
        k_strcpy(t->url, "about:video"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        reset_media_state();
        build_video_player("Synthwave Demo (Offline)", true, 96, 54, 10, 64, 0);
        return;
    }
    if (k_strcmp(tr, "about:media") == 0) {
        k_strcpy(t->url, "about:media"); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_media_storage();
        return;
    }
    if (k_strcmp(tr, "ai.studio") == 0 || k_strcmp(tr, "aistudio") == 0 ||
        k_strcmp(tr, "https://ai.studio") == 0 || k_strcmp(tr, "https://aistudio.google.com") == 0 ||
        k_strcmp(tr, "https://aistudio.google.com/") == 0) {
        navigate_internal(AETHER_PORTAL_URL, record_hist, redir_depth);
        return;
    }

    if (k_strncmp(tr, "ramfs:", 6) == 0) {
        k_strncpy(t->url, tr, sizeof(t->url)); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        if (has_bmp_ext_or_query(tr) || has_png_ext_or_query(tr) || ends_with_ci(tr, ".aev")) {
            open_direct_media(tr, true);
            return;
        }
        int idx = ramfs_find(tr + 6);
        if (idx >= 0) {
            const ramfs_file_t *f = ramfs_get(idx);
            if (f) {
                uint32_t sz = f->size < BR_RAW_CAP - 1U ? f->size : (BR_RAW_CAP - 1U);
                memcpy(g_raw, f->data, sz);
                g_raw[sz] = '\0';
                reset_media_state();
                parse_html_document(g_raw, tr, g_last_vp_w);
                k_strcpy(g_status, "Arquivo RAMFS aberto");
                return;
            }
        }
        return;
    }
    if (k_strncmp(tr, "fat32:", 6) == 0) {
        k_strncpy(t->url, tr, sizeof(t->url)); g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        if (has_bmp_ext_or_query(tr) || has_png_ext_or_query(tr) || ends_with_ci(tr, ".aev")) {
            open_direct_media(tr, false);
            return;
        }
        uint32_t sz = 0;
        if (fat32_is_mounted() && fat32_read_file(tr + 6, g_raw, BR_RAW_CAP - 1U, &sz)) {
            g_raw[sz] = '\0';
            reset_media_state();
            parse_html_document(g_raw, tr, g_last_vp_w);
            k_strcpy(g_status, "Arquivo FAT32 aberto");
        } else {
            reset_media_state();
            g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
            add_item(BITEM_BADGE_WARN, 16, 20, 520, 26, "Arquivo FAT32 nao encontrado.", NULL);
            k_strcpy(g_status, "Erro ao abrir arquivo FAT32");
        }
        return;
    }

    if (k_strcmp(tr, "about:google") == 0 || k_strncmp(tr, "about:google?", 13) == 0 ||
        k_strcmp(tr, "google.com") == 0 || k_strcmp(tr, "www.google.com") == 0 ||
        k_strcmp(tr, "https://google.com") == 0 || k_strcmp(tr, "http://google.com") == 0 ||
        k_strcmp(tr, "https://www.google.com/") == 0 || k_strcmp(tr, "http://www.google.com/") == 0) {
        char qbuf[80]; qbuf[0] = '\0';
        const char *pq = k_strstr(tr, "q=");
        if (pq) {
            pq += 2; int qi = 0;
            while (*pq && *pq != '&' && *pq != '#' && qi < (int)sizeof(qbuf) - 1) {
                qbuf[qi++] = (*pq == '+') ? ' ' : *pq; pq++;
            }
            qbuf[qi] = '\0';
        }
        k_strcpy(t->url, qbuf[0] ? "https://www.google.com/search?q=" : "https://www.google.com/");
        if (qbuf[0]) {
            for (int i = 0; qbuf[i] && k_strlen(t->url) < sizeof(t->url) - 2; i++) {
                char chs[2] = { qbuf[i] == ' ' ? '+' : qbuf[i], 0 }; k_strcat(t->url, chs);
            }
        }
        g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_google_portal(qbuf);
        return;
    }

    if (!k_strchr(tr, '.') && !k_strchr(tr, '/') && !k_strchr(tr, ':')) {
        k_strcpy(t->url, "https://www.google.com/search?q=");
        for (int i = 0; tr[i] && k_strlen(t->url) < sizeof(t->url) - 2; i++) {
            char chs[2] = { tr[i] == ' ' ? '+' : tr[i], 0 }; k_strcat(t->url, chs);
        }
        g_url_len = (int)k_strlen(t->url); g_url_editing = false;
        if (record_hist) push_history(t->url);
        build_google_portal(tr);
        return;
    }

    char full[160];
    bool no_scheme = (k_strncmp(tr, "https://", 8) != 0 &&
                      k_strncmp(tr, "http://", 7) != 0 &&
                      k_strncmp(tr, "ftp://", 6) != 0);
    bool is_ip_or_local = false;
    {
        /* Detect raw IPv4 (e.g. 192.168.x.x), localhost, or explicit :port without scheme */
        int dots = 0;
        bool all_ip_ch = true;
        const char *colon = NULL;
        for (int i = 0; tr[i] && tr[i] != '/'; i++) {
            if (tr[i] == ':') { colon = &tr[i]; break; }
            if (tr[i] == '.') dots++;
            else if (tr[i] < '0' || tr[i] > '9') all_ip_ch = false;
        }
        if ((dots == 3 && all_ip_ch) || k_strncmp(tr, "localhost", 9) == 0 || colon != NULL) {
            is_ip_or_local = true;
        }
        int cport = colon ? k_atoi(colon + 1) : 0;
        if (!no_scheme) {
            k_strncpy(full, tr, sizeof(full));
        } else if (is_ip_or_local && (cport == 21 || cport == 2121 || cport == 2221 || cport == 3721)) {
            k_strcpy(full, "ftp://");
            k_strncpy(full + 6, tr, sizeof(full) - 6);
        } else if (is_ip_or_local) {
            k_strcpy(full, "http://");
            k_strncpy(full + 7, tr, sizeof(full) - 7);
        } else {
            k_strcpy(full, "https://");
            k_strncpy(full + 8, tr, sizeof(full) - 8);
        }
    }

    /* Redirect bare leankernel-os.ai.studio root to lightweight HTML portal */
    if (k_strcmp(full, "https://" AETHER_APP_HOST) == 0 ||
        k_strcmp(full, "https://" AETHER_APP_HOST "/") == 0) {
        k_strcpy(full, AETHER_PORTAL_URL);
    }

    k_strncpy(t->url, full, sizeof(t->url));
    g_url_len = (int)k_strlen(t->url);
    g_url_editing = false;
    if (record_hist) push_history(t->url);

    const net_config_t *nc = net_get_config();
    if (!net_link_up()) net_try_usb_tether(false);
    if (net_link_up() && nc->ip == 0) net_dhcp_discover(false);

    if (!net_link_up() || net_get_config()->ip == 0) {
        reset_media_state();
        clear_tab_tls(t);
        g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
        k_strcpy(t->title, "Sem Internet");
        k_strcpy(g_status, "Offline - conecte cabo RJ-45, Wi-Fi ou USB Android");
        add_item(BITEM_H1, 16, 20, 500, 34, "Sem conexao de rede", NULL);
        add_item(BITEM_TEXT, 16, 60, 540, 18, "Conecte cabo RJ-45, use Wi-Fi Center ou Ancoragem USB.", NULL);
        add_item(BITEM_BTN_NET, 16, 92, 270, 28, "Conectar USB / Obter IP (DHCP)", NULL);
        add_item(BITEM_LINK, 16, 134, 240, 20, "Abrir Central Wi-Fi ->", "app:wifi");
        return;
    }

    /* Handle FTP client URLs directly (browser directory list + download to /EXE/) */
    if (k_strncmp(full, "ftp://", 6) == 0) {
ftp_run:;
        reset_media_state();
        clear_tab_tls(t);
        g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
        uint32_t dl_cap = 524288U;
        uint8_t *dl_buf = (uint8_t *)kmalloc(dl_cap);
        uint32_t cap = dl_buf ? dl_cap : (BR_RAW_CAP - 1U);
        uint8_t *dst = dl_buf ? dl_buf : (uint8_t *)g_raw;
        uint32_t rx_len = 0;
        bool is_dir = false;
        k_strcpy(g_status, "Conectando FTP (PASV)...");
        if (!net_ftp_fetch(full, dst, cap - 1U, &rx_len, &is_dir, false, false)) {
            if (dl_buf) kfree(dl_buf);
            const char *err = net_get_last_tcp_err();
            k_strcpy(t->title, "Erro FTP");
            k_strncpy(g_status, err, sizeof(g_status));
            add_item(BITEM_H1, 16, 20, 540, 34, "Falha na conexao FTP", NULL);
            add_item(BITEM_CODE, 16, 60, 560, 24, full, NULL);
            add_item(BITEM_BADGE_WARN, 16, 94, 560, 26, err[0] ? err : "Servidor FTP nao respondeu.", NULL);
            add_item(BITEM_LINK, 16, 134, 240, 20, "Abrir Portador .EXE (FTP LAN) ->", "app:exeport");
            return;
        }
        dst[rx_len < cap ? rx_len : cap - 1U] = '\0';
        char base_dir[160];
        k_strncpy(base_dir, full, sizeof(base_dir));
        if (is_dir) {
            if (base_dir[k_strlen(base_dir) - 1] != '/' && k_strlen(base_dir) + 1 < sizeof(base_dir)) {
                k_strcat(base_dir, "/");
            }
        } else {
            int bi = (int)k_strlen(base_dir);
            while (bi > 6 && base_dir[bi - 1] != '/') bi--;
            base_dir[bi] = '\0';
        }
        if (is_dir) {
            k_strcpy(t->title, "FTP Diretorio");
            add_item(BITEM_H1, 16, 14, 560, 32, "Servidor FTP - Arquivos Remotos", NULL);
            add_item(BITEM_CODE, 16, 50, 560, 22, full, NULL);
            int y = 84;
            int shown = 0;
            const char *ls = (const char *)dst;
            while (*ls && y < 3200 && g_item_count + 2 < BR_MAX_ITEMS) {
                char ln[180];
                int li = 0;
                while (*ls && *ls != '\n' && li < 178) {
                    if (*ls != '\r') ln[li++] = *ls;
                    ls++;
                }
                if (*ls == '\n') ls++;
                ln[li] = '\0';
                if (!ln[0]) continue;
                /* Extract filename from Unix LIST line or raw NLST line */
                bool entry_dir = (ln[0] == 'd' || ln[0] == 'D' || k_strstr(ln, "<DIR>") != NULL);
                const char *fn = ln;
                if (ln[0] == '-' || ln[0] == 'd' || ln[0] == 'l') {
                    int spaces = 0;
                    const char *p = ln;
                    while (*p && spaces < 8) {
                        while (*p && *p != ' ') p++;
                        while (*p == ' ') p++;
                        spaces++;
                    }
                    if (*p) fn = p;
                } else {
                    const char *sp = k_strchr(ln, ' ');
                    if (sp) {
                        const char *last = ln;
                        for (const char *q = ln; *q; q++) if (*q == ' ' && q[1] && q[1] != ' ') last = q + 1;
                        fn = last;
                    }
                }
                if (k_strcmp(fn, ".") == 0 || k_strcmp(fn, "..") == 0) continue;
                char lbl[88], href[160];
                k_strcpy(lbl, entry_dir ? "[PASTA] " : "[BAIXAR] ");
                int rem_l = (int)sizeof(lbl) - (int)k_strlen(lbl) - 1;
                if (rem_l > 0) k_strncpy(lbl + k_strlen(lbl), fn, (uint32_t)rem_l);
                k_strcpy(href, base_dir);
                int rem_h = (int)sizeof(href) - (int)k_strlen(href) - 3;
                if (rem_h > 0) k_strncpy(href + k_strlen(href), fn, (uint32_t)rem_h);
                if (entry_dir && k_strlen(href) + 1 < sizeof(href)) k_strcat(href, "/");
                add_item(BITEM_LINK, 16, y, 540, 20, lbl, href);
                y += 24;
                shown++;
            }
            if (shown == 0) add_item(BITEM_TEXT, 16, y, 520, 20, "(Pasta vazia)", NULL);
            k_strcpy(g_status, "FTP LIST concluido");
        } else {
            /* Downloaded file via FTP -> save to /EXE/<name> or RAMFS */
            const char *fn = full + 6;
            for (const char *q = fn; *q; q++) if (*q == '/' && q[1]) fn = q + 1;
            char clean_fn[32];
            k_strncpy(clean_fn, fn[0] ? fn : "DOWNLOAD.BIN", sizeof(clean_fn));
            char save_path[48];
            bool saved = false;
            if (fat32_is_mounted()) {
                fat32_mkdir("/EXE");
                k_strcpy(save_path, "/EXE/");
                k_strcat(save_path, clean_fn);
                saved = fat32_write_file(save_path, dst, rx_len);
            }
            if (!saved) {
                k_strncpy(save_path, clean_fn, sizeof(save_path));
                saved = ramfs_write(save_path, dst, rx_len, false);
            }
            k_strcpy(t->title, "FTP Download");
            char msg[88], sb[16];
            k_utoa(rx_len, sb, 10);
            k_strcpy(msg, saved ? "Salvo em " : "Baixado (nao gravavel): ");
            k_strcat(msg, save_path); k_strcat(msg, " ("); k_strcat(msg, sb); k_strcat(msg, " B)");
            add_item(BITEM_H1, 16, 18, 560, 32, "Download FTP Concluido!", NULL);
            add_item(saved ? BITEM_BADGE_OK : BITEM_BADGE_WARN, 16, 60, 560, 26, msg, NULL);
            add_item(BITEM_LINK, 16, 102, 260, 22, "Abrir no Portador .EXE ->", "app:exeport");
            add_item(BITEM_LINK, 16, 132, 260, 22, "<- Voltar para pasta FTP", base_dir[0] ? base_dir : "about:home");
            k_strcpy(g_status, msg);
        }
        if (dl_buf) kfree(dl_buf);
        return;
    }

    /* Direct PNG, BMP or AEV1 media URL */
    if (has_bmp_ext_or_query(full) || has_png_ext_or_query(full) || ends_with_ci(full, ".aev")) {
        open_direct_media(full, false);
        return;
    }

    bool is_https = (k_strncmp(full, "https://", 8) == 0);
    uint32_t rx_len = 0;
    int http_code = 0;
    reset_media_state();
    k_strcpy(g_status, is_https ? "Handshake TLS 1.2..." : "Carregando via HTTP/1.1...");

    if (!net_http_download(full, (uint8_t *)g_raw, BR_RAW_CAP - 1U, &rx_len, &http_code, true, false)) {
        if (no_scheme && is_ip_or_local) {
            /* LAN IP had no HTTP server -> auto-fallback cleanly to FTP! */
            k_strcpy(full, "ftp://");
            k_strncpy(full + 6, tr, sizeof(full) - 6);
            k_strncpy(t->url, full, sizeof(t->url));
            g_url_len = (int)k_strlen(t->url);
            goto ftp_run;
        }
        clear_tab_tls(t);
        g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
        k_strcpy(t->title, is_https ? "Erro TLS/HTTPS" : "Erro HTTP");
        const char *err = is_https ? tls_get_last_info()->error_msg : net_get_last_tcp_err();
        k_strncpy(g_status, err, sizeof(g_status));
        add_item(BITEM_H1, 16, 20, 540, 34, "Nao foi possivel abrir o site", NULL);
        add_item(BITEM_CODE, 16, 60, 560, 24, full, NULL);
        add_item(BITEM_BADGE_WARN, 16, 94, 560, 26, err, NULL);
        add_item(BITEM_LINK, 16, 134, 220, 20, "<- Voltar para Nova Guia", "about:home");
        return;
    }

    save_tab_tls(t);
    g_raw[rx_len] = '\0';

    if ((http_code == 301 || http_code == 302 || http_code == 303 || http_code == 307 || http_code == 308) &&
        redir_depth < 4) {
        http_resp_meta_t rm;
        http_parse_headers((const uint8_t *)g_raw, rx_len, &rm);
        if (rm.location[0]) {
            char resolved[160];
            http_resolve_url(full, rm.location, resolved, sizeof(resolved));
            if (resolved[0]) {
                navigate_internal(resolved, true, redir_depth + 1);
                return;
            }
        }
    }

    if (try_render_ota_manifest(g_raw, full)) return;

    /* Auto-render PNG or BMP even when URL has no .png/.bmp extension */
    if (png_is_magic((const uint8_t *)g_raw, rx_len) && decode_png_into_slot((const uint8_t *)g_raw, rx_len, 0)) {
        g_bmp_slots_used = 1;
        g_item_count = 0; g_content_h = 0; t->scroll_y = 0;
        k_strcpy(t->title, "Imagem PNG");
        int vp = g_last_vp_w > 360 ? g_last_vp_w : 640;
        int dw = g_bmp[0].w * (g_bmp[0].w <= 200 ? 2 : 1);
        int dh = g_bmp[0].h * (g_bmp[0].w <= 200 ? 2 : 1);
        if (dw > vp - 48) { dh = (dh * (vp - 48)) / dw; dw = vp - 48; }
        if (dh > 280) { dw = (dw * 280) / dh; dh = 280; }
        char info[64], wb[12], hb[12];
        k_utoa((uint32_t)g_bmp[0].w, wb, 10);
        k_utoa((uint32_t)g_bmp[0].h, hb, 10);
        k_strcpy(info, "Imagem PNG Real: "); k_strcat(info, wb); k_strcat(info, "x"); k_strcat(info, hb);
        add_item(BITEM_H2, 16, 12, vp - 32, 22, info, NULL);
        add_item_col(BITEM_IMG_BMP, (vp - dw) / 2, 42, dw, dh, 0, info, full);
        add_item(BITEM_LINK, 16, 52 + dh, 220, 18, "<- Voltar", "about:home");
        k_strcpy(g_status, info);
        return;
    }

    t->title[0] = '\0';
    parse_html_document(g_raw, full, g_last_vp_w);

    char st[88], cb[12], sb[12], jb[12];
    k_strcpy(st, t->tls_active ? "TLS1.2 | " : "HTTP ");
    k_utoa((uint32_t)http_code, cb, 10); k_strcat(st, cb);
    k_strcat(st, " | "); k_utoa(rx_len, sb, 10); k_strcat(st, sb); k_strcat(st, "B");
    if (g_js_exec_count > 0) {
        k_strcat(st, " | JS:"); k_utoa((uint32_t)g_js_exec_count, jb, 10); k_strcat(st, jb);
    }
    if (g_bmp_slots_used > 0) {
        k_strcat(st, " | IMG:"); k_utoa((uint32_t)g_bmp_slots_used, jb, 10); k_strcat(st, jb);
    }
    k_strcpy(g_status, st);
}

static void add_new_tab(const char *url) {
    if (g_tab_count >= BR_MAX_TABS) return;
    int idx = g_tab_count++;
    memset(&g_tabs[idx], 0, sizeof(br_tab_t));
    g_tabs[idx].used = true;
    g_tabs[idx].hist_pos = -1;
    g_tab_act = idx;
    navigate_internal(url ? url : "about:home", true, 0);
}

static void close_tab(int idx) {
    if (g_tab_count <= 1 || idx < 0 || idx >= g_tab_count) return;
    for (int i = idx; i < g_tab_count - 1; i++) g_tabs[i] = g_tabs[i + 1];
    g_tab_count--;
    if (g_tab_act >= g_tab_count) g_tab_act = g_tab_count - 1;
    navigate_internal(cur_tab()->url, false, 0);
}

void browser_gui_init(void) {
    if (!g_items) {
        g_items = (bitem_t *)kzalloc(sizeof(bitem_t) * BR_MAX_ITEMS);
    }
    g_tab_count = 0;
    g_tab_act = 0;
    reset_media_state();
    add_new_tab("about:home");
}

void browser_gui_open_url(const char *url) {
    navigate_internal(url && url[0] ? url : "about:home", true, 0);
}

bool browser_gui_is_typing_url(void) {
    return g_url_editing || g_google_editing;
}

bool browser_gui_tick(uint32_t now_ms) {
    if (!g_vid.active || !g_vid.playing) return false;
    uint32_t frame_ms = (uint32_t)(1000 / (g_vid.fps > 0 ? g_vid.fps : 8));
    if ((now_ms - g_vid.last_ms) < frame_ms) return false;
    g_vid.last_ms = now_ms;
    g_vid.cur_frame = (g_vid.cur_frame + 1) % (g_vid.frames > 0 ? g_vid.frames : 1);
    return true;
}

/* -------------------------------------------------------------------------- */
/* Chrome UI Rendering                                                        */
/* -------------------------------------------------------------------------- */
static void draw_btn(int x, int y, int w, int h, const char *lbl, bool active, bool enabled) {
    uint32_t bg = !enabled ? RGB(241, 243, 244) : (active ? RGB(210, 227, 252) : RGB(248, 249, 250));
    uint32_t bd = active ? RGB(26, 115, 232) : RGB(218, 220, 224);
    uint32_t fg = enabled ? RGB(60, 64, 67) : RGB(180, 184, 190);
    gfx_fill_rect(x, y, w, h, bg);
    gfx_rect(x, y, w, h, bd);
    int tw = (int)k_strlen(lbl) * 8;
    gfx_draw_text(x + (w - tw) / 2, y + (h - 16) / 2, lbl, fg);
}

void browser_gui_draw(int wx, int wy, int ww, int wh, bool focused) {
    (void)focused;
    br_tab_t *t = cur_tab();
    g_last_vp_w = ww - 18;

    /* 1. Tab Bar (30px) */
    gfx_fill_rect(wx, wy, ww, 30, RGB(222, 225, 230));
    int tx = wx + 6;
    int max_tw = (ww - 50) / (g_tab_count > 0 ? g_tab_count : 1);
    if (max_tw > 164) max_tw = 164;
    if (max_tw < 78) max_tw = 78;
    for (int i = 0; i < g_tab_count; i++) {
        bool act = (i == g_tab_act);
        gfx_fill_rect(tx, wy + (act ? 3 : 6), max_tw - 2, act ? 27 : 24,
                      act ? RGB(255, 255, 255) : RGB(236, 239, 244));
        gfx_rect(tx, wy + (act ? 3 : 6), max_tw - 2, act ? 27 : 24,
                 act ? RGB(196, 200, 206) : RGB(204, 208, 214));
        if (act) gfx_fill_rect(tx + 1, wy + 29, max_tw - 4, 2, RGB(255, 255, 255));
        uint32_t dot = g_tabs[i].tls_active ? RGB(16, 185, 129) :
                       (k_strncmp(g_tabs[i].url, "about:", 6) == 0 ? RGB(66, 133, 244) : RGB(245, 158, 11));
        gfx_fill_circle(tx + 10, wy + 16, 3, dot);
        gfx_set_clip(tx + 18, wy + 8, max_tw - 38, 18);
        gfx_draw_text(tx + 18, wy + 9, g_tabs[i].title[0] ? g_tabs[i].title : "Nova guia",
                      act ? RGB(32, 33, 36) : RGB(95, 99, 104));
        gfx_reset_clip();
        if (g_tab_count > 1) gfx_draw_text(tx + max_tw - 16, wy + 9, "x", RGB(110, 114, 120));
        tx += max_tw;
    }
    if (g_tab_count < BR_MAX_TABS) draw_btn(tx + 4, wy + 5, 24, 22, "+", false, true);

    /* 2. Nav Bar + Omnibox (38px) */
    int ny = wy + 30;
    gfx_fill_rect(wx, ny, ww, 38, RGB(255, 255, 255));
    gfx_fill_rect(wx, ny + 37, ww, 1, RGB(224, 227, 232));

    draw_btn(wx + 6,  ny + 7, 24, 24, "<", false, t->hist_pos > 0);
    draw_btn(wx + 33, ny + 7, 24, 24, ">", false, t->hist_pos + 1 < t->hist_count);
    draw_btn(wx + 60, ny + 7, 24, 24, "R", false, true);
    draw_btn(wx + 87, ny + 7, 24, 24, "H", false, true);

    int ux = wx + 118;
    int uw = ww - 118 - 44;
    if (uw < 120) uw = 120;
    gfx_fill_rect(ux, ny + 6, uw, 26, g_url_editing ? RGB(255, 255, 255) : RGB(241, 243, 244));
    gfx_rect(ux, ny + 6, uw, 26, g_url_editing ? RGB(26, 115, 232) : RGB(218, 220, 224));

    bool is_about = (k_strncmp(t->url, "about:", 6) == 0 || k_strncmp(t->url, "chrome://", 9) == 0);
    bool tls_warn = (t->tls_active && !t->tls_verified);
    uint32_t lbg = (t->tls_active && t->tls_verified) ? RGB(220, 252, 231) :
                   (is_about ? RGB(219, 234, 254) : RGB(254, 243, 199));
    uint32_t lfg = (t->tls_active && t->tls_verified) ? RGB(21, 128, 61) :
                   (is_about ? RGB(29, 78, 216) : RGB(180, 83, 9));
    const char *licon = t->tls_active ? (tls_warn ? "TLS!" : "TLS") : (is_about ? "i" : "!");
    int lw = t->tls_active ? (tls_warn ? 36 : 32) : 20;
    gfx_fill_rect(ux + 3, ny + 9, lw, 20, lbg);
    gfx_draw_text_bold(ux + (t->tls_active ? 7 : 8), ny + 11, licon, lfg);

    gfx_set_clip(ux + lw + 8, ny + 9, uw - lw - 12, 20);
    int tx_off = 0, max_vis = (uw - lw - 18) / 8;
    if (g_url_editing && g_url_len > max_vis && max_vis > 4) tx_off = g_url_len - max_vis;
    gfx_draw_text(ux + lw + 8, ny + 11, t->url + tx_off, RGB(32, 33, 36));
    if (g_url_editing) {
        int cx = ux + lw + 8 + (g_url_len - tx_off) * 8;
        if (cx < ux + uw - 4) gfx_fill_rect(cx, ny + 10, 2, 17, RGB(26, 115, 232));
    }
    gfx_reset_clip();
    draw_btn(wx + ww - 38, ny + 7, 32, 24, "Ir", g_url_editing, true);

    /* 3. Bookmarks Bar (24px) */
    int by = wy + 68;
    gfx_fill_rect(wx, by, ww, 24, RGB(250, 251, 252));
    gfx_fill_rect(wx, by + 23, ww, 1, RGB(224, 227, 232));
    draw_btn(wx + 6,   by + 2, 56, 19, "Inicio",    k_strcmp(t->url, "about:home") == 0, true);
    draw_btn(wx + 66,  by + 2, 58, 19, "Jogos",     k_strcmp(t->url, "about:games") == 0, true);
    draw_btn(wx + 128, by + 2, 52, 19, "Apps",      k_strcmp(t->url, "about:apps") == 0, true);
    draw_btn(wx + 184, by + 2, 68, 19, "YouTube",   k_strcmp(t->url, "about:youtube") == 0, true);
    draw_btn(wx + 256, by + 2, 56, 19, "Midia",     k_strcmp(t->url, "about:media") == 0, true);
    draw_btn(wx + 316, by + 2, 62, 19, "MiniJS",    k_strcmp(t->url, "about:js") == 0, true);
    draw_btn(wx + 382, by + 2, 82, 19, "AI Studio", k_strstr(t->url, "/aether/") != NULL, true);
    draw_btn(wx + 468, by + 2, 56, 19, "Docs",      k_strcmp(t->url, "about:docs") == 0, true);
    draw_btn(wx + 528, by + 2, 54, 19, "Ajuda",     k_strcmp(t->url, "about:help") == 0, true);

    /* 4. Page Viewport */
    int vx = wx, vy = wy + 92, vw = ww - 14, vh = wh - 114;
    if (vh < 60) vh = 60;
    gfx_fill_rect(vx, vy, vw, vh, RGB(255, 255, 255));
    gfx_set_clip(vx, vy, vw, vh);

    for (int i = 0; i < g_item_count; i++) {
        const bitem_t *it = &g_items[i];
        int dy = vy + it->y - t->scroll_y;
        int dx = vx + it->x;
        if (dy + it->h + 14 < vy || dy > vy + vh) continue;

        if (it->kind == BITEM_H1) {
            gfx_draw_text_scale(dx, dy, it->text, RGB(32, 33, 36), 2);
        } else if (it->kind == BITEM_H2) {
            gfx_draw_text_bold(dx, dy, it->text, RGB(26, 115, 232));
        } else if (it->kind == BITEM_BOLD) {
            gfx_draw_text_bold(dx, dy, it->text, RGB(32, 33, 36));
        } else if (it->kind == BITEM_TEXT) {
            gfx_draw_text(dx, dy, it->text, it->color ? it->color : RGB(60, 64, 67));
        } else if (it->kind == BITEM_JS_OUT) {
            gfx_fill_rect(dx - 4, dy - 1, vw - 32, 22, RGB(240, 253, 244));
            gfx_rect(dx - 4, dy - 1, vw - 32, 22, RGB(22, 163, 74));
            gfx_draw_text_bold(dx + 4, dy + 2, it->text, RGB(21, 128, 61));
        } else if (it->kind == BITEM_BULLET) {
            gfx_fill_circle(dx - 9, dy + 8, 2, RGB(26, 115, 232));
            gfx_draw_text(dx, dy, it->text, RGB(32, 33, 36));
        } else if (it->kind == BITEM_CODE) {
            gfx_fill_rect(dx - 4, dy - 2, vw - 32, 22, RGB(241, 245, 249));
            gfx_rect(dx - 4, dy - 2, vw - 32, 22, RGB(203, 213, 225));
            gfx_draw_text(dx + 2, dy + 1, it->text, RGB(15, 118, 110));
        } else if (it->kind == BITEM_IMG_BMP) {
            gfx_rect(dx - 1, dy - 1, it->w + 2, it->h + 2, RGB(148, 163, 184));
            draw_bmp_scaled((int)it->color, dx, dy, it->w, it->h);
        } else if (it->kind == BITEM_VIDEO_BOX) {
            gfx_fill_rect(dx - 2, dy - 2, it->w + 4, it->h + 14, RGB(15, 23, 42));
            draw_video_frame(dx, dy, it->w, it->h);
            /* Timeline bar */
            int prog = g_vid.frames > 0 ? ((g_vid.cur_frame + 1) * it->w) / g_vid.frames : 0;
            gfx_fill_rect(dx, dy + it->h + 2, it->w, 8, RGB(51, 65, 85));
            gfx_fill_rect(dx, dy + it->h + 2, prog, 8, RGB(239, 68, 68));
            char fb[24], c1[8], c2[8];
            k_utoa((uint32_t)(g_vid.cur_frame + 1), c1, 10);
            k_utoa((uint32_t)g_vid.frames, c2, 10);
            k_strcpy(fb, c1); k_strcat(fb, "/"); k_strcat(fb, c2);
            gfx_draw_text(dx + 6, dy + 4, fb, RGB(255, 255, 255));
        } else if (it->kind == BITEM_VID_PLAY || it->kind == BITEM_VID_STOP || it->kind == BITEM_VID_SOUND) {
            bool hov = (i == g_hover_idx);
            const char *lbl = it->text;
            if (it->kind == BITEM_VID_PLAY) lbl = g_vid.playing ? "Pausar" : "Play";
            if (it->kind == BITEM_VID_SOUND) lbl = g_vid.sound_on ? "Som: LIGADO" : "Som: MUDO";
            gfx_fill_rect(dx, dy, it->w, it->h, hov ? RGB(37, 99, 235) : RGB(30, 64, 175));
            gfx_rect(dx, dy, it->w, it->h, RGB(15, 23, 42));
            int tw = (int)k_strlen(lbl) * 8;
            gfx_draw_text_bold(dx + (it->w - tw) / 2, dy + 6, lbl, RGB(255, 255, 255));
        } else if (it->kind == BITEM_IMG_ALT) {
            gfx_fill_rect(dx, dy, it->w, it->h, RGB(241, 245, 249));
            gfx_rect(dx, dy, it->w, it->h, RGB(148, 163, 184));
            gfx_draw_text(dx + 6, dy + 3, it->text, RGB(71, 85, 105));
        } else if (it->kind == BITEM_TILE) {
            bool hov = (i == g_hover_idx);
            gfx_fill_rect(dx, dy, it->w, it->h, hov ? RGB(232, 240, 254) : RGB(248, 249, 250));
            gfx_rect(dx, dy, it->w, it->h, hov ? RGB(26, 115, 232) : RGB(218, 220, 224));
            gfx_fill_circle(dx + it->w / 2, dy + 24, 15, it->color);
            char init[2] = { it->text[0], 0 };
            gfx_draw_text_bold(dx + it->w / 2 - 4, dy + 16, init, RGB(255, 255, 255));
            int tw = (int)k_strlen(it->text) * 8;
            gfx_draw_text(dx + (it->w - tw) / 2, dy + 46, it->text, RGB(32, 33, 36));
        } else if (it->kind == BITEM_BADGE_OK) {
            gfx_fill_rect(dx, dy, vw - 32, it->h, RGB(220, 252, 231));
            gfx_rect(dx, dy, vw - 32, it->h, RGB(22, 163, 74));
            gfx_draw_text_bold(dx + 8, dy + 5, it->text, RGB(21, 128, 61));
        } else if (it->kind == BITEM_BADGE_WARN) {
            gfx_fill_rect(dx, dy, vw - 32, it->h, RGB(254, 243, 199));
            gfx_rect(dx, dy, vw - 32, it->h, RGB(217, 119, 6));
            gfx_draw_text_bold(dx + 8, dy + 5, it->text, RGB(146, 64, 14));
        } else if (it->kind == BITEM_HR) {
            gfx_fill_rect(dx, dy, vw - 32, 1, RGB(218, 220, 224));
        } else if (it->kind == BITEM_LINK) {
            bool hov = (i == g_hover_idx);
            uint32_t lc = hov ? RGB(23, 78, 166) : RGB(26, 115, 232);
            gfx_draw_text(dx, dy, it->text, lc);
            gfx_fill_rect(dx, dy + 16, it->w, 1, lc);
        } else if (it->kind == BITEM_BTN_NET) {
            bool hov = (i == g_hover_idx);
            gfx_fill_rect(dx, dy, it->w, it->h, hov ? RGB(16, 185, 129) : RGB(5, 150, 105));
            gfx_rect(dx, dy, it->w, it->h, RGB(6, 95, 70));
            gfx_draw_text_bold(dx + 12, dy + 6, it->text, RGB(255, 255, 255));
        } else if (it->kind == BITEM_BTN_OTA || it->kind == BITEM_BTN_HTML) {
            bool hov = (i == g_hover_idx);
            gfx_fill_rect(dx, dy, it->w, it->h, hov ? RGB(23, 78, 166) : RGB(26, 115, 232));
            gfx_rect(dx, dy, it->w, it->h, RGB(30, 58, 138));
            int tw = (int)k_strlen(it->text) * 8;
            gfx_draw_text_bold(dx + (it->w - tw) / 2, dy + 5, it->text, RGB(255, 255, 255));
        } else if (it->kind == BITEM_GOOGLE_LOGO) {
            int gx = dx, sc = it->h >= 36 ? 3 : 2;
            const uint32_t cols[6] = {
                RGB(66, 133, 244), RGB(234, 67, 53), RGB(251, 188, 5),
                RGB(66, 133, 244), RGB(52, 168, 83), RGB(234, 67, 53)
            };
            const char *gs = "Google";
            for (int ci = 0; ci < 6; ci++) {
                char c[2] = { gs[ci], 0 };
                gfx_draw_text_scale(gx, dy, c, cols[ci], sc);
                gx += 8 * sc;
            }
        } else if (it->kind == BITEM_GOOGLE_INPUT) {
            gfx_fill_rect(dx, dy, it->w, it->h, RGB(255, 255, 255));
            gfx_rect(dx, dy, it->w, it->h, g_google_editing ? RGB(26, 115, 232) : RGB(218, 220, 224));
            if (g_google_len > 0) {
                gfx_draw_text(dx + 12, dy + (it->h - 16) / 2, g_google_query, RGB(32, 33, 36));
                if (g_google_editing) {
                    int cxp = dx + 12 + g_google_len * 8;
                    if (cxp < dx + it->w - 6) gfx_fill_rect(cxp, dy + 6, 2, it->h - 12, RGB(26, 115, 232));
                }
            } else {
                if (g_google_editing) gfx_fill_rect(dx + 12, dy + 6, 2, it->h - 12, RGB(26, 115, 232));
                else gfx_draw_text(dx + 12, dy + (it->h - 16) / 2, "Pesquise no Google ou digite uma URL...", RGB(128, 134, 139));
            }
        } else if (it->kind == BITEM_GOOGLE_BTN_SEARCH || it->kind == BITEM_GOOGLE_BTN_LUCKY) {
            bool hov = (i == g_hover_idx);
            gfx_fill_rect(dx, dy, it->w, it->h, hov ? RGB(232, 234, 237) : RGB(248, 249, 250));
            gfx_rect(dx, dy, it->w, it->h, RGB(218, 220, 224));
            int tw = (int)k_strlen(it->text) * 8;
            gfx_draw_text(dx + (it->w - tw) / 2, dy + (it->h - 16) / 2, it->text, RGB(60, 64, 67));
        }
    }
    gfx_reset_clip();

    if (g_lock_popup) {
        int px = ux, py = ny + 34, pw = 356, ph = 148;
        gfx_fill_rect(px + 2, py + 2, pw, ph, RGB(148, 163, 184));
        gfx_fill_rect(px, py, pw, ph, RGB(255, 255, 255));
        gfx_rect(px, py, pw, ph, RGB(203, 213, 225));
        if (t->tls_active) {
            gfx_draw_text_bold(px + 12, py + 10,
                               t->tls_verified ? "Conexao Segura Verificada (TLS 1.2)" : "TLS 1.2 (Modo Nao-Estrito)",
                               t->tls_verified ? RGB(21, 128, 61) : RGB(180, 83, 9));
            gfx_draw_text(px + 12, py + 32, t->tls_cipher, RGB(30, 41, 59));
            char b1[76]; k_strcpy(b1, "CN: "); k_strcat(b1, t->tls_cn);
            gfx_draw_text(px + 12, py + 52, b1, RGB(71, 85, 105));
            char b2[76]; k_strcpy(b2, "Emissor: "); k_strcat(b2, t->tls_issuer[0] ? t->tls_issuer : "(nao informado)");
            gfx_draw_text(px + 12, py + 72, b2, RGB(71, 85, 105));
            if (t->tls_verified) {
                char b3[64];
                k_strcpy(b3, "CA Raiz: ");
                k_strcat(b3, t->tls_root_ca[0] ? t->tls_root_ca : "Validada (X.509)");
                gfx_draw_text_bold(px + 12, py + 94, b3, RGB(21, 128, 61));
            } else {
                gfx_draw_text(px + 12, py + 94, "Aviso: cadeia CA ou SAN/data nao verificada.", RGB(180, 83, 9));
            }
        } else if (is_about) {
            gfx_draw_text_bold(px + 12, py + 12, "Pagina interna do AetherChrome", RGB(29, 78, 216));
            gfx_draw_text(px + 12, py + 38, "MiniJS + BMP + Video AEV1 ativos.", RGB(71, 85, 105));
            gfx_draw_text(px + 12, py + 62, "TLS 1.2 X25519 + AES-GCM + CA X.509.", RGB(21, 128, 61));
        } else {
            gfx_draw_text_bold(px + 12, py + 12, "Conexao nao segura (HTTP)", RGB(180, 83, 9));
            gfx_draw_text(px + 12, py + 38, "Este site nao usa criptografia TLS.", RGB(71, 85, 105));
        }
        draw_btn(px + pw - 74, py + ph - 28, 64, 20, "Fechar", false, true);
    }

    int sx = wx + ww - 14;
    gfx_fill_rect(sx, vy, 14, vh, RGB(248, 249, 250));
    gfx_rect(sx, vy, 14, vh, RGB(218, 220, 224));
    int max_scroll = g_content_h > vh ? (g_content_h - vh) : 0;
    int thumb_h = vh;
    if (g_content_h > vh && g_content_h > 0) {
        thumb_h = (vh * vh) / g_content_h;
        if (thumb_h < 22) thumb_h = 22;
    }
    int thumb_y = vy + (max_scroll > 0 ? ((t->scroll_y * (vh - thumb_h)) / max_scroll) : 0);
    gfx_fill_rect(sx + 2, thumb_y + 2, 10, thumb_h - 4, RGB(154, 160, 166));

    int sy = wy + wh - 22;
    gfx_fill_rect(wx, sy, ww, 22, RGB(241, 243, 244));
    gfx_fill_rect(wx, sy, ww, 1, RGB(218, 220, 224));
    const net_config_t *nc = net_get_config();
    gfx_fill_circle(wx + 12, sy + 11, 4,
                    (nc->ip != 0 && net_link_up()) ? RGB(16, 185, 129) : RGB(245, 158, 11));
    gfx_set_clip(wx + 22, sy + 2, ww - 28, 18);
    if (g_hover_idx >= 0 && g_hover_idx < g_item_count && g_items[g_hover_idx].href[0]) {
        gfx_draw_text(wx + 22, sy + 3, g_items[g_hover_idx].href, RGB(26, 115, 232));
    } else {
        gfx_draw_text(wx + 22, sy + 3, g_status, RGB(95, 99, 104));
    }
    gfx_reset_clip();
}

/* -------------------------------------------------------------------------- */
/* Mouse & Keyboard Handlers                                                  */
/* -------------------------------------------------------------------------- */
bool browser_gui_handle_mouse(int wx, int wy, int ww, int wh,
                              const mouse_state_t *ms, cursor_style_t *out_cursor) {
    br_tab_t *t = cur_tab();
    bool redraw = false;
    int ny = wy + 30, by = wy + 68, vy = wy + 92, vw = ww - 14, vh = wh - 114;
    if (vh < 60) vh = 60;
    int max_scroll = g_content_h > vh ? (g_content_h - vh) : 0;

    if (ms->wheel != 0) {
        t->scroll_y -= ms->wheel * 38;
        if (t->scroll_y < 0) t->scroll_y = 0;
        if (t->scroll_y > max_scroll) t->scroll_y = max_scroll;
        redraw = true;
    }

    int ux = wx + 118, uw = ww - 118 - 44;
    if (uw < 120) uw = 120;

    int new_hover = -1;
    if (ms->x >= ux + 36 && ms->x < ux + uw && ms->y >= ny + 6 && ms->y < ny + 32) {
        *out_cursor = CURSOR_IBEAM;
    } else if (ms->x >= wx && ms->x < wx + vw && ms->y >= vy && ms->y < vy + vh) {
        for (int i = 0; i < g_item_count; i++) {
            const bitem_t *it = &g_items[i];
            bool clickable = (it->kind == BITEM_LINK || it->kind == BITEM_BTN_NET || it->kind == BITEM_BTN_OTA ||
                              it->kind == BITEM_BTN_HTML || it->kind == BITEM_TILE ||
                              it->kind == BITEM_GOOGLE_BTN_SEARCH || it->kind == BITEM_GOOGLE_BTN_LUCKY ||
                              it->kind == BITEM_GOOGLE_INPUT || it->kind == BITEM_VID_PLAY ||
                              it->kind == BITEM_VID_STOP || it->kind == BITEM_VID_SOUND ||
                              it->kind == BITEM_VIDEO_BOX ||
                              ((it->kind == BITEM_IMG_BMP || it->kind == BITEM_IMG_ALT) && it->href[0]));
            if (!clickable) continue;
            int dy = vy + it->y - t->scroll_y;
            int dx = wx + it->x;
            int hit_h = (it->kind == BITEM_VIDEO_BOX) ? (it->h + 14) : it->h;
            if (ms->x >= dx && ms->x <= dx + it->w && ms->y >= dy && ms->y <= dy + hit_h) {
                new_hover = i;
                *out_cursor = (it->kind == BITEM_GOOGLE_INPUT) ? CURSOR_IBEAM : CURSOR_HAND;
                break;
            }
        }
    }
    if (new_hover != g_hover_idx) { g_hover_idx = new_hover; redraw = true; }
    if (!ms->left_pressed) return redraw;

    if (g_lock_popup) { g_lock_popup = false; return true; }

    /* Tab bar */
    if (ms->y >= wy && ms->y < wy + 30) {
        int tx = wx + 6;
        int max_tw = (ww - 50) / (g_tab_count > 0 ? g_tab_count : 1);
        if (max_tw > 164) max_tw = 164;
        if (max_tw < 78) max_tw = 78;
        for (int i = 0; i < g_tab_count; i++) {
            if (ms->x >= tx && ms->x < tx + max_tw - 2) {
                if (g_tab_count > 1 && ms->x >= tx + max_tw - 20) close_tab(i);
                else if (i != g_tab_act) { g_tab_act = i; navigate_internal(cur_tab()->url, false, 0); }
                return true;
            }
            tx += max_tw;
        }
        if (g_tab_count < BR_MAX_TABS && ms->x >= tx + 4 && ms->x < tx + 28) {
            add_new_tab("about:home"); return true;
        }
    }

    if (ms->y >= ny + 6 && ms->y < ny + 32 && ms->x >= ux + 2 && ms->x < ux + 36) {
        g_lock_popup = true; return true;
    }
    if (ms->x >= ux + 36 && ms->x < ux + uw && ms->y >= ny + 6 && ms->y < ny + 32) {
        g_url_editing = true; g_google_editing = false; g_url_len = (int)k_strlen(t->url); return true;
    }
    if (g_url_editing) { g_url_editing = false; redraw = true; }

    if (ms->y >= ny + 6 && ms->y < ny + 32) {
        if (ms->x >= wx + 6  && ms->x < wx + 30  && t->hist_pos > 0) { t->hist_pos--; navigate_internal(t->hist[t->hist_pos], false, 0); return true; }
        if (ms->x >= wx + 33 && ms->x < wx + 57  && t->hist_pos + 1 < t->hist_count) { t->hist_pos++; navigate_internal(t->hist[t->hist_pos], false, 0); return true; }
        if (ms->x >= wx + 60 && ms->x < wx + 84) { navigate_internal(t->url, false, 0); return true; }
        if (ms->x >= wx + 87 && ms->x < wx + 111) { navigate_internal("about:home", true, 0); return true; }
        if (ms->x >= wx + ww - 38 && ms->x < wx + ww - 6) { navigate_internal(t->url, true, 0); return true; }
    }

    if (ms->y >= by && ms->y < by + 24) {
        if (ms->x >= wx + 6   && ms->x < wx + 62)  { navigate_internal("about:home", true, 0); return true; }
        if (ms->x >= wx + 66  && ms->x < wx + 124) { navigate_internal("about:games", true, 0); return true; }
        if (ms->x >= wx + 128 && ms->x < wx + 180) { navigate_internal("about:apps", true, 0); return true; }
        if (ms->x >= wx + 184 && ms->x < wx + 252) { navigate_internal("about:youtube", true, 0); return true; }
        if (ms->x >= wx + 256 && ms->x < wx + 312) { navigate_internal("about:media", true, 0); return true; }
        if (ms->x >= wx + 316 && ms->x < wx + 378) { navigate_internal("about:js", true, 0); return true; }
        if (ms->x >= wx + 382 && ms->x < wx + 464) { navigate_internal(AETHER_PORTAL_URL, true, 0); return true; }
        if (ms->x >= wx + 468 && ms->x < wx + 524) { navigate_internal("about:docs", true, 0); return true; }
        if (ms->x >= wx + 528 && ms->x < wx + 582) { navigate_internal("about:help", true, 0); return true; }
    }

    int sx = wx + ww - 14;
    if (ms->x >= sx && ms->x < wx + ww && ms->y >= vy && ms->y < vy + vh) {
        if (ms->y < vy + vh / 2) t->scroll_y -= 90;
        else t->scroll_y += 90;
        if (t->scroll_y < 0) t->scroll_y = 0;
        if (t->scroll_y > max_scroll) t->scroll_y = max_scroll;
        return true;
    }

    if (new_hover >= 0) {
        const bitem_t *it = &g_items[new_hover];
        if (it->kind == BITEM_GOOGLE_INPUT) { g_google_editing = true; g_url_editing = false; return true; }
        if (it->kind == BITEM_GOOGLE_BTN_SEARCH || it->kind == BITEM_GOOGLE_BTN_LUCKY) {
            g_google_editing = false;
            char tgt[120];
            k_strcpy(tgt, "about:google?q=");
            k_strcat(tgt, g_google_query[0] ? g_google_query : (it->kind == BITEM_GOOGLE_BTN_LUCKY ? "ai+studio" : ""));
            navigate_internal(tgt, true, 0);
            return true;
        }
        if (it->kind == BITEM_VIDEO_BOX && g_vid.active && g_vid.frames > 0) {
            int dx = wx + it->x;
            int rel = ms->x - dx;
            if (rel < 0) rel = 0;
            if (rel >= it->w) rel = it->w - 1;
            g_vid.cur_frame = (rel * g_vid.frames) / (it->w > 0 ? it->w : 1);
            g_vid.last_ms = timer_get_ms();
            return true;
        }
        if (it->kind == BITEM_VID_PLAY) {
            g_vid.playing = !g_vid.playing;
            g_vid.last_ms = timer_get_ms();
            if (g_vid.playing && g_vid.sound_on) hda_play_track(1);
            else hda_stop();
            return true;
        }
        if (it->kind == BITEM_VID_STOP) {
            g_vid.playing = false;
            g_vid.cur_frame = 0;
            hda_stop();
            return true;
        }
        if (it->kind == BITEM_VID_SOUND) {
            g_vid.sound_on = !g_vid.sound_on;
            if (g_vid.playing && g_vid.sound_on) hda_play_track(1);
            else hda_stop();
            return true;
        }
        if (it->kind == BITEM_BTN_NET) {
            if (it->href[0]) { navigate_internal(it->href, true, 0); return true; }
            net_try_usb_tether(false);
            net_dhcp_discover(false);
            navigate_internal(t->url, false, 0);
            return true;
        }
        if (it->kind == BITEM_BTN_OTA) {
            updater_run(false, true);
            k_strncpy(g_status, updater_get_last()->last_msg, sizeof(g_status));
            return true;
        }
        if ((it->kind == BITEM_LINK || it->kind == BITEM_TILE || it->kind == BITEM_BTN_HTML ||
             it->kind == BITEM_IMG_BMP || it->kind == BITEM_IMG_ALT) && it->href[0]) {
            char next[160];
            resolve_url(t->url, it->href, next, sizeof(next));
            navigate_internal(next, true, 0);
            return true;
        }
    } else if (g_google_editing) {
        g_google_editing = false; redraw = true;
    }
    return redraw;
}

bool browser_gui_handle_key(uint8_t k) {
    br_tab_t *t = cur_tab();
    if (k == KEY_CTRL_L) { /* foca a barra de endereco */
        g_google_editing = false; g_url_editing = true;
        g_url_len = 0; t->url[0] = 0;
        return true;
    }

    if (g_google_editing) {
        if (k == '\n') {
            g_google_editing = false;
            char tgt[120]; k_strcpy(tgt, "about:google?q="); k_strcat(tgt, g_google_query);
            navigate_internal(tgt, true, 0); return true;
        }
        if (k == 27) { g_google_editing = false; return true; }
        if (k == '\b') { if (g_google_len > 0) g_google_query[--g_google_len] = '\0'; return true; }
        if (k_isprint((char)k) && g_google_len < (int)sizeof(g_google_query) - 2) {
            g_google_query[g_google_len++] = (char)k; g_google_query[g_google_len] = '\0'; return true;
        }
        return false;
    }
    if (g_url_editing) {
        if (k == '\n') { navigate_internal(t->url, true, 0); return true; }
        if (k == 27) { g_url_editing = false; return true; }
        if (k == '\b') { if (g_url_len > 0) t->url[--g_url_len] = '\0'; return true; }
        if (k_isprint((char)k) && g_url_len < (int)sizeof(t->url) - 2) {
            t->url[g_url_len++] = (char)k; t->url[g_url_len] = '\0'; return true;
        }
        return false;
    }
    if (k == ' ' && g_vid.active) {
        g_vid.playing = !g_vid.playing;
        g_vid.last_ms = timer_get_ms();
        if (g_vid.playing && g_vid.sound_on) hda_play_track(1); else hda_stop();
        return true;
    }
    if (k == KEY_UP)   { t->scroll_y = t->scroll_y > 36 ? t->scroll_y - 36 : 0; return true; }
    if (k == KEY_DOWN) { t->scroll_y += 36; return true; }
    if (k == KEY_PGUP) { t->scroll_y = t->scroll_y > 160 ? t->scroll_y - 160 : 0; return true; }
    if (k == KEY_PGDN) { t->scroll_y += 160; return true; }
    if (k == KEY_F5)   { navigate_internal(t->url, false, 0); return true; }
    return false;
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
    .win_w       = 740,
    .win_h       = 520,
    .title       = "AetherChrome - Navegador",
    .reserved    = { 0, 0 },
};

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_aex_api = api;
    const aex_call_t *call = (const aex_call_t *)ptr;
    switch (op) {
        case AEX_OP_INIT:
            browser_gui_init();
            return 1;
        case AEX_OP_OPEN:
            if (call && call->ptr) browser_gui_open_url((const char *)call->ptr);
            return 1;
        case AEX_OP_DRAW:
            browser_gui_draw(a, b, c, d, call ? (call->a != 0) : true);
            return 1;
        case AEX_OP_MOUSE:
            if (!call) return 0;
            return browser_gui_handle_mouse(a, b, c, d,
                                            (const mouse_state_t *)call->ptr,
                                            (cursor_style_t *)call->out_ptr) ? 1 : 0;
        case AEX_OP_KEY:
            return browser_gui_handle_key((uint8_t)a) ? 1 : 0;
        case AEX_OP_TICK:
            return browser_gui_tick((uint32_t)a) ? 1 : 0;
        default:
            return 0;
    }
}
#endif
