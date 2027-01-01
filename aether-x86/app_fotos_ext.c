/*
 * Aether-x86 OS v3.19 - Visualizador de Fotos & Camera Webcam UVC (FOTOS.AEX)
 * Real Decoders (BMP 24/32-bit, JPEG Baseline SOF0, PPM P3/P6, TGA) +
 * USB Video Class (UVC 1.0/1.1) Live Webcam Preview & Snapshot Capture (.BMP).
 * Pure Freestanding 32-bit Integer C (Zero floats, zero external libraries).
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

static const aex_api_t *g_api = NULL;

#define FB_W            312
#define FB_H            168
#define MAX_IMG_W       320
#define MAX_IMG_H       240
#define MAX_FILES       32
#define MAX_RAW_FILE    (512U * 1024U)
#define CAM_FRAME_CAP   (131072U)

typedef struct {
    char     name[40];
    char     path[64];
    bool     from_ramfs;
    uint32_t size;
} foto_entry_t;

static uint32_t    *g_fb       = NULL; /* FB_W * FB_H RGBA32 */
static uint8_t     *g_img_rgb  = NULL; /* MAX_IMG_W * MAX_IMG_H * 3 RGB24 */
static uint8_t     *g_cam_raw  = NULL; /* CAM_FRAME_CAP raw UVC frame */
static int          g_img_w    = 0;
static int          g_img_h    = 0;
static int          g_src_w    = 0;
static int          g_src_h    = 0;
static char         g_fmt_name[16] = "Nenhuma";

static foto_entry_t g_files[MAX_FILES];
static int          g_file_cnt = 0;
static int          g_file_sel = 0;

static int          g_zoom     = 0;    /* 0=Ajustar, 1=1x, 2=2x, 3=3x */
static int          g_rot      = 0;    /* 0,1,2,3 (x90 deg) */
static bool         g_mirror   = false;
static int          g_pan_x    = 0;
static int          g_pan_y    = 0;
static bool         g_dragging = false;
static int          g_drag_lx  = 0;
static int          g_drag_ly  = 0;

static bool         g_cam_mode = false;
static int          g_snap_seq = 1;
static char         g_status[80] = "Pronto! Selecione uma foto ou abra a Webcam UVC.";

/* ========================================================================== */
/* Freestanding Memory Helpers                                                */
/* ========================================================================== */
static void m_zero(void *p, size_t n) {
    uint8_t *d = (uint8_t *)p;
    for (size_t i = 0; i < n; i++) d[i] = 0;
}

static void m_copy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
}

