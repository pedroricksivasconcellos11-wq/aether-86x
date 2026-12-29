/*
 * Aether-x86 OS v3.15 - AetherRAR (WinRAR-Style Archive Manager, WINRAR.AEX)
 * Real freestanding 32-bit C archive engine:
 *   - ZIP (PKZIP): list, view, test CRC-32, extract (Store + DEFLATE), & create real .ZIP
 *   - TAR (ustar): list, view, test header checksum, & extract
 *   - GZ  (RFC 1952): list, view, test CRC-32, & decompress via RFC 1951 DEFLATE
 *   - RAR (v4 & v5): real binary header inspector (names, sizes, CRC, method);
 *     extracts uncompressed Store entries; clearly notes proprietary RARLAB compression.
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define WR_MAX_ENTRIES   48
#define WR_MAX_ARCH_BUF  (512U * 1024U)
#define WR_MAX_DEC_BUF   (256U * 1024U)
#define WR_NAME_CAP      44

enum {
    MODE_DIR = 0,
    MODE_ARCHIVE = 1,
};

enum {
    ARCH_NONE = 0,
    ARCH_ZIP  = 1,
    ARCH_TAR  = 2,
    ARCH_GZ   = 3,
    ARCH_RAR4 = 4,
    ARCH_RAR5 = 5,
};

typedef struct {
    char     name[WR_NAME_CAP];
    bool     is_dir;
    uint32_t size;       /* Uncompressed size */
    uint32_t comp_size;  /* Packed size */
    uint32_t crc;        /* CRC-32 (or checksum) */
    uint32_t offset;     /* LFH / data offset inside archive */
    uint16_t method;     /* ZIP method / RAR method */
    bool     ok_flag;    /* Tested OK flag */
} wr_entry_t;

static const aex_api_t *g_api = NULL;
static bool        g_init = false;
static int         g_mode = MODE_DIR;
static int         g_arch_type = ARCH_NONE;
static bool        g_use_ramfs = false;
static char        g_arch_name[FAT32_MAX_NAME];
static uint8_t    *g_arch_buf = NULL;
static uint32_t    g_arch_len = 0;

static wr_entry_t  g_entries[WR_MAX_ENTRIES];
static int         g_entry_count = 0;
static int         g_sel = 0;
static int         g_scroll = 0;
static uint32_t    g_last_click_ms = 0;
static int         g_last_click_idx = -1;

static char        g_status[96] = "Pronto. Clique 'Criar Demo' ou abra um .ZIP/.TAR/.GZ/.RAR";
static bool        g_info_open = false;
static char        g_info_title[48];
static char        g_info_lines[10][64];
static int         g_info_count = 0;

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
    .win_w       = 540,
    .win_h       = 408,
    .title       = "AetherRAR (WinRAR-Style)",
    .reserved    = { 0, 0 },
};

/* ---------------- Little / Big Endian & String Helpers ---------------- */
static uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static void wr_le16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}
static void wr_le32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static bool ends_ci(const char *s, const char *suf) {
    int sl = (int)g_api->k_strlen(s);
    int pl = (int)g_api->k_strlen(suf);
    if (sl < pl) return false;
    for (int i = 0; i < pl; i++) {
        if (g_api->k_tolower(s[sl - pl + i]) != g_api->k_tolower(suf[i])) return false;
    }
    return true;
}

static void fmt_u32(uint32_t v, char *out) {
    g_api->k_utoa(v, out, 10);
}

static void fmt_hex8(uint32_t v, char *out) {
    static const char hx[] = "0123456789ABCDEF";
    for (int i = 7; i >= 0; i--) {
        out[7 - i] = hx[(v >> (i * 4)) & 0xFU];
    }
    out[8] = '\0';
}

static void fmt_size_short(uint32_t sz, char *out) {
    char nb[16];
    if (sz >= 1024U * 1024U) {
        fmt_u32(sz / (1024U * 1024U), nb);
        g_api->k_strcpy(out, nb);
        g_api->k_strcat(out, " MB");
    } else if (sz >= 1024U) {
        fmt_u32(sz / 1024U, nb);
        g_api->k_strcpy(out, nb);
        g_api->k_strcat(out, " KB");
    } else {
        fmt_u32(sz, nb);
        g_api->k_strcpy(out, nb);
        g_api->k_strcat(out, " B");
    }
}

static void set_status(const char *s) {
    g_api->k_strncpy(g_status, s, sizeof(g_status) - 1U);
    g_status[sizeof(g_status) - 1U] = '\0';
}

static void copy_base_name(const char *src, char *dst, int cap) {
    int last = -1;
    for (int i = 0; src[i]; i++) {
        if (src[i] == '/' || src[i] == '\\') last = i;
    }
    const char *b = (last >= 0) ? (src + last + 1) : src;
    if (!b[0]) b = src;
    g_api->k_strncpy(dst, b, (size_t)(cap - 1));
    dst[cap - 1] = '\0';
}

/* ---------------- IEEE 802.3 CRC-32 ---------------- */
static uint32_t crc32_calc(const uint8_t *data, uint32_t len) {
    uint32_t crc = 0xFFFFFFFFU;
    for (uint32_t i = 0; i < len; i++) {
        crc ^= (uint32_t)data[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)(-(int32_t)(crc & 1U));
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}

/* ---------------- RFC 1951 DEFLATE Inflater ---------------- */
#define WR_HUFF_MAX_BITS 15
#define WR_HUFF_MAX_SYMS 288

typedef struct {
    uint16_t count[WR_HUFF_MAX_BITS + 1];
    uint16_t sym[WR_HUFF_MAX_SYMS];
} wr_huff_t;

typedef struct {
    const uint8_t *src;
    uint32_t       src_len;
    uint32_t       byte_pos;
    uint32_t       bit_buf;
    int            bit_cnt;
    bool           err;
} wr_br_t;

static void wbr_fill(wr_br_t *br, int need) {
    while (br->bit_cnt < need && br->byte_pos < br->src_len) {
        br->bit_buf |= ((uint32_t)br->src[br->byte_pos++]) << br->bit_cnt;
        br->bit_cnt += 8;
    }
}

static uint32_t wbr_bits(wr_br_t *br, int n) {
    if (n == 0) return 0;
    wbr_fill(br, n);
    if (br->bit_cnt < n) { br->err = true; return 0; }
    uint32_t v = br->bit_buf & ((1U << n) - 1U);
    br->bit_buf >>= n;
    br->bit_cnt -= n;
    return v;
}

static void wbr_align(wr_br_t *br) {
    int d = br->bit_cnt & 7;
    br->bit_buf >>= d;
    br->bit_cnt -= d;
}

static uint16_t wbr_u16(wr_br_t *br) {
    uint32_t lo = wbr_bits(br, 8);
    uint32_t hi = wbr_bits(br, 8);
    return (uint16_t)(lo | (hi << 8));
}

static bool wr_huff_build(wr_huff_t *t, const uint8_t *lens, int nsyms) {
    uint16_t offs[WR_HUFF_MAX_BITS + 1];
    for (int i = 0; i <= WR_HUFF_MAX_BITS; i++) t->count[i] = 0;
    for (int s = 0; s < nsyms; s++) {
        if (lens[s] > WR_HUFF_MAX_BITS) return false;
        t->count[lens[s]]++;
    }
    t->count[0] = 0;
    uint16_t left = 1;
    for (int len = 1; len <= WR_HUFF_MAX_BITS; len++) {
        left <<= 1;
        if (left < t->count[len]) return false;
        left = (uint16_t)(left - t->count[len]);
    }
    offs[1] = 0;
    for (int len = 1; len < WR_HUFF_MAX_BITS; len++)
        offs[len + 1] = (uint16_t)(offs[len] + t->count[len]);
    for (int s = 0; s < nsyms; s++)
        if (lens[s] != 0) t->sym[offs[lens[s]]++] = (uint16_t)s;
    return true;
}

static int wr_huff_dec(wr_br_t *br, const wr_huff_t *t) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= WR_HUFF_MAX_BITS; len++) {
        code |= (int)wbr_bits(br, 1);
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

static void wr_fixed_trees(wr_huff_t *lit, wr_huff_t *dist) {
    uint8_t lens[288], dlens[32];
    int i = 0;
    for (; i <= 143; i++) lens[i] = 8;
    for (; i <= 255; i++) lens[i] = 9;
    for (; i <= 279; i++) lens[i] = 7;
    for (; i <= 287; i++) lens[i] = 8;
    wr_huff_build(lit, lens, 288);
    for (int j = 0; j < 32; j++) dlens[j] = 5;
    wr_huff_build(dist, dlens, 32);
}

static bool wr_dyn_trees(wr_br_t *br, wr_huff_t *lit, wr_huff_t *dist) {
    static const uint8_t CL_ORD[19] = {
        16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15
    };
    uint32_t hlit  = wbr_bits(br, 5) + 257U;
    uint32_t hdist = wbr_bits(br, 5) + 1U;
    uint32_t hclen = wbr_bits(br, 4) + 4U;
    if (br->err || hlit > 286U || hdist > 30U || hclen > 19U) return false;
    uint8_t cl_lens[19];
    memset(cl_lens, 0, sizeof(cl_lens));
    for (uint32_t i = 0; i < hclen; i++) cl_lens[CL_ORD[i]] = (uint8_t)wbr_bits(br, 3);
    if (br->err) return false;
    wr_huff_t cl_tree;
    if (!wr_huff_build(&cl_tree, cl_lens, 19)) return false;
    uint8_t all[288 + 32];
    memset(all, 0, sizeof(all));
    uint32_t total = hlit + hdist, idx = 0;
    while (idx < total) {
        int s = wr_huff_dec(br, &cl_tree);
        if (s < 0) return false;
        if (s < 16) all[idx++] = (uint8_t)s;
        else {
            uint8_t rv = 0; uint32_t rc = 0;
            if (s == 16) { if (idx == 0) return false; rv = all[idx - 1]; rc = wbr_bits(br, 2) + 3U; }
            else if (s == 17) { rv = 0; rc = wbr_bits(br, 3) + 3U; }
            else { rv = 0; rc = wbr_bits(br, 7) + 11U; }
            if (br->err || idx + rc > total) return false;
            for (uint32_t k = 0; k < rc; k++) all[idx++] = rv;
        }
    }
    return wr_huff_build(lit, all, (int)hlit) && wr_huff_build(dist, all + hlit, (int)hdist);
}

static bool wr_inflate(const uint8_t *src, uint32_t src_len, uint8_t *dst, uint32_t dst_cap, uint32_t *out_len) {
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
    wr_huff_t *lit = (wr_huff_t *)g_api->kmalloc(sizeof(wr_huff_t));
    wr_huff_t *dist = (wr_huff_t *)g_api->kmalloc(sizeof(wr_huff_t));
    if (!lit || !dist) {
        if (lit) g_api->kfree(lit);
        if (dist) g_api->kfree(dist);
        return false;
    }
    wr_br_t br;
    memset(&br, 0, sizeof(br));
    br.src = src; br.src_len = src_len;
    uint32_t out_pos = 0, bfinal = 0;
    bool ok = true;
    do {
        bfinal = wbr_bits(&br, 1);
        uint32_t btype = wbr_bits(&br, 2);
        if (br.err) { ok = false; break; }
        if (btype == 0U) {
            wbr_align(&br);
            uint16_t len = wbr_u16(&br), nlen = wbr_u16(&br);
            if (br.err || ((uint32_t)len + (uint32_t)nlen) != 0xFFFFU) { ok = false; break; }
            for (uint16_t i = 0; i < len; i++) {
                uint8_t b = (uint8_t)wbr_bits(&br, 8);
                if (br.err || out_pos >= dst_cap) { ok = false; break; }
                dst[out_pos++] = b;
            }
            if (!ok) break;
        } else if (btype == 1U || btype == 2U) {
            if (btype == 1U) wr_fixed_trees(lit, dist);
            else if (!wr_dyn_trees(&br, lit, dist)) { ok = false; break; }
            for (;;) {
                int sym = wr_huff_dec(&br, lit);
                if (sym < 0 || br.err) { ok = false; break; }
                if (sym < 256) {
                    if (out_pos >= dst_cap) { ok = false; break; }
                    dst[out_pos++] = (uint8_t)sym;
                } else if (sym == 256) break;
                else {
                    int li = sym - 257;
                    if (li < 0 || li >= 29) { ok = false; break; }
                    uint32_t mlen = LBASE[li] + wbr_bits(&br, LEXT[li]);
                    int ds = wr_huff_dec(&br, dist);
                    if (ds < 0 || ds >= 30 || br.err) { ok = false; break; }
                    uint32_t dval = DBASE[ds] + wbr_bits(&br, DEXT[ds]);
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
        } else { ok = false; break; }
    } while (!bfinal);
    g_api->kfree(lit);
    g_api->kfree(dist);
    if (out_len) *out_len = out_pos;
    return ok;
}

/* ---------------- Storage Helpers (FAT32 / RAMFS) ---------------- */
static void free_arch(void) {
    if (g_arch_buf) { g_api->kfree(g_arch_buf); g_arch_buf = NULL; }
    g_arch_len = 0;
    g_arch_type = ARCH_NONE;
    g_arch_name[0] = '\0';
}

static bool fs_write_out(const char *name, const uint8_t *data, uint32_t len) {
    char clean[32];
    copy_base_name(name, clean, sizeof(clean));
    if (!g_use_ramfs && g_api->fat32_is_mounted()) {
        fat32_vol_info_t vi;
        g_api->fat32_get_vol_info(&vi);
        if (!g_api->disk_needs_confirmation(vi.dev_idx)) {
            if (g_api->fat32_write_file(clean, data, len)) return true;
        }
    }
    return g_api->ramfs_write(clean, data, len, false);
}

static bool fs_read_file(const char *name, uint8_t **out_buf, uint32_t *out_len) {
    if (g_use_ramfs || !g_api->fat32_is_mounted()) {
        int idx = g_api->ramfs_find(name);
        if (idx < 0) return false;
        const ramfs_file_t *f = g_api->ramfs_get(idx);
        if (!f || f->size > WR_MAX_ARCH_BUF) return false;
        uint8_t *b = (uint8_t *)g_api->kmalloc(f->size ? f->size : 1U);
        if (!b) return false;
        if (f->size) memcpy(b, f->data, f->size);
        *out_buf = b; *out_len = f->size;
        return true;
    } else {
        fat32_entry_t st;
        if (!g_api->fat32_stat(name, &st) || st.is_dir || st.size > WR_MAX_ARCH_BUF) return false;
        uint8_t *b = (uint8_t *)g_api->kmalloc(st.size ? st.size : 1U);
        if (!b) return false;
        uint32_t rx = 0;
        if (!g_api->fat32_read_file(name, b, st.size, &rx)) { g_api->kfree(b); return false; }
        *out_buf = b; *out_len = rx;
        return true;
    }
}

static void refresh_dir(void) {
    g_mode = MODE_DIR;
    free_arch();
    g_entry_count = 0;
    g_sel = 0;
    g_scroll = 0;
    g_info_open = false;

    if (!g_use_ramfs && g_api->fat32_is_mounted()) {
        fat32_entry_t fe[WR_MAX_ENTRIES];
        int n = g_api->fat32_list(g_api->fat32_getcwd(), fe, WR_MAX_ENTRIES);
        for (int i = 0; i < n && g_entry_count < WR_MAX_ENTRIES; i++) {
            wr_entry_t *e = &g_entries[g_entry_count++];
            memset(e, 0, sizeof(*e));
            g_api->k_strncpy(e->name, fe[i].name, WR_NAME_CAP - 1);
            e->is_dir = fe[i].is_dir;
            e->size = fe[i].size;
            e->comp_size = fe[i].size;
        }
        set_status("Listando FAT32. Duplo-clique em .ZIP/.TAR/.GZ/.RAR para abrir.");
    } else {
        g_use_ramfs = true;
        for (int i = 0; i < 32 && g_entry_count < WR_MAX_ENTRIES; i++) {
            const ramfs_file_t *f = g_api->ramfs_get(i);
            if (!f || !f->used) continue;
            wr_entry_t *e = &g_entries[g_entry_count++];
            memset(e, 0, sizeof(*e));
            g_api->k_strncpy(e->name, f->name, WR_NAME_CAP - 1);
            e->is_dir = false;
            e->size = f->size;
            e->comp_size = f->size;
        }
        set_status("RAMFS ativo. Monte FAT32 ou clique 'Criar Demo' para testar ZIP!");
    }
}

/* ---------------- Archive Parsers: ZIP, TAR, GZ, RAR4/5 ---------------- */
static bool parse_zip(const uint8_t *buf, uint32_t len) {
    if (len < 22U) return false;
    int32_t eocd = -1;
    uint32_t start_s = (len > 65557U) ? (len - 65557U) : 0U;
    for (int32_t i = (int32_t)(len - 22U); i >= (int32_t)start_s; i--) {
        if (rd_le32(buf + i) == 0x06054B50U) { eocd = i; break; }
    }
    if (eocd < 0) return false;
    uint16_t count = rd_le16(buf + eocd + 10);
    uint32_t cd_off = rd_le32(buf + eocd + 16);
    if (cd_off >= len) return false;

    g_entry_count = 0;
    uint32_t p = cd_off;
    for (uint16_t i = 0; i < count && g_entry_count < WR_MAX_ENTRIES; i++) {
        if (p + 46U > len || rd_le32(buf + p) != 0x02014B50U) break;
        uint16_t method = rd_le16(buf + p + 10);
        uint32_t crc    = rd_le32(buf + p + 16);
        uint32_t csz    = rd_le32(buf + p + 20);
        uint32_t usz    = rd_le32(buf + p + 24);
        uint16_t nlen   = rd_le16(buf + p + 28);
        uint16_t elen   = rd_le16(buf + p + 30);
        uint16_t clen   = rd_le16(buf + p + 32);
        uint32_t lfh    = rd_le32(buf + p + 42);
        if (p + 46U + nlen + elen + clen > len) break;

        wr_entry_t *e = &g_entries[g_entry_count++];
        memset(e, 0, sizeof(*e));
        uint16_t cp = nlen < (WR_NAME_CAP - 1) ? nlen : (WR_NAME_CAP - 1);
        memcpy(e->name, buf + p + 46U, cp);
        e->name[cp] = '\0';
        e->is_dir = (cp > 0 && e->name[cp - 1] == '/');
        e->size = usz;
        e->comp_size = csz;
        e->crc = crc;
        e->method = method;
        e->offset = lfh;
        p += 46U + nlen + elen + clen;
    }
    g_arch_type = ARCH_ZIP;
    return true;
}

static uint32_t parse_octal(const uint8_t *p, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n && p[i] != '\0'; i++) {
        if (p[i] == ' ') continue;
        if (p[i] < '0' || p[i] > '7') break;
        v = (v << 3) | (uint32_t)(p[i] - '0');
    }
    return v;
}

static bool tar_hdr_checksum_ok(const uint8_t *hdr) {
    uint32_t sum = 0;
    for (int i = 0; i < 512; i++) sum += (i >= 148 && i < 156) ? ' ' : hdr[i];
    return sum > 256U && sum == parse_octal(hdr + 148, 8);
}

static bool tar_is_valid(const uint8_t *buf, uint32_t len) {
    if (len < 512U) return false;
    if (memcmp(buf + 257, "ustar", 5) == 0) return true;
    return tar_hdr_checksum_ok(buf);
}

static bool parse_tar(const uint8_t *buf, uint32_t len) {
    if (!tar_is_valid(buf, len)) return false;
    g_entry_count = 0;
    uint32_t p = 0;
    while (p + 512U <= len && g_entry_count < WR_MAX_ENTRIES) {
        if (buf[p] == 0) break;
        uint32_t sz = parse_octal(buf + p + 124, 12);
        uint32_t chk = parse_octal(buf + p + 148, 8);
        uint8_t tf = buf[p + 156];
        wr_entry_t *e = &g_entries[g_entry_count++];
        memset(e, 0, sizeof(*e));
        g_api->k_strncpy(e->name, (const char *)(buf + p), WR_NAME_CAP - 1);
        e->is_dir = (tf == '5');
        e->size = sz;
        e->comp_size = sz;
        e->crc = chk;
        e->offset = p + 512U;
        uint32_t blk = (sz + 511U) & ~511U;
        p += 512U + blk;
    }
    g_arch_type = ARCH_TAR;
    return true;
}

static bool parse_gz(const uint8_t *buf, uint32_t len, const char *arch_name) {
    if (len < 18U || buf[0] != 0x1FU || buf[1] != 0x8BU || buf[2] != 0x08U) return false;
    uint8_t flg = buf[3];
    uint32_t pos = 10U;
    char fname[WR_NAME_CAP];
    fname[0] = '\0';
    if (flg & 0x04U) {
        if (pos + 2U > len) return false;
        pos += 2U + rd_le16(buf + pos);
    }
    if (flg & 0x08U) {
        int ni = 0;
        while (pos < len && buf[pos] != 0) {
            if (ni < WR_NAME_CAP - 1) fname[ni++] = (char)buf[pos];
            pos++;
        }
        fname[ni] = '\0';
        pos++;
    }
    if (flg & 0x10U) { while (pos < len && buf[pos] != 0) pos++; pos++; }
    if (flg & 0x02U) pos += 2U;
    if (pos + 8U > len) return false;

    if (!fname[0]) {
        g_api->k_strncpy(fname, arch_name, WR_NAME_CAP - 1);
        int l = (int)g_api->k_strlen(fname);
        if (l > 3 && ends_ci(fname, ".gz")) fname[l - 3] = '\0';
        else g_api->k_strcat(fname, ".out");
    }
    g_entry_count = 1;
    memset(&g_entries[0], 0, sizeof(wr_entry_t));
    g_api->k_strncpy(g_entries[0].name, fname, WR_NAME_CAP - 1);
    g_entries[0].comp_size = len - pos - 8U;
    g_entries[0].crc = rd_le32(buf + len - 8U);
    g_entries[0].size = rd_le32(buf + len - 4U);
    g_entries[0].offset = pos;
    g_entries[0].method = 8;
    g_arch_type = ARCH_GZ;
    return true;
}

static uint32_t rar5_vint(const uint8_t *buf, uint32_t len, uint32_t *pos) {
    uint32_t v = 0;
    int shift = 0;
    while (*pos < len && shift < 28) {
        uint8_t b = buf[(*pos)++];
        v |= ((uint32_t)(b & 0x7FU)) << shift;
        if (!(b & 0x80U)) break;
        shift += 7;
    }
    return v;
}

static bool parse_rar(const uint8_t *buf, uint32_t len) {
    if (len < 16U) return false;
    static const uint8_t sig4[7] = { 'R','a','r','!',0x1A,0x07,0x00 };
    static const uint8_t sig5[8] = { 'R','a','r','!',0x1A,0x07,0x01,0x00 };

    g_entry_count = 0;
    if (memcmp(buf, sig4, 7) == 0) {
        uint32_t p = 7U;
        while (p + 7U <= len && g_entry_count < WR_MAX_ENTRIES) {
            uint8_t htype = buf[p + 2];
            uint16_t hflags = rd_le16(buf + p + 3);
            uint16_t hsz = rd_le16(buf + p + 5);
            if (hsz < 7U || p + hsz > len) break;
            uint32_t add_sz = (hflags & 0x8000U) && p + 11U <= len ? rd_le32(buf + p + 7) : 0U;
            if (htype == 0x74U && p + 32U <= len) {
                uint32_t csz = rd_le32(buf + p + 7);
                uint32_t usz = rd_le32(buf + p + 11);
                uint32_t crc = rd_le32(buf + p + 16);
                uint8_t meth = buf[p + 25];
                uint16_t nlen = rd_le16(buf + p + 26);
                uint32_t dattr = rd_le32(buf + p + 28);
                wr_entry_t *e = &g_entries[g_entry_count++];
                memset(e, 0, sizeof(*e));
                uint32_t cp = nlen < (WR_NAME_CAP - 1) ? nlen : (WR_NAME_CAP - 1);
                if (p + 32U + cp <= len) memcpy(e->name, buf + p + 32U, cp);
                e->name[cp] = '\0';
                e->is_dir = (dattr & 0x10U) != 0 || ((hflags & 0xE0U) == 0xE0U);
                e->comp_size = csz;
                e->size = usz;
                e->crc = crc;
                e->method = (uint16_t)meth; /* 0x30 = Store */
                e->offset = p + hsz;
                add_sz = csz;
            } else if (htype == 0x7BU) break;
            if (p + hsz + add_sz <= p) break;
            p += hsz + add_sz;
        }
        g_arch_type = ARCH_RAR4;
        return true;
    }

    if (memcmp(buf, sig5, 8) == 0) {
        uint32_t p = 8U;
        while (p + 8U <= len && g_entry_count < WR_MAX_ENTRIES) {
            uint32_t hcrc = rd_le32(buf + p); (void)hcrc;
            p += 4U;
            uint32_t hsz = (uint32_t)rar5_vint(buf, len, &p);
            uint32_t hstart = p;
            if (hsz == 0 || hstart + hsz > len) break;
            uint32_t htype = (uint32_t)rar5_vint(buf, len, &p);
            uint32_t hflags = (uint32_t)rar5_vint(buf, len, &p);
            uint32_t extra_sz = (hflags & 0x01U) ? (uint32_t)rar5_vint(buf, len, &p) : 0U;
            uint32_t data_sz = (hflags & 0x02U) ? (uint32_t)rar5_vint(buf, len, &p) : 0U;
            (void)extra_sz;
            if (htype == 2U) { /* File header */
                uint32_t fflags = (uint32_t)rar5_vint(buf, len, &p);
                uint32_t usz = (uint32_t)rar5_vint(buf, len, &p);
                (void)rar5_vint(buf, len, &p); /* attrs */
                if (fflags & 0x02U) { if (p + 4U <= len) p += 4U; } /* mtime */
                uint32_t crc = 0;
                if (fflags & 0x04U) { if (p + 4U <= len) { crc = rd_le32(buf + p); p += 4U; } }
                uint32_t comp_info = (uint32_t)rar5_vint(buf, len, &p);
                (void)rar5_vint(buf, len, &p); /* host OS */
                uint32_t nlen = (uint32_t)rar5_vint(buf, len, &p);
                wr_entry_t *e = &g_entries[g_entry_count++];
                memset(e, 0, sizeof(*e));
                uint32_t cp = nlen < (WR_NAME_CAP - 1) ? nlen : (WR_NAME_CAP - 1);
                if (p + cp <= len) memcpy(e->name, buf + p, cp);
                e->name[cp] = '\0';
                e->is_dir = (fflags & 0x01U) != 0;
                e->size = usz;
                e->comp_size = data_sz;
                e->crc = crc;
                e->method = (uint16_t)((comp_info >> 7) & 0x07U); /* 0 = Store */
                e->offset = hstart + hsz;
            } else if (htype == 5U) break;
            if (hstart + hsz + data_sz <= hstart) break;
            p = hstart + hsz + data_sz;
        }
        g_arch_type = ARCH_RAR5;
        return true;
    }
    return false;
}

/* ---------------- Extract / Verify Single Entry ---------------- */
static bool extract_entry_mem(int idx, uint8_t **out_buf, uint32_t *out_len, bool *crc_ok) {
    if (idx < 0 || idx >= g_entry_count || !g_arch_buf) return false;
    const wr_entry_t *e = &g_entries[idx];
    if (e->is_dir) return false;
    if (crc_ok) *crc_ok = false;

    if (g_arch_type == ARCH_ZIP) {
        if (e->offset + 30U > g_arch_len || rd_le32(g_arch_buf + e->offset) != 0x04034B50U) return false;
        uint16_t nlen = rd_le16(g_arch_buf + e->offset + 26);
        uint16_t elen = rd_le16(g_arch_buf + e->offset + 28);
        uint32_t doff = e->offset + 30U + nlen + elen;
        if (doff + e->comp_size > g_arch_len) return false;
        if (e->size > WR_MAX_DEC_BUF) return false;
        uint8_t *dst = (uint8_t *)g_api->kmalloc(e->size ? e->size : 1U);
        if (!dst) return false;
        uint32_t dlen = 0;
        bool ok = false;
        if (e->method == 0U) {
            if (e->comp_size <= e->size) {
                memcpy(dst, g_arch_buf + doff, e->comp_size);
                dlen = e->comp_size;
                ok = true;
            }
        } else if (e->method == 8U) {
            ok = wr_inflate(g_arch_buf + doff, e->comp_size, dst, e->size ? e->size : 1U, &dlen);
        }
        if (!ok) { g_api->kfree(dst); return false; }
        bool cok = (crc32_calc(dst, dlen) == e->crc);
        if (crc_ok) *crc_ok = cok;
        *out_buf = dst; *out_len = dlen;
        return true;
    }

    if (g_arch_type == ARCH_TAR) {
        if (e->offset < 512U || e->offset + e->size > g_arch_len || e->size > WR_MAX_DEC_BUF) return false;
        uint8_t *dst = (uint8_t *)g_api->kmalloc(e->size ? e->size : 1U);
        if (!dst) return false;
        if (e->size) memcpy(dst, g_arch_buf + e->offset, e->size);
        if (crc_ok) *crc_ok = tar_hdr_checksum_ok(g_arch_buf + e->offset - 512U);
        *out_buf = dst; *out_len = e->size;
        return true;
    }

    if (g_arch_type == ARCH_GZ) {
        uint32_t cap = (e->size > 0 && e->size <= WR_MAX_DEC_BUF) ? e->size : WR_MAX_DEC_BUF;
        uint8_t *dst = (uint8_t *)g_api->kmalloc(cap);
        if (!dst) return false;
        uint32_t dlen = 0;
        if (!wr_inflate(g_arch_buf + e->offset, e->comp_size, dst, cap, &dlen)) {
            g_api->kfree(dst); return false;
        }
        bool cok = (crc32_calc(dst, dlen) == e->crc);
        if (crc_ok) *crc_ok = cok;
        *out_buf = dst; *out_len = dlen;
        return true;
    }

    if (g_arch_type == ARCH_RAR4 && e->method == 0x30U) {
        if (e->offset + e->size > g_arch_len || e->size > WR_MAX_DEC_BUF) return false;
        uint8_t *dst = (uint8_t *)g_api->kmalloc(e->size ? e->size : 1U);
        if (!dst) return false;
        memcpy(dst, g_arch_buf + e->offset, e->size);
        if (crc_ok) *crc_ok = (crc32_calc(dst, e->size) == e->crc);
        *out_buf = dst; *out_len = e->size;
        return true;
    }

    if (g_arch_type == ARCH_RAR5 && e->method == 0U) {
        if (e->offset + e->size > g_arch_len || e->size > WR_MAX_DEC_BUF) return false;
        uint8_t *dst = (uint8_t *)g_api->kmalloc(e->size ? e->size : 1U);
        if (!dst) return false;
        memcpy(dst, g_arch_buf + e->offset, e->size);
        if (crc_ok) *crc_ok = (crc32_calc(dst, e->size) == e->crc);
        *out_buf = dst; *out_len = e->size;
        return true;
    }

    return false;
}

/* ---------------- Real PKZIP (.ZIP) Builder (Store + CRC-32) ---------------- */
typedef struct {
    const char    *name;
    const uint8_t *data;
    uint32_t       size;
} zip_src_t;

static bool create_zip_file(const char *zip_name, const zip_src_t *items, int count) {
    uint32_t total = 22U;
    for (int i = 0; i < count; i++) {
        uint32_t nl = (uint32_t)g_api->k_strlen(items[i].name);
        total += 30U + nl + items[i].size + 46U + nl;
    }
    if (total > WR_MAX_ARCH_BUF) return false;
    uint8_t *buf = (uint8_t *)g_api->kmalloc(total);
    if (!buf) return false;
    memset(buf, 0, total);

    uint32_t lfh_offs[24];
    uint32_t crcs[24];
    uint32_t pos = 0;

    for (int i = 0; i < count && i < 24; i++) {
        uint32_t nl = (uint32_t)g_api->k_strlen(items[i].name);
        uint32_t crc = crc32_calc(items[i].data, items[i].size);
        lfh_offs[i] = pos;
        crcs[i] = crc;
        wr_le32(buf + pos, 0x04034B50U);
        wr_le16(buf + pos + 4, 20U);  /* version needed */
        wr_le16(buf + pos + 8, 0U);   /* Store */
        wr_le32(buf + pos + 14, crc);
        wr_le32(buf + pos + 18, items[i].size);
        wr_le32(buf + pos + 22, items[i].size);
        wr_le16(buf + pos + 26, (uint16_t)nl);
        memcpy(buf + pos + 30U, items[i].name, nl);
        pos += 30U + nl;
        if (items[i].size) { memcpy(buf + pos, items[i].data, items[i].size); pos += items[i].size; }
    }

    uint32_t cd_start = pos;
    for (int i = 0; i < count && i < 24; i++) {
        uint32_t nl = (uint32_t)g_api->k_strlen(items[i].name);
        wr_le32(buf + pos, 0x02014B50U);
        wr_le16(buf + pos + 4, 20U);
        wr_le16(buf + pos + 6, 20U);
        wr_le16(buf + pos + 10, 0U);
        wr_le32(buf + pos + 16, crcs[i]);
        wr_le32(buf + pos + 20, items[i].size);
        wr_le32(buf + pos + 24, items[i].size);
        wr_le16(buf + pos + 28, (uint16_t)nl);
        wr_le32(buf + pos + 42, lfh_offs[i]);
        memcpy(buf + pos + 46U, items[i].name, nl);
        pos += 46U + nl;
    }
    uint32_t cd_size = pos - cd_start;
    wr_le32(buf + pos, 0x06054B50U);
    wr_le16(buf + pos + 8, (uint16_t)count);
    wr_le16(buf + pos + 10, (uint16_t)count);
    wr_le32(buf + pos + 12, cd_size);
    wr_le32(buf + pos + 16, cd_start);
    pos += 22U;

    bool ok = fs_write_out(zip_name, buf, pos);
    g_api->kfree(buf);
    return ok;
}

/* ---------------- Actions ---------------- */
static void open_archive_by_name(const char *name) {
    uint8_t *buf = NULL;
    uint32_t len = 0;
    if (!fs_read_file(name, &buf, &len)) {
        set_status("Erro ao ler arquivo (max 512 KB).");
        return;
    }
    free_arch();
    g_arch_buf = buf;
    g_arch_len = len;
    g_api->k_strncpy(g_arch_name, name, FAT32_MAX_NAME - 1);
    g_arch_name[FAT32_MAX_NAME - 1] = '\0';
    g_sel = 0; g_scroll = 0; g_info_open = false;

    bool ok = false;
    if (len >= 4U && rd_le32(buf) == 0x04034B50U) ok = parse_zip(buf, len);
    else if (ends_ci(name, ".zip")) ok = parse_zip(buf, len);
    else if (len >= 3U && buf[0] == 0x1FU && buf[1] == 0x8BU) ok = parse_gz(buf, len, name);
    else if (len >= 7U && memcmp(buf, "Rar!", 4) == 0) ok = parse_rar(buf, len);
    else if (ends_ci(name, ".tar") || tar_is_valid(buf, len)) ok = parse_tar(buf, len);

    if (!ok) {
        free_arch();
        set_status("Formato nao suportado ou arquivo corrompido.");
        return;
    }
    g_mode = MODE_ARCHIVE;
    if (g_arch_type == ARCH_ZIP) set_status("Arquivo ZIP aberto (Store + DEFLATE + CRC-32 prontos).");
    else if (g_arch_type == ARCH_TAR) set_status("Arquivo TAR (ustar) aberto.");
    else if (g_arch_type == ARCH_GZ) set_status("Arquivo GZIP (RFC 1952) aberto.");
    else if (g_arch_type == ARCH_RAR4) set_status("RAR v4: metadados reais. Store extrai; compr. e proprietario.");
    else set_status("RAR v5: metadados reais. Store extrai; compr. e proprietario.");
}

static void action_create_demo_zip(void) {
    static const char d1[] = "AetherRAR (WinRAR-Style) no Aether-x86 OS!\nArquivo ZIP real com CRC-32 IEEE 802.3.\nCompativel com WinRAR, 7-Zip e unzip.\n";
    static const char d2[] = "LEIAME - Compactador Nativo .AEX\nFormatos:\n- ZIP: Ler, Testar, Extrair (Store/DEFLATE) e Criar\n- TAR: Ler, Testar checksum e Extrair\n- GZ:  Descomprimir RFC 1952\n- RAR4/5: Inspecionar cabecalhos + extrair Store\n";
    zip_src_t items[2] = {
        { "BEMVINDO.TXT", (const uint8_t *)d1, (uint32_t)(sizeof(d1) - 1) },
        { "LEIAME.TXT",   (const uint8_t *)d2, (uint32_t)(sizeof(d2) - 1) },
    };
    if (create_zip_file("EXEMPLO.ZIP", items, 2)) {
        refresh_dir();
        open_archive_by_name("EXEMPLO.ZIP");
        set_status("EXEMPLO.ZIP criado e aberto! Teste 'Testar', 'Ver' ou 'Extrair p/'.");
    } else {
        set_status("Falha ao criar EXEMPLO.ZIP.");
    }
}

static void action_add_zip(void) {
    if (g_mode != MODE_DIR || g_sel < 0 || g_sel >= g_entry_count) {
        set_status("Volte a pasta e selecione um arquivo para compactar em .ZIP.");
        return;
    }
    const wr_entry_t *e = &g_entries[g_sel];
    if (e->is_dir) { set_status("Selecione um arquivo (nao pasta) para adicionar ao .ZIP."); return; }
    uint8_t *raw = NULL; uint32_t len = 0;
    if (!fs_read_file(e->name, &raw, &len)) {
        set_status("Falha ao ler arquivo selecionado.");
        return;
    }
    char zname[32];
    g_api->k_strncpy(zname, e->name, 26);
    zname[26] = '\0';
    int l = (int)g_api->k_strlen(zname);
    for (int i = l - 1; i >= 0; i--) { if (zname[i] == '.') { zname[i] = '\0'; break; } }
    g_api->k_strcat(zname, ".ZIP");
    zip_src_t it = { e->name, raw, len };
    bool ok = create_zip_file(zname, &it, 1);
    g_api->kfree(raw);
    if (ok) {
        refresh_dir();
        set_status("ZIP real criado com sucesso (com CRC-32)!");
    } else {
        set_status("Erro ao gravar arquivo .ZIP.");
    }
}

static void action_extract(void) {
    if (g_mode != MODE_ARCHIVE || g_entry_count == 0) {
        set_status("Abra um arquivo .ZIP/.TAR/.GZ primeiro.");
        return;
    }
    int extracted = 0, skipped = 0;
    for (int i = 0; i < g_entry_count; i++) {
        if (g_entries[i].is_dir) continue;
        uint8_t *dec = NULL; uint32_t dlen = 0; bool cok = false;
        if (extract_entry_mem(i, &dec, &dlen, &cok)) {
            if (fs_write_out(g_entries[i].name, dec, dlen)) {
                g_entries[i].ok_flag = cok;
                extracted++;
            } else skipped++;
            g_api->kfree(dec);
        } else {
            skipped++;
        }
    }
    char msg[96], n1[12], n2[12];
    fmt_u32((uint32_t)extracted, n1); fmt_u32((uint32_t)skipped, n2);
    g_api->k_strcpy(msg, "Extraidos: "); g_api->k_strcat(msg, n1);
    if (skipped > 0) {
        g_api->k_strcat(msg, " | Nao suportados (RAR compr.?): "); g_api->k_strcat(msg, n2);
    }
    g_api->k_strcat(msg, g_use_ramfs ? " [RAMFS]" : " [FAT32]");
    set_status(msg);
}

static void action_test(void) {
    if (g_mode != MODE_ARCHIVE || g_entry_count == 0) {
        set_status("Abra um arquivo compactado para testar integridade.");
        return;
    }
    int ok_n = 0, bad_n = 0, un_n = 0;
    for (int i = 0; i < g_entry_count; i++) {
        if (g_entries[i].is_dir) { g_entries[i].ok_flag = true; ok_n++; continue; }
        uint8_t *dec = NULL; uint32_t dlen = 0; bool cok = false;
        if (extract_entry_mem(i, &dec, &dlen, &cok)) {
            g_entries[i].ok_flag = cok;
            if (cok) ok_n++; else bad_n++;
            g_api->kfree(dec);
        } else {
            un_n++;
        }
    }
    char msg[96], a[12], b[12], c[12];
    fmt_u32((uint32_t)ok_n, a); fmt_u32((uint32_t)bad_n, b); fmt_u32((uint32_t)un_n, c);
    g_api->k_strcpy(msg, "Teste: "); g_api->k_strcat(msg, a); g_api->k_strcat(msg, " OK | ");
    g_api->k_strcat(msg, b); g_api->k_strcat(msg, " erro CRC | ");
    g_api->k_strcat(msg, c); g_api->k_strcat(msg, " prop.");
    set_status(msg);
}

static void action_view(void) {
    if (g_mode != MODE_ARCHIVE || g_sel < 0 || g_sel >= g_entry_count) {
        set_status("Abra um arquivo compactado e selecione um item para ver.");
        return;
    }
    uint8_t *dec = NULL; uint32_t dlen = 0; bool cok = false;
    g_info_open = true;
    g_info_count = 0;
    g_api->k_strncpy(g_info_title, g_entries[g_sel].name, 47);
    g_info_title[47] = '\0';

    if (!extract_entry_mem(g_sel, &dec, &dlen, &cok)) {
        g_api->k_strcpy(g_info_lines[0], "Nao foi possivel descomprimir este item.");
        if (g_arch_type == ARCH_RAR4 || g_arch_type == ARCH_RAR5) {
            g_api->k_strcpy(g_info_lines[1], "Compressao RAR4/RAR5 e proprietaria da RARLAB.");
            g_api->k_strcpy(g_info_lines[2], "Somente itens Store (sem compressao) sao extraidos.");
            g_info_count = 3;
        } else {
            g_api->k_strcpy(g_info_lines[1], "Use ZIP (Store/DEFLATE), TAR ou GZ.");
            g_info_count = 2;
        }
        return;
    }
    int line = 0, col = 0;
    for (uint32_t i = 0; i < dlen && line < 10; i++) {
        uint8_t ch = dec[i];
        if (ch == '\r') continue;
        if (ch == '\n') { g_info_lines[line][col] = '\0'; line++; col = 0; continue; }
        if (col < 58) g_info_lines[line][col++] = g_api->k_isprint((char)ch) ? (char)ch : '.';
    }
    if (line < 10 && col > 0) { g_info_lines[line][col] = '\0'; line++; }
    g_info_count = line > 0 ? line : 1;
    if (line == 0) g_api->k_strcpy(g_info_lines[0], "(Arquivo vazio)");
    g_api->kfree(dec);
    set_status(cok ? "Conteudo exibido (CRC-32 OK)." : "Aviso: CRC-32 divergiu!");
}

static void action_up(void) {
    if (g_info_open) { g_info_open = false; return; }
    if (g_mode == MODE_ARCHIVE) { refresh_dir(); return; }
    if (!g_use_ramfs && g_api->fat32_is_mounted()) {
        g_api->fat32_chdir("..");
        refresh_dir();
    } else {
        set_status("Ja esta na raiz.");
    }
}

static void activate_entry(int idx) {
    if (idx < 0 || idx >= g_entry_count) return;
    if (g_mode == MODE_ARCHIVE) { action_view(); return; }
    const wr_entry_t *e = &g_entries[idx];
    if (e->is_dir) {
        g_api->fat32_chdir(e->name);
        refresh_dir();
    } else if (ends_ci(e->name, ".zip") || ends_ci(e->name, ".tar") ||
               ends_ci(e->name, ".gz")  || ends_ci(e->name, ".rar")) {
        open_archive_by_name(e->name);
    } else {
        set_status("Clique 'Adicionar' para compactar este arquivo em .ZIP.");
    }
}

/* ---------------- WinRAR Classic Book-Stack Icon ---------------- */
static void draw_book_icon(int x, int y) {
    /* Purple, Blue, Green stacked books bound with a gold belt */
    g_api->gfx_fill_rounded_rect(x, y,     22, 6, 1, RGB(147, 51, 234));
    g_api->gfx_fill_rounded_rect(x, y + 7, 22, 6, 1, RGB(37, 99, 235));
    g_api->gfx_fill_rounded_rect(x, y + 14,22, 6, 1, RGB(22, 163, 74));
    g_api->gfx_fill_rect(x + 8, y, 6, 20, RGB(234, 179, 8));
    g_api->gfx_fill_rect(x + 10, y + 7, 2, 6, RGB(120, 53, 15));
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_rect(x, y, w, h, RGB(148, 163, 184));
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}

/* ---------------- Render ---------------- */
static void wr_draw(int cx, int cy, int cw, int ch) {
    if (!g_init) { g_init = true; g_use_ramfs = !g_api->fat32_is_mounted(); refresh_dir(); }
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(241, 245, 249));

    /* Classic Menu Strip */
    g_api->gfx_fill_rect(cx, cy, cw, 20, RGB(226, 232, 240));
    g_api->gfx_draw_text(cx + 8, cy + 3, "Arquivo   Comandos   Ferramentas   Opcoes   Ajuda", RGB(30, 41, 59));

    /* Toolbar */
    int tb = cy + 20;
    g_api->gfx_fill_rect(cx, tb, cw, 44, RGB(248, 250, 252));
    g_api->gfx_fill_rect(cx, tb + 43, cw, 1, RGB(203, 213, 225));
    draw_book_icon(cx + 8, tb + 12);

    draw_btn(cx + 38,  tb + 8, 76, 28, "Adicionar", RGB(219, 234, 254), RGB(30, 58, 138));
    draw_btn(cx + 118, tb + 8, 84, 28, "Extrair p/",RGB(220, 252, 231), RGB(21, 128, 61));
    draw_btn(cx + 206, tb + 8, 62, 28, "Testar",    RGB(254, 249, 195), RGB(133, 77, 14));
    draw_btn(cx + 272, tb + 8, 48, 28, "Ver",       RGB(241, 245, 249), RGB(15, 23, 42));
    draw_btn(cx + 324, tb + 8, 56, 28, "Subir",     RGB(241, 245, 249), RGB(15, 23, 42));
    draw_btn(cx + 384, tb + 8, 84, 28, "Criar Demo",RGB(243, 232, 255), RGB(107, 33, 168));
    draw_btn(cx + 472, tb + 8, 60, 28, g_use_ramfs ? "FAT32" : "RAMFS", RGB(226, 232, 240), RGB(51, 65, 85));

    /* Path bar */
    int pb = tb + 48;
    g_api->gfx_fill_rect(cx + 6, pb, cw - 12, 22, RGB(255, 255, 255));
    g_api->gfx_rect(cx + 6, pb, cw - 12, 22, RGB(148, 163, 184));
    char path[96];
    g_api->k_strcpy(path, g_use_ramfs ? "RAMFS:/" : "FAT32:");
    if (!g_use_ramfs && g_api->fat32_is_mounted()) g_api->k_strcat(path, g_api->fat32_getcwd());
    if (g_mode == MODE_ARCHIVE) {
        g_api->k_strcat(path, " > ");
        g_api->k_strcat(path, g_arch_name);
    }
    g_api->gfx_draw_text(cx + 12, pb + 4, path, RGB(15, 23, 42));

    /* Table */
    int ty = pb + 28;
    int th = ch - (ty - cy) - 26;
    g_api->gfx_fill_rect(cx + 6, ty, cw - 12, th, RGB(255, 255, 255));
    g_api->gfx_rect(cx + 6, ty, cw - 12, th, RGB(148, 163, 184));
    g_api->gfx_fill_rect(cx + 7, ty + 1, cw - 14, 22, RGB(226, 232, 240));
    g_api->gfx_draw_text_bold(cx + 14,  ty + 4, "Nome",    RGB(30, 41, 59));
    g_api->gfx_draw_text_bold(cx + 258, ty + 4, "Tamanho", RGB(30, 41, 59));
    g_api->gfx_draw_text_bold(cx + 332, ty + 4, "Compr.",  RGB(30, 41, 59));
    g_api->gfx_draw_text_bold(cx + 402, ty + 4, "Tipo",    RGB(30, 41, 59));
    g_api->gfx_draw_text_bold(cx + 458, ty + 4, "CRC",     RGB(30, 41, 59));

    int row_h = 20;
    int vis = (th - 26) / row_h;
    if (g_sel < g_scroll) g_scroll = g_sel;
    if (g_sel >= g_scroll + vis && vis > 0) g_scroll = g_sel - vis + 1;

    for (int i = 0; i < vis; i++) {
        int idx = g_scroll + i;
        if (idx >= g_entry_count) break;
        const wr_entry_t *e = &g_entries[idx];
        int ry = ty + 24 + i * row_h;
        bool is_sel = (idx == g_sel);
        if (is_sel) g_api->gfx_fill_rect(cx + 7, ry, cw - 14, row_h, RGB(59, 130, 246));
        uint32_t fg = is_sel ? RGB(255, 255, 255) : RGB(15, 23, 42);

        /* Small colored badge */
        uint32_t bc = e->is_dir ? RGB(245, 158, 11)
            : (ends_ci(e->name, ".zip") || ends_ci(e->name, ".tar") ||
               ends_ci(e->name, ".gz")  || ends_ci(e->name, ".rar"))
              ? RGB(147, 51, 234) : RGB(100, 116, 139);
        g_api->gfx_fill_rect(cx + 12, ry + 5, 8, 10, bc);

        char nshow[30];
        g_api->k_strncpy(nshow, e->name, 28); nshow[28] = '\0';
        g_api->gfx_draw_text(cx + 25, ry + 2, nshow, fg);

        char sb[16], cb[16], tb2[12], hx[12];
        if (e->is_dir) {
            g_api->k_strcpy(sb, "<DIR>"); g_api->k_strcpy(cb, "-"); g_api->k_strcpy(tb2, "Pasta");
        } else {
            fmt_size_short(e->size, sb);
            fmt_size_short(e->comp_size, cb);
            if (g_mode == MODE_ARCHIVE) {
                if (g_arch_type == ARCH_ZIP) g_api->k_strcpy(tb2, e->method == 8 ? "DEFL" : "Store");
                else if (g_arch_type == ARCH_TAR) g_api->k_strcpy(tb2, "TAR");
                else if (g_arch_type == ARCH_GZ) g_api->k_strcpy(tb2, "GZ");
                else if (g_arch_type == ARCH_RAR4) g_api->k_strcpy(tb2, e->method == 0x30 ? "Store" : "RAR4");
                else g_api->k_strcpy(tb2, e->method == 0 ? "Store" : "RAR5");
            } else {
                g_api->k_strcpy(tb2, ends_ci(e->name, ".zip") ? "ZIP" :
                                     ends_ci(e->name, ".tar") ? "TAR" :
                                     ends_ci(e->name, ".gz")  ? "GZ"  :
                                     ends_ci(e->name, ".rar") ? "RAR" : "Arq");
            }
        }
        g_api->gfx_draw_text(cx + 258, ry + 2, sb, fg);
        g_api->gfx_draw_text(cx + 332, ry + 2, cb, fg);
        g_api->gfx_draw_text(cx + 402, ry + 2, tb2, fg);
        if (g_mode == MODE_ARCHIVE && !e->is_dir) {
            fmt_hex8(e->crc, hx);
            g_api->gfx_draw_text(cx + 458, ry + 2, hx, e->ok_flag ? (is_sel ? RGB(187,247,208) : RGB(21,128,61)) : fg);
        }
    }

    if (g_entry_count == 0) {
        g_api->gfx_draw_text(cx + 20, ty + 44, "(Pasta vazia - clique 'Criar Demo' para gerar EXEMPLO.ZIP)", RGB(100, 116, 139));
    }

    /* Preview modal */
    if (g_info_open) {
        int mw = cw - 48, mh = 220;
        int mx = cx + 24, my = cy + (ch - mh) / 2;
        g_api->gfx_fill_rounded_rect(mx, my, mw, mh, 4, RGB(15, 23, 42));
        g_api->gfx_rect(mx, my, mw, mh, RGB(56, 189, 248));
        g_api->gfx_draw_text_bold(mx + 12, my + 8, g_info_title, RGB(125, 211, 252));
        for (int i = 0; i < g_info_count && i < 10; i++) {
            g_api->gfx_draw_text(mx + 12, my + 30 + i * 16, g_info_lines[i], RGB(226, 232, 240));
        }
        draw_btn(mx + mw - 84, my + mh - 30, 72, 22, "Fechar", RGB(51, 65, 85), RGB(255, 255, 255));
    }

    /* Status bar */
    g_api->gfx_fill_rect(cx, cy + ch - 22, cw, 22, RGB(226, 232, 240));
    g_api->gfx_draw_text(cx + 8, cy + ch - 18, g_status, RGB(30, 41, 59));
}

/* ---------------- Input Handlers ---------------- */
static int wr_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    if (!ms->left_pressed) return 0;
    if (g_info_open) { g_info_open = false; return 1; }

    int tb = cy + 20;
    if (ms->y >= tb + 8 && ms->y < tb + 36) {
        if (ms->x >= cx + 38  && ms->x < cx + 114) { action_add_zip(); return 1; }
        if (ms->x >= cx + 118 && ms->x < cx + 202) { action_extract(); return 1; }
        if (ms->x >= cx + 206 && ms->x < cx + 268) { action_test(); return 1; }
        if (ms->x >= cx + 272 && ms->x < cx + 320) { action_view(); return 1; }
        if (ms->x >= cx + 324 && ms->x < cx + 380) { action_up(); return 1; }
        if (ms->x >= cx + 384 && ms->x < cx + 468) { action_create_demo_zip(); return 1; }
        if (ms->x >= cx + 472 && ms->x < cx + 532) {
            g_use_ramfs = !g_use_ramfs;
            if (!g_use_ramfs && !g_api->fat32_is_mounted()) {
                g_use_ramfs = true;
                set_status("FAT32 nao montado! Monte em Meu PC ou Terminal (mount 0).");
            } else {
                refresh_dir();
            }
            return 1;
        }
    }

    int ty = tb + 48 + 28;
    int th = ch - (ty - cy) - 26;
    if (ms->x >= cx + 6 && ms->x < cx + cw - 6 && ms->y >= ty + 24 && ms->y < ty + th) {
        int idx = g_scroll + (ms->y - (ty + 24)) / 20;
        if (idx >= 0 && idx < g_entry_count) {
            uint32_t now = g_api->timer_get_ms();
            g_sel = idx;
            if (g_last_click_idx == idx && (now - g_last_click_ms) < 550U) {
                activate_entry(idx);
                g_last_click_idx = -1;
            } else {
                g_last_click_idx = idx;
                g_last_click_ms = now;
            }
            return 1;
        }
    }
    return 0;
}