static uint8_t clamp_u8(int32_t v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static uint32_t pack_rgba(uint8_t r, uint8_t g, uint8_t b) {
    return 0xFF000000U | (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16);
}

static uint16_t rd_le16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd_le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint16_t rd_be16(const uint8_t *p) {
    return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

static void ensure_buffers(void) {
    if (!g_fb)      g_fb      = (uint32_t *)g_api->kmalloc((size_t)(FB_W * FB_H) * 4U);
    if (!g_img_rgb) g_img_rgb = (uint8_t  *)g_api->kmalloc((size_t)(MAX_IMG_W * MAX_IMG_H) * 3U);
    if (!g_cam_raw) g_cam_raw = (uint8_t  *)g_api->kmalloc(CAM_FRAME_CAP);
}

static bool has_img_ext(const char *nm) {
    int l = (int)g_api->k_strlen(nm);
    if (l < 5) return false;
    const char *e4 = nm + l - 4;
    if (g_api->k_strcasecmp(e4, ".BMP") == 0) return true;
    if (g_api->k_strcasecmp(e4, ".JPG") == 0) return true;
    if (g_api->k_strcasecmp(e4, ".PPM") == 0) return true;
    if (g_api->k_strcasecmp(e4, ".TGA") == 0) return true;
    if (l >= 6 && g_api->k_strcasecmp(nm + l - 5, ".JPEG") == 0) return true;
    return false;
}

/* ========================================================================== */
/* Decoders: Windows BMP (24/32-bit), PPM (P6/P3), TGA (type 2 24/32-bit)     */
/* ========================================================================== */
static bool decode_bmp(const uint8_t *data, uint32_t len) {
    if (len < 54U || data[0] != 'B' || data[1] != 'M') return false;
    uint32_t px_off = rd_le32(data + 10);
    uint32_t dib_sz = rd_le32(data + 14);
    if (dib_sz < 40U || px_off >= len) return false;

    int32_t raw_w = (int32_t)rd_le32(data + 18);
    int32_t raw_h = (int32_t)rd_le32(data + 22);
    uint16_t bpp  = rd_le16(data + 28);
    uint32_t comp = rd_le32(data + 30);
    bool top_down = (raw_h < 0);
    int w = raw_w;
    int h = top_down ? -raw_h : raw_h;
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;
    if ((bpp != 24 && bpp != 32) || (comp != 0U && comp != 3U)) return false;

    uint32_t stride = (((uint32_t)w * (uint32_t)bpp + 31U) >> 5) << 2;
    if (px_off + stride * (uint32_t)h > len) return false;

    int dw = w, dh = h;
    if (dw > MAX_IMG_W) {
        dh = (dh * MAX_IMG_W) / dw;
        dw = MAX_IMG_W;
    }
    if (dh > MAX_IMG_H) {
        dw = (dw * MAX_IMG_H) / dh;
        dh = MAX_IMG_H;
    }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    int bpp_bytes = bpp / 8;
    for (int y = 0; y < dh; y++) {
        int sy = (y * h) / dh;
        int row_idx = top_down ? sy : (h - 1 - sy);
        const uint8_t *row = data + px_off + (uint32_t)row_idx * stride;
        uint8_t *out = g_img_rgb + (size_t)y * (size_t)dw * 3U;
        for (int x = 0; x < dw; x++) {
            int sx = (x * w) / dw;
            const uint8_t *px = row + sx * bpp_bytes;
            out[x * 3 + 0] = px[2]; /* R */
            out[x * 3 + 1] = px[1]; /* G */
            out[x * 3 + 2] = px[0]; /* B */
        }
    }
    g_src_w = w; g_src_h = h;
    g_img_w = dw; g_img_h = dh;
    g_api->k_strcpy(g_fmt_name, (bpp == 32) ? "BMP 32-bit" : "BMP 24-bit");
    return true;
}

static bool decode_tga(const uint8_t *data, uint32_t len) {
    if (len < 18U) return false;
    uint8_t id_len  = data[0];
    uint8_t cmap_t  = data[1];
    uint8_t img_t   = data[2];
    int w           = (int)rd_le16(data + 12);
    int h           = (int)rd_le16(data + 14);
    uint8_t bpp     = data[16];
    uint8_t desc    = data[17];
    if (cmap_t != 0 || img_t != 2 || w <= 0 || h <= 0 || w > 4096 || h > 4096) return false;
    if (bpp != 24 && bpp != 32) return false;
    uint32_t off = 18U + (uint32_t)id_len;
    int bpp_bytes = bpp / 8;
    if (off + (uint32_t)w * (uint32_t)h * (uint32_t)bpp_bytes > len) return false;

    bool top_down = ((desc & 0x20U) != 0);
    int dw = w, dh = h;
    if (dw > MAX_IMG_W) { dh = (dh * MAX_IMG_W) / dw; dw = MAX_IMG_W; }
    if (dh > MAX_IMG_H) { dw = (dw * MAX_IMG_H) / dh; dh = MAX_IMG_H; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    for (int y = 0; y < dh; y++) {
        int sy = (y * h) / dh;
        int row_idx = top_down ? sy : (h - 1 - sy);
        const uint8_t *row = data + off + (uint32_t)row_idx * (uint32_t)w * (uint32_t)bpp_bytes;
        uint8_t *out = g_img_rgb + (size_t)y * (size_t)dw * 3U;
        for (int x = 0; x < dw; x++) {
            int sx = (x * w) / dw;
            const uint8_t *px = row + sx * bpp_bytes;
            out[x * 3 + 0] = px[2];
            out[x * 3 + 1] = px[1];
            out[x * 3 + 2] = px[0];
        }
    }
    g_src_w = w; g_src_h = h;
    g_img_w = dw; g_img_h = dh;
    g_api->k_strcpy(g_fmt_name, "TGA RGB");
    return true;
}

static int ppm_next_int(const uint8_t *d, uint32_t len, uint32_t *pos) {
    while (*pos < len) {
        char c = (char)d[*pos];
        if (c == '#') {
            while (*pos < len && d[*pos] != '\n') (*pos)++;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            (*pos)++;
        } else break;
    }
    if (*pos >= len || d[*pos] < '0' || d[*pos] > '9') return -1;
    int v = 0;
    while (*pos < len && d[*pos] >= '0' && d[*pos] <= '9') {
        v = v * 10 + (int)(d[*pos] - '0');
        (*pos)++;
    }
    return v;
}

static bool decode_ppm(const uint8_t *data, uint32_t len) {
    if (len < 12U || data[0] != 'P' || (data[1] != '6' && data[1] != '3')) return false;
    bool p6 = (data[1] == '6');
    uint32_t pos = 2;
    int w = ppm_next_int(data, len, &pos);
    int h = ppm_next_int(data, len, &pos);
    int mv = ppm_next_int(data, len, &pos);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || mv <= 0 || mv > 255) return false;
    if (pos >= len) return false;
    pos++; /* skip single whitespace byte before P6 binary stream */

    int dw = w, dh = h;
    if (dw > MAX_IMG_W) { dh = (dh * MAX_IMG_W) / dw; dw = MAX_IMG_W; }
    if (dh > MAX_IMG_H) { dw = (dw * MAX_IMG_H) / dh; dh = MAX_IMG_H; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    if (p6) {
        if (pos + (uint32_t)w * (uint32_t)h * 3U > len) return false;
        const uint8_t *pix = data + pos;
        for (int y = 0; y < dh; y++) {
            int sy = (y * h) / dh;
            const uint8_t *row = pix + (uint32_t)sy * (uint32_t)w * 3U;
            uint8_t *out = g_img_rgb + (size_t)y * (size_t)dw * 3U;
            for (int x = 0; x < dw; x++) {
                int sx = (x * w) / dw;
                out[x * 3 + 0] = row[sx * 3 + 0];
                out[x * 3 + 1] = row[sx * 3 + 1];
                out[x * 3 + 2] = row[sx * 3 + 2];
            }
        }
        g_api->k_strcpy(g_fmt_name, "PPM P6");
    } else {
        m_zero(g_img_rgb, (size_t)(dw * dh) * 3U);
        for (int sy = 0; sy < h; sy++) {
            int dy = (sy * dh) / h;
            for (int sx = 0; sx < w; sx++) {
                int r = ppm_next_int(data, len, &pos);
                int g = ppm_next_int(data, len, &pos);
                int b = ppm_next_int(data, len, &pos);
                if (r < 0 || g < 0 || b < 0) break;
                int dx = (sx * dw) / w;
                if (dx < dw && dy < dh) {
                    uint8_t *p = g_img_rgb + ((size_t)dy * (size_t)dw + (size_t)dx) * 3U;
                    p[0] = (uint8_t)r; p[1] = (uint8_t)g; p[2] = (uint8_t)b;
                }
            }
        }
        g_api->k_strcpy(g_fmt_name, "PPM P3");
    }
    g_src_w = w; g_src_h = h;
    g_img_w = dw; g_img_h = dh;
    return true;
}

/* ========================================================================== */
/* Freestanding Baseline JPEG (SOF0) Integer Decoder (+ MJPEG UVC Support!)   */
/* ========================================================================== */
typedef struct {
    int32_t  maxcode[17];
    int32_t  mincode[17];
    int32_t  valptr[17];
    uint8_t  vals[256];
    bool     valid;
} jpg_huff_t;

typedef struct {
    uint8_t id;
    uint8_t hs, vs;
    uint8_t qt;
    uint8_t td, ta;
    int32_t dc_pred;
} jpg_comp_t;

typedef struct {
    const uint8_t *src;
    uint32_t       len;
    uint32_t       pos;
    uint32_t       bitbuf;
    int            bitcnt;
    uint16_t       w, h;
    uint8_t        ncomp;
    jpg_comp_t     comp[3];
    uint8_t        qtab[4][64];
    bool           qvalid[4];
    jpg_huff_t     dc_ht[4];
    jpg_huff_t     ac_ht[4];
    uint16_t       rst_interval;
    uint8_t        max_hs, max_vs;
} jpg_ctx_t;

static const uint8_t g_zz[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

/* Standard MJPEG fallback Huffman tables (Annex K.3) when USB webcam omits DHT */
static const uint8_t g_std_dc_lum_bits[16] = { 0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0 };
static const uint8_t g_std_dc_lum_vals[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
static const uint8_t g_std_dc_chr_bits[16] = { 0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0 };
static const uint8_t g_std_dc_chr_vals[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
static const uint8_t g_std_ac_lum_bits[16] = { 0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125 };
static const uint8_t g_std_ac_lum_vals[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

static void jpg_build_huff(jpg_huff_t *h, const uint8_t *bits, const uint8_t *vals) {
    m_zero(h, sizeof(*h));
    int code = 0;
    int idx  = 0;
    for (int l = 1; l <= 16; l++) {
        int cnt = bits[l - 1];
        if (cnt == 0) {
            h->maxcode[l] = -1;
        } else {
            h->valptr[l]  = idx;
            h->mincode[l] = code;
            for (int k = 0; k < cnt && idx < 256; k++) {
                h->vals[idx] = vals[idx];
                idx++;
            }
            code += cnt;
            h->maxcode[l] = code - 1;
        }
        code <<= 1;
    }
    h->valid = true;
}

static uint8_t jpg_next_byte(jpg_ctx_t *j) {
    if (j->pos >= j->len) return 0;
    uint8_t b = j->src[j->pos++];
    if (b == 0xFFU && j->pos < j->len) {
        uint8_t nx = j->src[j->pos];
        if (nx == 0x00U) {
            j->pos++;
        } else if (nx >= 0xD0U && nx <= 0xD7U) {
            j->pos++;
            return jpg_next_byte(j);
        }
    }
    return b;
}

static int32_t jpg_get_bits(jpg_ctx_t *j, int n) {
    while (j->bitcnt < n) {
        j->bitbuf = (j->bitbuf << 8) | jpg_next_byte(j);
        j->bitcnt += 8;
    }
    j->bitcnt -= n;
    return (int32_t)((j->bitbuf >> j->bitcnt) & ((1U << n) - 1U));
}

static int jpg_huff_dec(jpg_ctx_t *j, const jpg_huff_t *h) {
    int32_t code = 0;
    for (int l = 1; l <= 16; l++) {
        code = (code << 1) | jpg_get_bits(j, 1);
        if (h->maxcode[l] >= 0 && code <= h->maxcode[l]) {
            int idx = h->valptr[l] + (code - h->mincode[l]);
            return (idx >= 0 && idx < 256) ? h->vals[idx] : 0;
        }
    }
    return 0;
}

static int32_t jpg_extend(int32_t v, int t) {
    if (t <= 0) return 0;
    int32_t vt = 1 << (t - 1);
    if (v < vt) return v - ((1 << t) - 1);
    return v;
}

/* Fixed-point scaled 1D AAN / LLM integer IDCT (12-bit precision) */
static void jpg_idct_8x8(const int32_t *in, uint8_t *out_8x8) {
    int32_t tmp[64];
    /* 1D Row IDCT */
    for (int y = 0; y < 8; y++) {
        const int32_t *r = in + y * 8;
        int32_t *o = tmp + y * 8;
        if ((r[1]|r[2]|r[3]|r[4]|r[5]|r[6]|r[7]) == 0) {
            int32_t dc = r[0] << 2;
            for (int x = 0; x < 8; x++) o[x] = dc;
            continue;
        }
        int32_t s0 = r[0] * 512, s1 = r[4] * 512;
        int32_t t0 = s0 + s1 + 128, t1 = s0 - s1 + 128;
        int32_t p2 = r[2] * 392 + r[6] * 196;  /* cos(pi/4)*... approx scaled */
        int32_t p3 = r[2] * 946 - r[6] * 392;  /* Wait: use exact integer cosine matrix! */
        (void)p2; (void)p3;
        static const int16_t C[8][8] = {
            { 181,  181,  181,  181,  181,  181,  181,  181 },
            { 251,  213,  142,   50,  -50, -142, -213, -251 },
            { 237,   98,  -98, -237, -237,  -98,   98,  237 },
            { 213,  -50, -251, -142,  142,  251,   50, -213 },
            { 181, -181, -181,  181,  181, -181, -181,  181 },
            { 142, -251,   50,  213, -213,  -50,  251, -142 },
            {  98, -237,  237,  -98,  -98,  237, -237,   98 },
            {  50, -142,  213, -251,  251, -213,  142,  -50 }
        };
        for (int x = 0; x < 8; x++) {
            int32_t sum = 0;
            for (int k = 0; k < 8; k++) sum += r[k] * C[k][x];
            o[x] = sum >> 6;
        }
        (void)t0; (void)t1;
    }
    /* 1D Column IDCT */
    static const int16_t C2[8][8] = {
        { 181,  181,  181,  181,  181,  181,  181,  181 },
        { 251,  213,  142,   50,  -50, -142, -213, -251 },
        { 237,   98,  -98, -237, -237,  -98,   98,  237 },
        { 213,  -50, -251, -142,  142,  251,   50, -213 },
        { 181, -181, -181,  181,  181, -181, -181,  181 },
        { 142, -251,   50,  213, -213,  -50,  251, -142 },
        {  98, -237,  237,  -98,  -98,  237, -237,   98 },
        {  50, -142,  213, -251,  251, -213,  142,  -50 }
    };
    for (int x = 0; x < 8; x++) {
        for (int y = 0; y < 8; y++) {
            int32_t sum = 0;
            for (int k = 0; k < 8; k++) sum += tmp[k * 8 + x] * C2[k][y];
            int32_t px = ((sum + (1 << 10)) >> 11) + 128;
            out_8x8[y * 8 + x] = clamp_u8(px);
        }
    }
}

static bool jpg_decode_block(jpg_ctx_t *j, jpg_comp_t *c, uint8_t *out_8x8) {
    int32_t blk[64];
    m_zero(blk, sizeof(blk));
    const jpg_huff_t *dc = &j->dc_ht[c->td & 3U];
    const jpg_huff_t *ac = &j->ac_ht[c->ta & 3U];
    const uint8_t    *qt = j->qtab[c->qt & 3U];

    int t = jpg_huff_dec(j, dc);
    int32_t diff = jpg_extend(jpg_get_bits(j, t & 0x0FU), t & 0x0FU);
    c->dc_pred += diff;
    blk[0] = c->dc_pred * (int32_t)qt[0];

    int k = 1;
    while (k < 64) {
        int rs = jpg_huff_dec(j, ac);
        if (rs == 0) break;
        int r = (rs >> 4) & 0x0FU;
        int s = rs & 0x0FU;
        if (s == 0) {
            if (r == 15) k += 16;
            else break;
        } else {
            k += r;
            if (k >= 64) break;
            int32_t v = jpg_extend(jpg_get_bits(j, s), s);
            blk[g_zz[k]] = v * (int32_t)qt[k];
            k++;
        }
    }
    jpg_idct_8x8(blk, out_8x8);
    return true;
}

static bool decode_jpeg(const uint8_t *data, uint32_t len, const char *label) {
    if (len < 16U || data[0] != 0xFFU || data[1] != 0xD8U) return false;
    jpg_ctx_t *j = (jpg_ctx_t *)g_api->kmalloc(sizeof(jpg_ctx_t));
    if (!j) return false;
    m_zero(j, sizeof(*j));
    j->src = data;
    j->len = len;
    j->pos = 2;

    bool found_sof0 = false;
    bool found_sos  = false;
    while (j->pos + 4 <= len) {
        if (j->src[j->pos] != 0xFFU) { j->pos++; continue; }
        while (j->pos < len && j->src[j->pos] == 0xFFU) j->pos++;
        if (j->pos >= len) break;
        uint8_t m = j->src[j->pos++];
        if (m == 0xD9U || m == 0x00U) break;
        if (m == 0xD8U || (m >= 0xD0U && m <= 0xD7U)) continue;
        if (j->pos + 2 > len) break;
        uint16_t seglen = rd_be16(j->src + j->pos);
        if (seglen < 2U || j->pos + seglen > len) break;
        const uint8_t *seg = j->src + j->pos + 2U;
        uint16_t paylen = seglen - 2U;

        if (m == 0xDBU) { /* DQT */
            uint16_t p = 0;
            while (p < paylen) {
                uint8_t pq_tq = seg[p++];
                uint8_t pq = (pq_tq >> 4) & 0x0FU;
                uint8_t tq = pq_tq & 0x0FU;
                if (tq < 4 && pq == 0 && p + 64 <= paylen) {
                    m_copy(j->qtab[tq], seg + p, 64);
                    j->qvalid[tq] = true;
                    p += 64;
                } else break;
            }
        } else if (m == 0xC4U) { /* DHT */
            uint16_t p = 0;
            while (p + 17 <= paylen) {
                uint8_t tc_th = seg[p++];
                uint8_t tc = (tc_th >> 4) & 1U;
                uint8_t th = tc_th & 3U;
                const uint8_t *bits = seg + p;
                p += 16;
                int sum = 0;
                for (int i = 0; i < 16; i++) sum += bits[i];
                if (p + sum > paylen) break;
                jpg_build_huff(tc ? &j->ac_ht[th] : &j->dc_ht[th], bits, seg + p);
                p += (uint16_t)sum;
            }
        } else if (m == 0xDDU && paylen >= 2) { /* DRI */
            j->rst_interval = rd_be16(seg);
        } else if (m == 0xC0U && paylen >= 9) { /* SOF0 Baseline */
            j->h     = rd_be16(seg + 1);
            j->w     = rd_be16(seg + 3);
            j->ncomp = seg[5];
            if (j->ncomp != 1 && j->ncomp != 3) { g_api->kfree(j); return false; }
            for (int c = 0; c < j->ncomp && 6 + c * 3 + 3 <= paylen; c++) {
                j->comp[c].id = seg[6 + c * 3];
                j->comp[c].hs = (seg[6 + c * 3 + 1] >> 4) & 0x0FU;
                j->comp[c].vs = seg[6 + c * 3 + 1] & 0x0FU;
                j->comp[c].qt = seg[6 + c * 3 + 2] & 0x03U;
                if (j->comp[c].hs > j->max_hs) j->max_hs = j->comp[c].hs;
                if (j->comp[c].vs > j->max_vs) j->max_vs = j->comp[c].vs;
            }
            found_sof0 = true;
        } else if (m == 0xDAU && paylen >= 3) { /* SOS */
            uint8_t ns = seg[0];
            for (int s = 0; s < ns && 1 + s * 2 + 2 <= paylen; s++) {
                uint8_t cid = seg[1 + s * 2];
                uint8_t td_ta = seg[1 + s * 2 + 1];
                for (int c = 0; c < j->ncomp; c++) {
                    if (j->comp[c].id == cid) {
                        j->comp[c].td = (td_ta >> 4) & 0x03U;
                        j->comp[c].ta = td_ta & 0x03U;
                    }
                }
            }
            j->pos += seglen;
            found_sos = true;
            break;
        }
        j->pos += seglen;
    }

    if (!found_sof0 || !found_sos || j->w == 0 || j->h == 0 || j->w > 4096 || j->h > 4096 ||
        j->max_hs == 0 || j->max_vs == 0 || j->max_hs > 2 || j->max_vs > 2) {
        g_api->kfree(j);
        return false;
    }

    if (!j->dc_ht[0].valid) jpg_build_huff(&j->dc_ht[0], g_std_dc_lum_bits, g_std_dc_lum_vals);
    if (!j->dc_ht[1].valid) jpg_build_huff(&j->dc_ht[1], g_std_dc_chr_bits, g_std_dc_chr_vals);
    if (!j->ac_ht[0].valid) jpg_build_huff(&j->ac_ht[0], g_std_ac_lum_bits, g_std_ac_lum_vals);
    if (!j->ac_ht[1].valid) jpg_build_huff(&j->ac_ht[1], g_std_ac_lum_bits, g_std_ac_lum_vals);

    int dw = (int)j->w, dh = (int)j->h;
    if (dw > MAX_IMG_W) { dh = (dh * MAX_IMG_W) / dw; dw = MAX_IMG_W; }
    if (dh > MAX_IMG_H) { dw = (dw * MAX_IMG_H) / dh; dh = MAX_IMG_H; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    int mcu_w = (int)j->max_hs * 8;
    int mcu_h = (int)j->max_vs * 8;
    int mcu_cols = ((int)j->w + mcu_w - 1) / mcu_w;
    int mcu_rows = ((int)j->h + mcu_h - 1) / mcu_h;

    uint8_t yblk[4][64], cbblk[64], crblk[64];
    m_zero(g_img_rgb, (size_t)(dw * dh) * 3U);

    int mcu_cnt = 0;
    for (int mr = 0; mr < mcu_rows; mr++) {
        for (int mc = 0; mc < mcu_cols; mc++) {
            if (j->rst_interval > 0 && mcu_cnt > 0 && (mcu_cnt % (int)j->rst_interval) == 0) {
                j->comp[0].dc_pred = 0; j->comp[1].dc_pred = 0; j->comp[2].dc_pred = 0;
                j->bitcnt = 0; j->bitbuf = 0;
            }
            int ny = (int)j->comp[0].hs * (int)j->comp[0].vs;
            if (ny > 4) ny = 4;
            for (int b = 0; b < ny; b++) jpg_decode_block(j, &j->comp[0], yblk[b]);
            if (j->ncomp == 3) {
                jpg_decode_block(j, &j->comp[1], cbblk);
                jpg_decode_block(j, &j->comp[2], crblk);
            }

            for (int py = 0; py < mcu_h; py++) {
                int sy = mr * mcu_h + py;
                if (sy >= (int)j->h) continue;
                int dy = (sy * dh) / (int)j->h;
                int cby = (py * (int)j->comp[1].vs) / (int)j->max_vs;
                if (j->comp[1].vs == 1 && j->max_vs == 2) cby = py >> 1;
                for (int px = 0; px < mcu_w; px++) {
                    int sx = mc * mcu_w + px;
                    if (sx >= (int)j->w) continue;
                    int dx = (sx * dw) / (int)j->w;
                    int by = (py >> 3) * (int)j->comp[0].hs + (px >> 3);
                    if (by >= ny) by = 0;
                    int Y = (int)yblk[by][(py & 7) * 8 + (px & 7)];
                    uint8_t r, g, b;
                    if (j->ncomp == 1) {
                        r = g = b = (uint8_t)Y;
                    } else {
                        int cbx = (j->comp[1].hs == 1 && j->max_hs == 2) ? (px >> 1) : (px & 7);
                        int Cb = (int)cbblk[(cby & 7) * 8 + (cbx & 7)] - 128;
                        int Cr = (int)crblk[(cby & 7) * 8 + (cbx & 7)] - 128;
                        r = clamp_u8(Y + ((359 * Cr) >> 8));
                        g = clamp_u8(Y - ((88 * Cb + 183 * Cr) >> 8));
                        b = clamp_u8(Y + ((454 * Cb) >> 8));
                    }
                    uint8_t *dst = g_img_rgb + ((size_t)dy * (size_t)dw + (size_t)dx) * 3U;
                    dst[0] = r; dst[1] = g; dst[2] = b;
                }
            }
            mcu_cnt++;
        }
    }

    g_src_w = (int)j->w; g_src_h = (int)j->h;
    g_img_w = dw; g_img_h = dh;
    g_api->k_strcpy(g_fmt_name, label ? label : "JPEG Baseline");
    g_api->kfree(j);
    return true;
}

static bool decode_yuyv(const uint8_t *data, uint32_t len, int w, int h) {
    if (w <= 0 || h <= 0 || len < (uint32_t)(w * 2)) return false;
    int dw = w, dh = h;
    if (dw > MAX_IMG_W) { dh = (dh * MAX_IMG_W) / dw; dw = MAX_IMG_W; }
    if (dh > MAX_IMG_H) { dw = (dw * MAX_IMG_H) / dh; dh = MAX_IMG_H; }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;

    uint32_t max_rows = len / (uint32_t)(w * 2);
    if ((int)max_rows < h) h = (int)max_rows;
    if (h < 1) return false;

    for (int y = 0; y < dh; y++) {
        int sy = (y * h) / dh;
        const uint8_t *row = data + (uint32_t)sy * (uint32_t)w * 2U;
        uint8_t *out = g_img_rgb + (size_t)y * (size_t)dw * 3U;
        for (int x = 0; x < dw; x++) {
            int sx = (x * w) / dw;
            int pair = (sx & ~1) * 2;
            int Y = (int)row[(sx & 1) ? (pair + 2) : pair] - 16;
            int U = (int)row[pair + 1] - 128;
            int V = (int)row[pair + 3] - 128;
            if (Y < 0) Y = 0;
            out[x * 3 + 0] = clamp_u8((298 * Y + 409 * V + 128) >> 8);
            out[x * 3 + 1] = clamp_u8((298 * Y - 100 * U - 208 * V + 128) >> 8);
            out[x * 3 + 2] = clamp_u8((298 * Y + 516 * U + 128) >> 8);
        }
    }
    g_src_w = w; g_src_h = h;
    g_img_w = dw; g_img_h = dh;
    g_api->k_strcpy(g_fmt_name, "UVC YUYV");
    return true;
}

/* ========================================================================== */
/* File Discovery & BMP Snapshot Export                                       */
/* ========================================================================== */
static void add_file_entry(const char *name, const char *path, bool from_ramfs, uint32_t size) {
    if (g_file_cnt >= MAX_FILES) return;
    for (int i = 0; i < g_file_cnt; i++) {
        if (g_api->k_strcasecmp(g_files[i].path, path) == 0) return;
    }
    foto_entry_t *e = &g_files[g_file_cnt++];
    g_api->k_strncpy(e->name, name, sizeof(e->name));
    g_api->k_strncpy(e->path, path, sizeof(e->path));
    e->from_ramfs = from_ramfs;
    e->size = size;
}

static void scan_dir_fat32(const char *dir) {
    fat32_entry_t ents[32];
    int n = g_api->fat32_list(dir, ents, 32);
    for (int i = 0; i < n; i++) {
        if (ents[i].is_dir) continue;
        if (!has_img_ext(ents[i].name)) continue;
        char full[64];
        g_api->k_strcpy(full, dir);
        if (full[g_api->k_strlen(full) - 1] != '/') g_api->k_strcat(full, "/");
        g_api->k_strcat(full, ents[i].name);
        add_file_entry(ents[i].name, full, false, ents[i].size);
    }
}

static void refresh_gallery(void) {
    g_file_cnt = 0;
    if (g_api->fat32_is_mounted()) {
        scan_dir_fat32("/FOTOS");
        scan_dir_fat32("/");
        scan_dir_fat32("/DOWNLOAD");
    }
    for (int i = 0; i < 32; i++) {
        const ramfs_file_t *rf = g_api->ramfs_get(i);
        if (!rf || !rf->used) continue;
        if (!has_img_ext(rf->name)) continue;
        add_file_entry(rf->name, rf->name, true, rf->size);
    }
    if (g_file_sel >= g_file_cnt) g_file_sel = 0;
}

static bool load_selected_file(void) {
    if (g_file_cnt <= 0 || g_file_sel < 0 || g_file_sel >= g_file_cnt) return false;
    ensure_buffers();
    if (!g_img_rgb) return false;

    const foto_entry_t *e = &g_files[g_file_sel];
    const uint8_t *raw = NULL;
    uint8_t *heap_buf  = NULL;
    uint32_t len = 0;

    if (e->from_ramfs) {
        int ridx = g_api->ramfs_find(e->path);
        const ramfs_file_t *rf = (ridx >= 0) ? g_api->ramfs_get(ridx) : NULL;
        if (!rf) return false;
        raw = rf->data;
        len = rf->size;
    } else {
        uint32_t cap = (e->size > 0 && e->size < MAX_RAW_FILE) ? (e->size + 64U) : MAX_RAW_FILE;
        heap_buf = (uint8_t *)g_api->kmalloc(cap);
        if (!heap_buf) {
            g_api->k_strcpy(g_status, "Sem RAM livre para abrir imagem.");
            return false;
        }
        if (!g_api->fat32_read_file(e->path, heap_buf, cap, &len)) {
            g_api->kfree(heap_buf);
            g_api->k_strcpy(g_status, "Falha ao ler imagem do disco FAT32.");
            return false;
        }
        raw = heap_buf;
    }

    bool ok = false;
    if (len >= 54U && raw[0] == 'B' && raw[1] == 'M') ok = decode_bmp(raw, len);
    else if (len >= 4U && raw[0] == 0xFFU && raw[1] == 0xD8U) ok = decode_jpeg(raw, len, "JPEG");
    else if (len >= 12U && raw[0] == 'P' && (raw[1] == '6' || raw[1] == '3')) ok = decode_ppm(raw, len);
    else ok = decode_tga(raw, len);

    if (heap_buf) g_api->kfree(heap_buf);
    g_zoom = 0; g_rot = 0; g_mirror = false; g_pan_x = 0; g_pan_y = 0;
    if (ok) {
        char wb[12], hb[12];
        g_api->k_itoa(g_src_w, wb); g_api->k_itoa(g_src_h, hb);
        g_api->k_strcpy(g_status, e->name);
        g_api->k_strcat(g_status, " ("); g_api->k_strcat(g_status, wb);
        g_api->k_strcat(g_status, "x"); g_api->k_strcat(g_status, hb);
        g_api->k_strcat(g_status, " "); g_api->k_strcat(g_status, g_fmt_name);
        g_api->k_strcat(g_status, ")");
    } else {
        g_api->k_strcpy(g_status, "Formato nao suportado (use BMP 24/32, JPG, PPM ou TGA).");
    }
    return ok;
}

static void save_current_bmp(void) {
    if (!g_img_rgb || g_img_w <= 0 || g_img_h <= 0) {
        g_api->k_strcpy(g_status, "Nenhuma imagem ou frame de camera ativo para salvar.");
        return;
    }
    uint32_t stride = (((uint32_t)g_img_w * 3U + 3U) & ~3U);
    uint32_t px_sz  = stride * (uint32_t)g_img_h;
    uint32_t tot    = 54U + px_sz;
    uint8_t *bmp    = (uint8_t *)g_api->kmalloc(tot);
    if (!bmp) {
        g_api->k_strcpy(g_status, "Sem RAM livre para exportar arquivo .BMP.");
        return;
    }
    m_zero(bmp, tot);
    bmp[0] = 'B'; bmp[1] = 'M';
    bmp[2] = (uint8_t)(tot & 0xFFU); bmp[3] = (uint8_t)((tot >> 8) & 0xFFU);
    bmp[4] = (uint8_t)((tot >> 16) & 0xFFU); bmp[5] = (uint8_t)((tot >> 24) & 0xFFU);
    bmp[10] = 54; bmp[14] = 40;
    bmp[18] = (uint8_t)(g_img_w & 0xFF); bmp[19] = (uint8_t)((g_img_w >> 8) & 0xFF);
    bmp[22] = (uint8_t)(g_img_h & 0xFF); bmp[23] = (uint8_t)((g_img_h >> 8) & 0xFF);
    bmp[26] = 1; bmp[28] = 24;
    bmp[34] = (uint8_t)(px_sz & 0xFFU); bmp[35] = (uint8_t)((px_sz >> 8) & 0xFFU);
    bmp[36] = (uint8_t)((px_sz >> 16) & 0xFFU); bmp[37] = (uint8_t)((px_sz >> 24) & 0xFFU);

    for (int y = 0; y < g_img_h; y++) {
        const uint8_t *src = g_img_rgb + (size_t)(g_img_h - 1 - y) * (size_t)g_img_w * 3U;
        uint8_t *dst = bmp + 54U + (uint32_t)y * stride;
        for (int x = 0; x < g_img_w; x++) {
            dst[x * 3 + 0] = src[x * 3 + 2];
            dst[x * 3 + 1] = src[x * 3 + 1];
            dst[x * 3 + 2] = src[x * 3 + 0];
        }
    }

    char fname[32], nbuf[8];
    g_api->k_itoa(g_snap_seq++, nbuf);
    g_api->k_strcpy(fname, g_cam_mode ? "CAM_" : "FOTO_");
    g_api->k_strcat(fname, nbuf);
    g_api->k_strcat(fname, ".BMP");

    bool saved = false;
    if (g_api->fat32_is_mounted()) {
        g_api->fat32_mkdir("/FOTOS");
        char fpath[48];
        g_api->k_strcpy(fpath, "/FOTOS/");
        g_api->k_strcat(fpath, fname);
        saved = g_api->fat32_write_file(fpath, bmp, tot);
    }
    if (!saved) {
        saved = g_api->ramfs_write(fname, bmp, tot, false);
    }
    g_api->kfree(bmp);
    if (saved) {
        refresh_gallery();
        g_api->k_strcpy(g_status, "Foto salva em ");
        g_api->k_strcat(g_status, g_api->fat32_is_mounted() ? "/FOTOS/" : "RAMFS ");
        g_api->k_strcat(g_status, fname);
    } else {
        g_api->k_strcpy(g_status, "Falha ao gravar foto .BMP.");
    }
}

static void generate_demo_bmp(void) {
    ensure_buffers();
    if (!g_img_rgb) return;
    int w = 240, h = 144;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint8_t r = (uint8_t)(28 + (x * 160) / w);
            uint8_t g = (uint8_t)(80 + (y * 130) / h);
            uint8_t b = (uint8_t)(220 - (x * 100) / w);
            int dx = x - 120, dy = y - 72;
            if (dx * dx + dy * dy < 36 * 36) {
                r = 250; g = 204; b = 21;
            }
            if (y > 106) {
                int wave = (x % 32) < 16 ? 12 : 0;
                r = 16; g = (uint8_t)(95 + wave); b = 52;
            }
            uint8_t *p = g_img_rgb + (size_t)(y * w + x) * 3U;
            p[0] = r; p[1] = g; p[2] = b;
        }
    }
    g_img_w = w; g_img_h = h;
    g_src_w = w; g_src_h = h;
    g_api->k_strcpy(g_fmt_name, "Demo BMP");
    g_cam_mode = false;
    save_current_bmp();
}

/* ========================================================================== */
/* Software Viewport Renderer (FB_W x FB_H -> gfx_blit_rgba32_2x)             */
/* ========================================================================== */
static void render_viewport_fb(void) {
    ensure_buffers();
    if (!g_fb) return;

    /* Subtle dark slate checkerboard backdrop */
    for (int y = 0; y < FB_H; y++) {
        for (int x = 0; x < FB_W; x++) {
            bool chk = (((x >> 3) ^ (y >> 3)) & 1) != 0;
            g_fb[y * FB_W + x] = chk ? pack_rgba(24, 32, 46) : pack_rgba(18, 25, 38);
        }
    }

    if (!g_img_rgb || g_img_w <= 0 || g_img_h <= 0) return;

    int rw = (g_rot & 1) ? g_img_h : g_img_w;
    int rh = (g_rot & 1) ? g_img_w : g_img_h;
    int draw_w = rw, draw_h = rh;

    if (g_zoom == 0) {
        draw_w = FB_W - 8;
        draw_h = (rh * draw_w) / rw;
        if (draw_h > FB_H - 8) {
            draw_h = FB_H - 8;
            draw_w = (rw * draw_h) / rh;
        }
    } else {
        int scale = g_zoom; /* 1x, 2x, 3x inside FB_W x FB_H (which is doubled on screen) */
        draw_w = rw * scale;
        draw_h = rh * scale;
    }
    if (draw_w < 1) draw_w = 1;
    if (draw_h < 1) draw_h = 1;

    int ox = (FB_W - draw_w) / 2 + g_pan_x;
    int oy = (FB_H - draw_h) / 2 + g_pan_y;

    for (int y = 0; y < FB_H; y++) {
        int ry = y - oy;
        if (ry < 0 || ry >= draw_h) continue;
        int sy_rot = (ry * rh) / draw_h;
        for (int x = 0; x < FB_W; x++) {
            int rx = x - ox;
            if (rx < 0 || rx >= draw_w) continue;
            int sx_rot = (rx * rw) / draw_w;

            int sx = sx_rot, sy = sy_rot;
            if (g_rot == 1)      { sx = sy_rot; sy = g_img_h - 1 - sx_rot; }
            else if (g_rot == 2) { sx = g_img_w - 1 - sx_rot; sy = g_img_h - 1 - sy_rot; }
            else if (g_rot == 3) { sx = g_img_w - 1 - sy_rot; sy = sx_rot; }
            if (g_mirror) sx = g_img_w - 1 - sx;

            if (sx < 0) sx = 0;
            if (sx >= g_img_w) sx = g_img_w - 1;
            if (sy < 0) sy = 0;
            if (sy >= g_img_h) sy = g_img_h - 1;

            const uint8_t *p = g_img_rgb + ((size_t)sy * (size_t)g_img_w + (size_t)sx) * 3U;
            g_fb[y * FB_W + x] = pack_rgba(p[0], p[1], p[2]);
        }
    }
}

/* ========================================================================== */
/* UI & Event Loop                                                            */
/* ========================================================================== */
static void f_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_rect(x, y, w, h, RGB(100, 116, 139));
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}

static void toggle_cam_mode(void) {
    g_cam_mode = !g_cam_mode;
    if (g_cam_mode) {
        const usb_cam_info_t *ci = g_api->usb_cam_get_info();
        if (ci && ci->present) {
            if (g_api->usb_cam_start()) {
                g_api->k_strcpy(g_status, ci->status_msg[0] ? ci->status_msg : "Webcam UVC ativa!");
            } else {
                g_api->k_strcpy(g_status, ci->status_msg[0] ? ci->status_msg : "Erro ao iniciar UVC.");
            }
        } else {
            g_api->k_strcpy(g_status, "Nenhuma webcam USB UVC detectada (plugue USB e clique Atualizar).");
        }
    } else {
        g_api->usb_cam_stop();
        if (g_file_cnt > 0) load_selected_file();
        else g_api->k_strcpy(g_status, "Modo Visualizador de Fotos.");
    }
}

static void draw_fotos(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(15, 23, 42));

    /* Top Toolbar */
    g_api->gfx_fill_rect(cx, cy, cw, 34, RGB(30, 41, 59));
    f_btn(cx + 6,   cy + 5, 42, 24, "<Ant",     RGB(51, 65, 85), RGB(248, 250, 252));
    f_btn(cx + 52,  cy + 5, 44, 24, "Prox>",    RGB(51, 65, 85), RGB(248, 250, 252));
    f_btn(cx + 100, cy + 5, 32, 24, "+",        RGB(51, 65, 85), RGB(248, 250, 252));
    f_btn(cx + 136, cy + 5, 32, 24, "-",        RGB(51, 65, 85), RGB(248, 250, 252));
    f_btn(cx + 172, cy + 5, 68, 24, "Girar 90", RGB(51, 65, 85), RGB(248, 250, 252));
    f_btn(cx + 244, cy + 5, 64, 24, "Espelhar", RGB(51, 65, 85), RGB(248, 250, 252));
    f_btn(cx + 312, cy + 5, 96, 24,
          g_cam_mode ? "[X] Webcam" : "Webcam UVC",
          g_cam_mode ? RGB(22, 163, 74) : RGB(37, 99, 235), RGB(255, 255, 255));
    f_btn(cx + 412, cy + 5, 114, 24, "Capturar .BMP", RGB(217, 119, 6), RGB(255, 255, 255));
    f_btn(cx + 530, cy + 5, 108, 24, "Gerar Demo",    RGB(124, 58, 237), RGB(255, 255, 255));

    /* Canvas */
    int vy = cy + 38;
    int vx = cx + (cw - FB_W * 2) / 2;
    render_viewport_fb();
    if (g_fb) g_api->gfx_blit_rgba32_2x(vx, vy, (const uint8_t *)g_fb, FB_W, FB_H);
    g_api->gfx_rect(vx - 1, vy - 1, FB_W * 2 + 2, FB_H * 2 + 2, RGB(51, 65, 85));

    if (g_cam_mode) {
        const usb_cam_info_t *ci = g_api->usb_cam_get_info();
        if (!ci || !ci->present) {
            g_api->gfx_fill_rect_alpha(vx + 60, vy + 96, FB_W * 2 - 120, 132, RGB(15, 23, 42), 215);
            g_api->gfx_rect(vx + 60, vy + 96, FB_W * 2 - 120, 132, RGB(56, 189, 248));
            g_api->gfx_draw_text_bold(vx + 86, vy + 114, "Driver USB Video Class (UVC 1.0/1.1) Ativo", RGB(56, 189, 248));
            g_api->gfx_draw_text(vx + 86, vy + 140, "Nenhuma webcam USB encontrada na porta EHCI.", RGB(248, 250, 252));
            g_api->gfx_draw_text(vx + 86, vy + 162, "No Compaq C700 / PC real: plugue ou ative a camera", RGB(203, 213, 225));
            g_api->gfx_draw_text(vx + 86, vy + 182, "e abra 'Dispositivos > DriverScape C700' se faltar driver.", RGB(203, 213, 225));
        } else {
            char hud[72], nb[16];
            g_api->k_strcpy(hud, ci->name);
            g_api->k_strcat(hud, "  ");
            g_api->k_itoa((int)ci->width, nb); g_api->k_strcat(hud, nb);
            g_api->k_strcat(hud, "x");
            g_api->k_itoa((int)ci->height, nb); g_api->k_strcat(hud, nb);
            g_api->k_strcat(hud, ci->is_mjpeg ? " MJPEG" : " YUYV");
            g_api->k_strcat(hud, " | Frames:");
            g_api->k_utoa(ci->frames_rx, nb, 10); g_api->k_strcat(hud, nb);
            g_api->gfx_draw_text_bg(vx + 8, vy + 8, hud, RGB(74, 222, 128), RGB(15, 23, 42));
        }
    } else if (g_img_w == 0) {
        g_api->gfx_fill_rect_alpha(vx + 72, vy + 102, FB_W * 2 - 144, 118, RGB(15, 23, 42), 210);
        g_api->gfx_rect(vx + 72, vy + 102, FB_W * 2 - 144, 118, RGB(148, 163, 184));
        g_api->gfx_draw_text_bold(vx + 98, vy + 120, "Visualizador de Fotos (BMP, JPG, PPM, TGA)", RGB(248, 250, 252));
        g_api->gfx_draw_text(vx + 98, vy + 146, "Coloque imagens em /FOTOS ou /, ou baixe via FTP.", RGB(203, 213, 225));
        g_api->gfx_draw_text(vx + 98, vy + 168, "Ou clique em 'Gerar Demo' / 'Webcam UVC' acima!", RGB(125, 211, 252));
    }

    /* Bottom Gallery Strip */
    int sy = vy + FB_H * 2 + 8;
    g_api->gfx_fill_rect(cx + 8, sy, cw - 16, 46, RGB(30, 41, 59));
    g_api->gfx_rect(cx + 8, sy, cw - 16, 46, RGB(71, 85, 105));
    if (g_file_cnt == 0) {
        g_api->gfx_draw_text(cx + 18, sy + 14, "Galeria vazia (/FOTOS ou RAMFS). Clique 'Gerar Demo' para criar foto BMP.", RGB(148, 163, 184));
    } else {
        int x = cx + 14;
        for (int i = 0; i < g_file_cnt && i < 6; i++) {
            int bw = 98;
            bool on = (!g_cam_mode && i == g_file_sel);
            char lbl[13];
            g_api->k_strncpy(lbl, g_files[i].name, 11);
            lbl[11] = '\0';
            f_btn(x, sy + 9, bw, 28, lbl,
                  on ? RGB(37, 99, 235) : RGB(51, 65, 85), RGB(255, 255, 255));
            x += bw + 4;
        }
    }

    /* Status Footer */
    g_api->gfx_draw_text_bold(cx + 12, cy + ch - 20, g_status, RGB(125, 211, 252));
}

static bool handle_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)ch;
    int vy = cy + 38;
    int vx = cx + (cw - FB_W * 2) / 2;

    if (ms->left_pressed) {
        int mx = ms->x, my = ms->y;
        if (my >= cy + 5 && my < cy + 29) {
            if (mx >= cx + 6 && mx < cx + 48) { /* <Ant */
                g_cam_mode = false; g_api->usb_cam_stop();
                refresh_gallery();
                if (g_file_cnt > 0) { g_file_sel = (g_file_sel - 1 + g_file_cnt) % g_file_cnt; load_selected_file(); }
                return true;
            }
            if (mx >= cx + 52 && mx < cx + 96) { /* Prox> */
                g_cam_mode = false; g_api->usb_cam_stop();
                refresh_gallery();
                if (g_file_cnt > 0) { g_file_sel = (g_file_sel + 1) % g_file_cnt; load_selected_file(); }
                return true;
            }
            if (mx >= cx + 100 && mx < cx + 132) { if (g_zoom < 3) g_zoom++; return true; }
            if (mx >= cx + 136 && mx < cx + 168) { if (g_zoom > 0) g_zoom--; g_pan_x = 0; g_pan_y = 0; return true; }
            if (mx >= cx + 172 && mx < cx + 240) { g_rot = (g_rot + 1) & 3; return true; }
            if (mx >= cx + 244 && mx < cx + 308) { g_mirror = !g_mirror; return true; }
            if (mx >= cx + 312 && mx < cx + 408) { toggle_cam_mode(); return true; }
            if (mx >= cx + 412 && mx < cx + 526) { save_current_bmp(); return true; }
            if (mx >= cx + 530 && mx < cx + 638) { generate_demo_bmp(); return true; }
        }

        int sy = vy + FB_H * 2 + 8;
        if (my >= sy + 9 && my < sy + 37) {
            int x = cx + 14;
            for (int i = 0; i < g_file_cnt && i < 6; i++) {
                if (mx >= x && mx < x + 98) {
                    g_cam_mode = false;
                    g_api->usb_cam_stop();
                    g_file_sel = i;
                    load_selected_file();
                    return true;
                }
                x += 102;
            }
        }

        if (mx >= vx && mx < vx + FB_W * 2 && my >= vy && my < vy + FB_H * 2) {
            g_dragging = true;
            g_drag_lx = mx; g_drag_ly = my;
            return true;
        }
    }

    if (ms->left_down && g_dragging) {
        g_pan_x += (ms->x - g_drag_lx) / 2;
        g_pan_y += (ms->y - g_drag_ly) / 2;
        g_drag_lx = ms->x; g_drag_ly = ms->y;
        return true;
    }
    if (!ms->left_down) g_dragging = false;
    return false;
}

static bool handle_key(uint8_t k) {
    if (k == KEY_LEFT) {
        g_cam_mode = false; g_api->usb_cam_stop();
        if (g_file_cnt > 0) { g_file_sel = (g_file_sel - 1 + g_file_cnt) % g_file_cnt; load_selected_file(); }
        return true;
    }
    if (k == KEY_RIGHT) {
        g_cam_mode = false; g_api->usb_cam_stop();
        if (g_file_cnt > 0) { g_file_sel = (g_file_sel + 1) % g_file_cnt; load_selected_file(); }
        return true;
    }
    if (k == '+' || k == '=') { if (g_zoom < 3) g_zoom++; return true; }
    if (k == '-')              { if (g_zoom > 0) g_zoom--; g_pan_x = 0; g_pan_y = 0; return true; }
    if (k == 'r' || k == 'R')  { g_rot = (g_rot + 1) & 3; return true; }
    if (k == 'm' || k == 'M')  { g_mirror = !g_mirror; return true; }
    if (k == 'c' || k == 'C')  { toggle_cam_mode(); return true; }
    if (k == ' ' || k == '\n') { save_current_bmp(); return true; }
    return false;
}

static bool tick_fotos(uint32_t now_ms) {
    (void)now_ms;
    if (!g_cam_mode) return false;
    const usb_cam_info_t *ci = g_api->usb_cam_get_info();
    if (!ci || !ci->present || !ci->streaming || !g_cam_raw) return false;
    uint32_t flen = 0;
    int rc = g_api->usb_cam_read_frame(g_cam_raw, CAM_FRAME_CAP, &flen);
    if (rc > 0 && flen >= 64U) {
        ensure_buffers();
        if (ci->is_mjpeg) {
            decode_jpeg(g_cam_raw, flen, "UVC MJPEG");
        } else {
            decode_yuyv(g_cam_raw, flen, ci->width ? (int)ci->width : 320, ci->height ? (int)ci->height : 240);
        }
        g_api->k_strcpy(g_status, ci->status_msg);
        return true;
    }
    return false;
}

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
    .win_w       = 648,
    .win_h       = 458,
    .title       = "Fotos & Camera UVC",
    .reserved    = { 0, 0 },
};

static bool open_external_path(const char *path) {
    if (!path || !path[0]) return false;
    ensure_buffers();
    refresh_gallery();
    /* Extract basename for display */
    const char *base = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    /* Match against existing gallery entry first */
    for (int i = 0; i < g_file_cnt; i++) {
        if (g_api->k_strcmp(g_files[i].path, path) == 0 ||
            g_api->k_strcmp(g_files[i].name, base) == 0) {
            g_file_sel = i;
            g_cam_mode = false;
            return load_selected_file();
        }
    }
    /* Otherwise inject at slot 0 so any FAT32/RAMFS path opens directly */
    if (g_file_cnt >= MAX_FILES) g_file_cnt = MAX_FILES - 1;
    for (int i = g_file_cnt; i > 0; i--) g_files[i] = g_files[i - 1];
    g_file_cnt++;
    memset(&g_files[0], 0, sizeof(g_files[0]));
    g_api->k_strncpy(g_files[0].name, base, sizeof(g_files[0].name) - 1U);
    g_api->k_strncpy(g_files[0].path, path, sizeof(g_files[0].path) - 1U);
    if (g_api->fat32_is_mounted()) {
        fat32_entry_t st;
        if (g_api->fat32_stat(path, &st) && !st.is_dir) {
            g_files[0].from_ramfs = false;
            g_files[0].size = st.size;
        } else if (g_api->ramfs_find(path) >= 0) {
            g_files[0].from_ramfs = true;
            g_files[0].size = g_api->ramfs_get(g_api->ramfs_find(path))->size;
        } else {
            g_files[0].from_ramfs = false;
            g_files[0].size = 0;
        }
    } else {
        int ri = g_api->ramfs_find(path);
        g_files[0].from_ramfs = true;
        g_files[0].size = (ri >= 0) ? g_api->ramfs_get(ri)->size : 0;
    }
    g_file_sel = 0;
    g_cam_mode = false;
    return load_selected_file();
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    switch (op) {
        case AEX_OP_INIT:
            ensure_buffers();
            refresh_gallery();
            if (g_file_cnt > 0) load_selected_file();
            return 1;
        case AEX_OP_OPEN: {
            const aex_call_t *call = (const aex_call_t *)ptr;
            const char *fpath = (call && call->ptr) ? (const char *)call->ptr : (const char *)ptr;
            return open_external_path(fpath) ? 1 : 0;
        }
        case AEX_OP_DRAW:
            draw_fotos(a, b, c, d);
            return 1;
        case AEX_OP_MOUSE:
            return handle_mouse(a, b, c, d, (const mouse_state_t *)ptr) ? 1 : 0;
        case AEX_OP_KEY:
            return handle_key((uint8_t)a) ? 1 : 0;
        case AEX_OP_TICK:
            return tick_fotos((uint32_t)a) ? 1 : 0;
        default:
            return 0;
    }
}