static int wr_key(int k) {
    if (g_info_open) {
        if (k == KEY_ESC || k == '\n' || k == ' ') { g_info_open = false; return 1; }
        return 0;
    }
    if (k == KEY_UP && g_sel > 0) { g_sel--; return 1; }
    if (k == KEY_DOWN && g_sel + 1 < g_entry_count) { g_sel++; return 1; }
    if (k == '\n') { activate_entry(g_sel); return 1; }
    if (k == '\b') { action_up(); return 1; }
    if (k == 'v' || k == 'V') { action_view(); return 1; }
    if (k == 't' || k == 'T') { action_test(); return 1; }
    if (k == 'e' || k == 'E') { action_extract(); return 1; }
    return 0;
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    switch (op) {
        case AEX_OP_INIT:
        case AEX_OP_OPEN:
            g_init = true;
            g_use_ramfs = !g_api->fat32_is_mounted();
            refresh_dir();
            return 1;
        case AEX_OP_DRAW:
            wr_draw(a, b, c, d);
            return 1;
        case AEX_OP_MOUSE:
            return wr_mouse(a, b, c, d, (const mouse_state_t *)ptr);
        case AEX_OP_KEY:
            return wr_key(a);
        case AEX_OP_TICK:
            return 0;
        default:
            return 0;
    }
}
