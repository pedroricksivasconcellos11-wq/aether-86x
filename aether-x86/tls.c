/*
 * Aether-x86 OS v3.5 - Bare-Metal TLS 1.2 & HTTPS Client
 * Implements RFC 5246 (TLS 1.2), FIPS 180-4 (SHA-256), RFC 2104 (HMAC),
 * FIPS 197 (AES-128), NIST SP 800-38D (AES-128-GCM), and RFC 7748 (X25519).
 * 100% Freestanding C. Zero external libraries, zero libgcc division helpers.
 */
#include "tls.h"
#include "tls_roots.h"
#include "http_codec.h"
#include "net.h"
#include "timer.h"
#include "cpu.h"
#include "vga.h"
#include "kheap.h"
#include "string.h"

/* -------------------------------------------------------------------------- */
/* Last TLS Session Metadata                                                  */
/* -------------------------------------------------------------------------- */
static tls_info_t g_tls_info;
static bool       g_tls_strict_verify = true;

const tls_info_t *tls_get_last_info(void) {
    return &g_tls_info;
}

void tls_reset_info(void) {
    memset(&g_tls_info, 0, sizeof(g_tls_info));
}

void tls_set_strict_verify(bool strict) {
    g_tls_strict_verify = strict;
}

bool tls_get_strict_verify(void) {
    return g_tls_strict_verify;
}

static void tls_set_err(const char *msg) {
    g_tls_info.active = false;
    k_strncpy(g_tls_info.error_msg, msg, sizeof(g_tls_info.error_msg));
}

/* -------------------------------------------------------------------------- */
/* CSPRNG (Entropy from RDTSC + PIT ticks + MAC + rolling SHA-256 mixer)      */
/* -------------------------------------------------------------------------- */
static uint32_t g_rng_counter = 0;

static void sha256_once(const uint8_t *data, uint32_t len, uint8_t out[32]);

static uint64_t read_tsc64(void) {
    uint32_t lo = 0, hi = 0;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static void tls_random(uint8_t *out, uint32_t len) {
    uint8_t seed[48];
    uint8_t blk[32];
    const net_config_t *nc = net_get_config();
    uint32_t pos = 0;
    while (pos < len) {
        uint64_t t = read_tsc64();
        uint32_t tk = timer_get_ticks();
        uint32_t ms = timer_get_ms();
        g_rng_counter++;
        memcpy(seed + 0,  &t,  8);
        memcpy(seed + 8,  &tk, 4);
        memcpy(seed + 12, &ms, 4);
        memcpy(seed + 16, &g_rng_counter, 4);
        memcpy(seed + 20, nc->mac, 6);
        memcpy(seed + 26, &nc->ip, 4);
        memcpy(seed + 30, &pos, 4);
        sha256_once(seed, 34, blk);
        uint32_t take = (len - pos < 32) ? (len - pos) : 32;
        memcpy(out + pos, blk, take);
        memcpy(seed + 34, blk, 14);
        pos += take;
    }
}

/* -------------------------------------------------------------------------- */
/* Big-Endian Helpers                                                         */
/* -------------------------------------------------------------------------- */
static inline uint16_t get_be16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | p[1]);
}

static inline uint32_t get_be24(const uint8_t *p) {
    return ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
}

static inline uint32_t get_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8)  | (uint32_t)p[3];
}

static inline void put_be16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8);
    p[1] = (uint8_t)(v & 0xFF);
}

static inline void put_be24(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 16) & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)(v & 0xFF);
}

static inline void put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24) & 0xFF);
    p[1] = (uint8_t)((v >> 16) & 0xFF);
    p[2] = (uint8_t)((v >> 8) & 0xFF);
    p[3] = (uint8_t)(v & 0xFF);
}

static inline void put_be64(uint8_t *p, uint64_t v) {
    put_be32(p,     (uint32_t)(v >> 32));
    put_be32(p + 4, (uint32_t)(v & 0xFFFFFFFFU));
}

static inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32 - n));
}

/* -------------------------------------------------------------------------- */
/* SHA-256 (FIPS 180-4)                                                       */
/* -------------------------------------------------------------------------- */
typedef struct {
    uint32_t h[8];
    uint64_t bitlen;
    uint8_t  buf[64];
    uint32_t buf_len;
} sha256_ctx_t;

static const uint32_t SHA256_K[64] = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU, 0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U, 0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

static void sha256_init(sha256_ctx_t *ctx) {
    ctx->h[0] = 0x6a09e667U; ctx->h[1] = 0xbb67ae85U;
    ctx->h[2] = 0x3c6ef372U; ctx->h[3] = 0xa54ff53aU;
    ctx->h[4] = 0x510e527fU; ctx->h[5] = 0x9b05688cU;
    ctx->h[6] = 0x1f83d9abU; ctx->h[7] = 0x5be0cd19U;
    ctx->bitlen = 0;
    ctx->buf_len = 0;
}

static void sha256_transform(sha256_ctx_t *ctx, const uint8_t blk[64]) {
    uint32_t w[64];
    for (int i = 0; i < 16; i++) w[i] = get_be32(blk + i * 4);
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19)  ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = ctx->h[0], b = ctx->h[1], c = ctx->h[2], d = ctx->h[3];
    uint32_t e = ctx->h[4], f = ctx->h[5], g = ctx->h[6], h = ctx->h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + S1 + ch + SHA256_K[i] + w[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    ctx->h[0] += a; ctx->h[1] += b; ctx->h[2] += c; ctx->h[3] += d;
    ctx->h[4] += e; ctx->h[5] += f; ctx->h[6] += g; ctx->h[7] += h;
}

static void sha256_update(sha256_ctx_t *ctx, const uint8_t *data, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) {
        ctx->buf[ctx->buf_len++] = data[i];
        if (ctx->buf_len == 64) {
            sha256_transform(ctx, ctx->buf);
            ctx->bitlen += 512;
            ctx->buf_len = 0;
        }
    }
}

static void sha256_final(sha256_ctx_t *ctx, uint8_t out[32]) {
    uint32_t i = ctx->buf_len;
    ctx->buf[i++] = 0x80;
    if (i > 56) {
        while (i < 64) ctx->buf[i++] = 0;
        sha256_transform(ctx, ctx->buf);
        i = 0;
    }
    while (i < 56) ctx->buf[i++] = 0;
    ctx->bitlen += (uint64_t)ctx->buf_len * 8ULL;
    put_be64(ctx->buf + 56, ctx->bitlen);
    sha256_transform(ctx, ctx->buf);
    for (int j = 0; j < 8; j++) put_be32(out + j * 4, ctx->h[j]);
}

static void sha256_once(const uint8_t *data, uint32_t len, uint8_t out[32]) {
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, out);
}

/* -------------------------------------------------------------------------- */
/* HMAC-SHA256 & TLS 1.2 PRF (RFC 5246)                                       */
/* -------------------------------------------------------------------------- */
static void hmac_sha256(const uint8_t *key, uint32_t klen,
                        const uint8_t *msg, uint32_t mlen, uint8_t out[32]) {
    uint8_t kblk[64];
    memset(kblk, 0, 64);
    if (klen > 64) sha256_once(key, klen, kblk);
    else memcpy(kblk, key, klen);

    uint8_t ipad[64], opad[64];
    for (int i = 0; i < 64; i++) {
        ipad[i] = (uint8_t)(kblk[i] ^ 0x36);
        opad[i] = (uint8_t)(kblk[i] ^ 0x5C);
    }

    sha256_ctx_t ctx;
    uint8_t inner[32];
    sha256_init(&ctx);
    sha256_update(&ctx, ipad, 64);
    sha256_update(&ctx, msg, mlen);
    sha256_final(&ctx, inner);

    sha256_init(&ctx);
    sha256_update(&ctx, opad, 64);
    sha256_update(&ctx, inner, 32);
    sha256_final(&ctx, out);
}

static void tls_prf_sha256(const uint8_t *secret, uint32_t slen,
                           const char *label,
                           const uint8_t *seed, uint32_t seed_len,
                           uint8_t *out, uint32_t out_len) {
    uint32_t l_len = (uint32_t)k_strlen(label);
    uint8_t full_seed[160];
    if (l_len + seed_len > sizeof(full_seed)) return;
    memcpy(full_seed, label, l_len);
    memcpy(full_seed + l_len, seed, seed_len);
    uint32_t fslen = l_len + seed_len;

    uint8_t A[32];
    hmac_sha256(secret, slen, full_seed, fslen, A);

    uint8_t buf[32 + sizeof(full_seed)];
    uint8_t blk[32];
    uint32_t pos = 0;
    while (pos < out_len) {
        memcpy(buf, A, 32);
        memcpy(buf + 32, full_seed, fslen);
        hmac_sha256(secret, slen, buf, 32 + fslen, blk);
        uint32_t take = (out_len - pos < 32) ? (out_len - pos) : 32;
        memcpy(out + pos, blk, take);
        pos += take;
        if (pos < out_len) {
            uint8_t nextA[32];
            hmac_sha256(secret, slen, A, 32, nextA);
            memcpy(A, nextA, 32);
        }
    }
}

/* -------------------------------------------------------------------------- */
/* AES-128 Block Cipher (FIPS 197)                                            */
/* -------------------------------------------------------------------------- */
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

static const uint8_t AES_RCON[10] = {
    0x01,0x02,0x04,0x08,0x10,0x20,0x40,0x80,0x1b,0x36
};

static uint8_t aes_xtime(uint8_t x) {
    return (uint8_t)((x << 1) ^ ((x & 0x80) ? 0x1B : 0x00));
}

static void aes128_key_expand(const uint8_t key[16], uint8_t rk[176]) {
    memcpy(rk, key, 16);
    for (int i = 4; i < 44; i++) {
        uint8_t t[4];
        memcpy(t, rk + (i - 1) * 4, 4);
        if ((i & 3) == 0) {
            uint8_t tmp = t[0];
            t[0] = (uint8_t)(AES_SBOX[t[1]] ^ AES_RCON[i / 4 - 1]);
            t[1] = AES_SBOX[t[2]];
            t[2] = AES_SBOX[t[3]];
            t[3] = AES_SBOX[tmp];
        }
        for (int j = 0; j < 4; j++) {
            rk[i * 4 + j] = (uint8_t)(rk[(i - 4) * 4 + j] ^ t[j]);
        }
    }
}

static void aes128_encrypt_block(const uint8_t rk[176], const uint8_t in[16], uint8_t out[16]) {
    uint8_t s[16];
    for (int i = 0; i < 16; i++) s[i] = (uint8_t)(in[i] ^ rk[i]);

    for (int round = 1; round <= 10; round++) {
        uint8_t t[16];
        for (int i = 0; i < 16; i++) s[i] = AES_SBOX[s[i]];
        /* ShiftRows */
        t[0]  = s[0];  t[1]  = s[5];  t[2]  = s[10]; t[3]  = s[15];
        t[4]  = s[4];  t[5]  = s[9];  t[6]  = s[14]; t[7]  = s[3];
        t[8]  = s[8];  t[9]  = s[13]; t[10] = s[2];  t[11] = s[7];
        t[12] = s[12]; t[13] = s[1];  t[14] = s[6];  t[15] = s[11];

        if (round < 10) {
            for (int c = 0; c < 4; c++) {
                uint8_t *p = t + c * 4;
                uint8_t a = p[0], b = p[1], cc = p[2], d = p[3];
                uint8_t h = (uint8_t)(a ^ b ^ cc ^ d);
                p[0] = (uint8_t)(a ^ h ^ aes_xtime((uint8_t)(a ^ b)));
                p[1] = (uint8_t)(b ^ h ^ aes_xtime((uint8_t)(b ^ cc)));
                p[2] = (uint8_t)(cc ^ h ^ aes_xtime((uint8_t)(cc ^ d)));
                p[3] = (uint8_t)(d ^ h ^ aes_xtime((uint8_t)(d ^ a)));
            }
        }
        const uint8_t *r = rk + round * 16;
        for (int i = 0; i < 16; i++) s[i] = (uint8_t)(t[i] ^ r[i]);
    }
    memcpy(out, s, 16);
}

/* -------------------------------------------------------------------------- */
/* AES-128-GCM (NIST SP 800-38D)                                              */
/* -------------------------------------------------------------------------- */
static void ghash_mul(uint8_t x[16], const uint8_t h[16]) {
    uint8_t z[16], v[16];
    memset(z, 0, 16);
    memcpy(v, h, 16);
    for (int i = 0; i < 16; i++) {
        for (int b = 7; b >= 0; b--) {
            if ((x[i] >> b) & 1) {
                for (int j = 0; j < 16; j++) z[j] ^= v[j];
            }
            uint8_t lsb = (uint8_t)(v[15] & 1);
            for (int j = 15; j > 0; j--) v[j] = (uint8_t)((v[j] >> 1) | ((v[j - 1] & 1) << 7));
            v[0] >>= 1;
            if (lsb) v[0] ^= 0xE1;
        }
    }
    memcpy(x, z, 16);
}

static void ghash_update(uint8_t y[16], const uint8_t h[16], const uint8_t *data, uint32_t len) {
    uint32_t pos = 0;
    while (pos < len) {
        uint8_t blk[16];
        memset(blk, 0, 16);
        uint32_t take = (len - pos < 16) ? (len - pos) : 16;
        memcpy(blk, data + pos, take);
        for (int j = 0; j < 16; j++) y[j] ^= blk[j];
        ghash_mul(y, h);
        pos += take;
    }
}

static void aes_gcm_inc32(uint8_t ctr[16]) {
    uint32_t c = get_be32(ctr + 12) + 1U;
    put_be32(ctr + 12, c);
}

static void aes128_gcm_crypt(const uint8_t key[16], const uint8_t iv[12],
                             const uint8_t *aad, uint32_t aad_len,
                             const uint8_t *in, uint32_t len,
                             uint8_t *out, uint8_t tag[16], bool encrypt) {
    uint8_t rk[176];
    uint8_t h[16], zero[16], j0[16], ctr[16], ks[16], y[16];
    memset(zero, 0, 16);
    memset(y, 0, 16);
    aes128_key_expand(key, rk);
    aes128_encrypt_block(rk, zero, h);

    memcpy(j0, iv, 12);
    j0[12] = 0; j0[13] = 0; j0[14] = 0; j0[15] = 1;
    memcpy(ctr, j0, 16);

    if (aad_len > 0) ghash_update(y, h, aad, aad_len);

    uint32_t pos = 0;
    while (pos < len) {
        aes_gcm_inc32(ctr);
        aes128_encrypt_block(rk, ctr, ks);
        uint32_t take = (len - pos < 16) ? (len - pos) : 16;
        for (uint32_t i = 0; i < take; i++) {
            uint8_t pi = in[pos + i];
            uint8_t oi = (uint8_t)(pi ^ ks[i]);
            out[pos + i] = oi;
        }
        /* GHASH always absorbs ciphertext */
        const uint8_t *ct_blk = encrypt ? (out + pos) : (in + pos);
        uint8_t pad[16];
        memset(pad, 0, 16);
        memcpy(pad, ct_blk, take);
        for (int j = 0; j < 16; j++) y[j] ^= pad[j];
        ghash_mul(y, h);
        pos += take;
    }

    uint8_t lens[16];
    put_be64(lens,     (uint64_t)aad_len * 8ULL);
    put_be64(lens + 8, (uint64_t)len * 8ULL);
    for (int j = 0; j < 16; j++) y[j] ^= lens[j];
    ghash_mul(y, h);

    aes128_encrypt_block(rk, j0, ks);
    for (int j = 0; j < 16; j++) tag[j] = (uint8_t)(y[j] ^ ks[j]);
}

/* -------------------------------------------------------------------------- */
/* X25519 (RFC 7748 Curve25519) using 16-limb int64_t (zero libgcc division!) */
/* -------------------------------------------------------------------------- */
typedef int64_t fe_t[16];

static const fe_t FE_121665 = { 0xDB41, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 };

static void fe_carry(fe_t o) {
    int64_t c;
    for (int i = 0; i < 16; i++) {
        o[i] += (1LL << 16);
        c = o[i] >> 16;
        o[(i + 1) * (i < 15)] += c - 1 + 37 * (c - 1) * (i == 15);
        o[i] -= c * (1LL << 16);
    }
}

static void fe_swap(fe_t p, fe_t q, int b) {
    int64_t t, c = ~(b - 1);
    for (int i = 0; i < 16; i++) {
        t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

static void fe_add(fe_t o, const fe_t a, const fe_t b) {
    for (int i = 0; i < 16; i++) o[i] = a[i] + b[i];
}

static void fe_sub(fe_t o, const fe_t a, const fe_t b) {
    for (int i = 0; i < 16; i++) o[i] = a[i] - b[i];
}

static void fe_mul(fe_t o, const fe_t a, const fe_t b) {
    int64_t t[31];
    for (int i = 0; i < 31; i++) t[i] = 0;
    for (int i = 0; i < 16; i++) {
        for (int j = 0; j < 16; j++) {
            t[i + j] += a[i] * b[j];
        }
    }
    for (int i = 0; i < 15; i++) t[i] += 38 * t[i + 16];
    for (int i = 0; i < 16; i++) o[i] = t[i];
    fe_carry(o);
    fe_carry(o);
}

static void fe_sq(fe_t o, const fe_t a) {
    fe_mul(o, a, a);
}

static void fe_inv(fe_t o, const fe_t i) {
    fe_t c;
    for (int a = 0; a < 16; a++) c[a] = i[a];
    for (int a = 253; a >= 0; a--) {
        fe_sq(c, c);
        if (a != 2 && a != 4) fe_mul(c, c, i);
    }
    for (int a = 0; a < 16; a++) o[a] = c[a];
}

static void fe_unpack(fe_t o, const uint8_t n[32]) {
    for (int i = 0; i < 16; i++) o[i] = n[2 * i] + ((int64_t)n[2 * i + 1] << 8);
    o[15] &= 0x7FFF;
}

static void fe_pack(uint8_t o[32], const fe_t n) {
    fe_t t, m;
    for (int i = 0; i < 16; i++) t[i] = n[i];
    fe_carry(t); fe_carry(t); fe_carry(t);
    for (int j = 0; j < 2; j++) {
        m[0] = t[0] - 0xFFED;
        for (int i = 1; i < 15; i++) {
            m[i] = t[i] - 0xFFFF - ((m[i - 1] >> 16) & 1);
            m[i - 1] &= 0xFFFF;
        }
        m[15] = t[15] - 0x7FFF - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xFFFF;
        fe_swap(t, m, 1 - b);
    }
    for (int i = 0; i < 16; i++) {
        o[2 * i]     = (uint8_t)(t[i] & 0xFF);
        o[2 * i + 1] = (uint8_t)(t[i] >> 8);
    }
}

static void x25519_scalarmult(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]) {
    uint8_t z[32];
    memcpy(z, scalar, 32);
    z[31] = (uint8_t)((z[31] & 127) | 64);
    z[0] &= 248;

    fe_t x, a, b, c, d, e, f;
    fe_unpack(x, point);
    for (int i = 0; i < 16; i++) {
        a[i] = (i == 0) ? 1 : 0;
        b[i] = x[i];
        c[i] = 0;
        d[i] = (i == 0) ? 1 : 0;
    }

    for (int i = 254; i >= 0; i--) {
        int r = (z[i >> 3] >> (i & 7)) & 1;
        fe_swap(a, b, r);
        fe_swap(c, d, r);
        fe_add(e, a, c);
        fe_sub(a, a, c);
        fe_add(c, b, d);
        fe_sub(b, b, d);
        fe_sq(d, e);
        fe_sq(f, a);
        fe_mul(a, c, a);
        fe_mul(c, b, e);
        fe_add(e, a, c);
        fe_sub(a, a, c);
        fe_sq(b, a);
        fe_sub(c, d, f);
        fe_mul(a, c, FE_121665);
        fe_add(a, a, d);
        fe_mul(c, c, a);
        fe_mul(a, d, f);
        fe_mul(d, b, x);
        fe_sq(b, e);
        fe_swap(a, b, r);
        fe_swap(c, d, r);
    }
    fe_inv(c, c);
    fe_mul(a, a, c);
    fe_pack(out, a);
}

static void x25519_pubkey(uint8_t pub[32], const uint8_t priv[32]) {
    uint8_t base[32];
    memset(base, 0, 32);
    base[0] = 9;
    x25519_scalarmult(pub, priv, base);
}

/* -------------------------------------------------------------------------- */
/* SHA-384 / SHA-512 (FIPS 180-4) - Zero 64-bit Division Helpers Needed       */
/* -------------------------------------------------------------------------- */
static inline uint64_t get_be64_u(const uint8_t *p) {
    return ((uint64_t)get_be32(p) << 32) | (uint64_t)get_be32(p + 4);
}

static inline uint64_t rotr64(uint64_t x, uint32_t n) {
    return (x >> n) | (x << (64U - n));
}

typedef struct {
    uint64_t h[8];
    uint64_t bytelen;
    uint8_t  buf[128];
    uint32_t buf_len;
    bool     is_384;
} sha512_ctx_t;

static const uint64_t SHA512_K[80] = {
    0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
    0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
    0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
    0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
    0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
    0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
    0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
    0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
    0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
    0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
    0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
    0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
    0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
    0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
    0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
    0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
    0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
    0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
    0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
    0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
};

static void sha512_init(sha512_ctx_t *ctx, bool is_384) {
    ctx->is_384 = is_384;
    ctx->bytelen = 0;
    ctx->buf_len = 0;
    if (is_384) {
        ctx->h[0] = 0xcbbb9d5dc1059ed8ULL; ctx->h[1] = 0x629a292a367cd507ULL;
        ctx->h[2] = 0x9159015a3070dd17ULL; ctx->h[3] = 0x152fecd8f70e5939ULL;
        ctx->h[4] = 0x67332667ffc00b31ULL; ctx->h[5] = 0x8eb44a8768581511ULL;
        ctx->h[6] = 0xdb0c2e0d64f98fa7ULL; ctx->h[7] = 0x47b5481dbefa4fa4ULL;
    } else {
        ctx->h[0] = 0x6a09e667f3bcc908ULL; ctx->h[1] = 0xbb67ae8584caa73bULL;
        ctx->h[2] = 0x3c6ef372fe94f82bULL; ctx->h[3] = 0xa54ff53a5f1d36f1ULL;
        ctx->h[4] = 0x510e527fade682d1ULL; ctx->h[5] = 0x9b05688c2b3e6c1fULL;
        ctx->h[6] = 0x1f83d9abfb41bd6bULL; ctx->h[7] = 0x5be0cd19137e2179ULL;
    }
}

static void sha512_transform(sha512_ctx_t *ctx, const uint8_t blk[128]) {
    uint64_t w[80];
    for (int i = 0; i < 16; i++) w[i] = get_be64_u(blk + i * 8);
    for (int i = 16; i < 80; i++) {
        uint64_t s0 = rotr64(w[i - 15], 1) ^ rotr64(w[i - 15], 8) ^ (w[i - 15] >> 7);
        uint64_t s1 = rotr64(w[i - 2], 19) ^ rotr64(w[i - 2], 61) ^ (w[i - 2] >> 6);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint64_t a = ctx->h[0], b = ctx->h[1], c = ctx->h[2], d = ctx->h[3];
    uint64_t e = ctx->h[4], f = ctx->h[5], g = ctx->h[6], h = ctx->h[7];
    for (int i = 0; i < 80; i++) {
        uint64_t S1 = rotr64(e, 14) ^ rotr64(e, 18) ^ rotr64(e, 41);
        uint64_t ch = (e & f) ^ ((~e) & g);
        uint64_t temp1 = h + S1 + ch + SHA512_K[i] + w[i];
        uint64_t S0 = rotr64(a, 28) ^ rotr64(a, 34) ^ rotr64(a, 39);
        uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint64_t temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    ctx->h[0] += a; ctx->h[1] += b; ctx->h[2] += c; ctx->h[3] += d;
    ctx->h[4] += e; ctx->h[5] += f; ctx->h[6] += g; ctx->h[7] += h;
}

static void sha512_update(sha512_ctx_t *ctx, const uint8_t *data, uint32_t len) {
    for (uint32_t i = 0; i < len; i++) {
        ctx->buf[ctx->buf_len++] = data[i];
        if (ctx->buf_len == 128) {
            sha512_transform(ctx, ctx->buf);
            ctx->bytelen += 128ULL;
            ctx->buf_len = 0;
        }
    }
}

static void sha512_final(sha512_ctx_t *ctx, uint8_t *out) {
    uint64_t total_bits = (ctx->bytelen + ctx->buf_len) * 8ULL;
    uint32_t i = ctx->buf_len;
    ctx->buf[i++] = 0x80;
    if (i > 112) {
        while (i < 128) ctx->buf[i++] = 0;
        sha512_transform(ctx, ctx->buf);
        i = 0;
    }
    while (i < 120) ctx->buf[i++] = 0;
    put_be64(ctx->buf + 120, total_bits);
    sha512_transform(ctx, ctx->buf);
    int nwords = ctx->is_384 ? 6 : 8;
    for (int j = 0; j < nwords; j++) put_be64(out + j * 8, ctx->h[j]);
}

static void hash_compute(uint8_t alg, const uint8_t *a, uint32_t alen,
                         const uint8_t *b, uint32_t blen,
                         const uint8_t *c, uint32_t clen, uint8_t *out) {
    if (alg == 1) { /* SHA-256 */
        sha256_ctx_t ctx;
        sha256_init(&ctx);
        if (a && alen) sha256_update(&ctx, a, alen);
        if (b && blen) sha256_update(&ctx, b, blen);
        if (c && clen) sha256_update(&ctx, c, clen);
        sha256_final(&ctx, out);
    } else { /* 2=SHA-384, 3=SHA-512 */
        sha512_ctx_t ctx;
        sha512_init(&ctx, alg == 2);
        if (a && alen) sha512_update(&ctx, a, alen);
        if (b && blen) sha512_update(&ctx, b, blen);
        if (c && clen) sha512_update(&ctx, c, clen);
        sha512_final(&ctx, out);
    }
}

/* -------------------------------------------------------------------------- */
/* Big-Integer Montgomery Engine (up to 4096-bit RSA + ECDSA P-256 & P-384)   */
/* -------------------------------------------------------------------------- */
#define BN_MAX_WORDS 128

static int bn_cmp(const uint32_t *a, const uint32_t *b, int limbs) {
    for (int i = limbs - 1; i >= 0; i--) {
        if (a[i] > b[i]) return 1;
        if (a[i] < b[i]) return -1;
    }
    return 0;
}

static bool bn_is_zero(const uint32_t *a, int limbs) {
    for (int i = 0; i < limbs; i++) if (a[i] != 0) return false;
    return true;
}

static uint32_t bn_add(uint32_t *r, const uint32_t *a, const uint32_t *b, int limbs) {
    uint64_t c = 0;
    for (int i = 0; i < limbs; i++) {
        uint64_t s = (uint64_t)a[i] + b[i] + c;
        r[i] = (uint32_t)s;
        c = s >> 32;
    }
    return (uint32_t)c;
}

static uint32_t bn_sub(uint32_t *r, const uint32_t *a, const uint32_t *b, int limbs) {
    uint64_t bw = 0;
    for (int i = 0; i < limbs; i++) {
        uint64_t av = a[i];
        uint64_t sub = (uint64_t)b[i] + bw;
        if (av >= sub) {
            r[i] = (uint32_t)(av - sub);
            bw = 0;
        } else {
            r[i] = (uint32_t)((1ULL << 32) + av - sub);
            bw = 1;
        }
    }
    return (uint32_t)bw;
}

static void bn_mod_add(uint32_t *r, const uint32_t *a, const uint32_t *b, const uint32_t *m, int limbs) {
    uint32_t c = bn_add(r, a, b, limbs);
    if (c || bn_cmp(r, m, limbs) >= 0) bn_sub(r, r, m, limbs);
}

static void bn_mod_sub(uint32_t *r, const uint32_t *a, const uint32_t *b, const uint32_t *m, int limbs) {
    if (bn_cmp(a, b, limbs) >= 0) {
        bn_sub(r, a, b, limbs);
    } else {
        uint32_t tmp[BN_MAX_WORDS];
        bn_sub(tmp, m, b, limbs);
        bn_add(r, tmp, a, limbs);
    }
}

static void bn_from_be(uint32_t *out, int limbs, const uint8_t *in, uint32_t in_len) {
    memset(out, 0, (size_t)limbs * 4U);
    int w = 0, shift = 0;
    for (int i = (int)in_len - 1; i >= 0 && w < limbs; i--) {
        out[w] |= ((uint32_t)in[i]) << shift;
        shift += 8;
        if (shift == 32) { shift = 0; w++; }
    }
}

static void bn_to_be(uint8_t *out, uint32_t out_len, const uint32_t *in, int limbs) {
    memset(out, 0, out_len);
    for (uint32_t b = 0; b < out_len; b++) {
        int wi = (int)(b / 4U);
        int sh = (int)((b % 4U) * 8U);
        if (wi < limbs) out[out_len - 1U - b] = (uint8_t)((in[wi] >> sh) & 0xFFU);
    }
}

static uint32_t bn_mont_inv(uint32_t n0) {
    uint32_t x = 1;
    for (int i = 0; i < 5; i++) x = x * (2U - n0 * x);
    return (uint32_t)(0U - x);
}

static void bn_mont_r2(uint32_t *rr, const uint32_t *n, int limbs) {
    memset(rr, 0, (size_t)limbs * 4U);
    rr[0] = 1;
    int total_bits = 2 * limbs * 32;
    for (int b = 0; b < total_bits; b++) {
        bn_mod_add(rr, rr, rr, n, limbs);
    }
}

static void bn_mont_mul(uint32_t *r, const uint32_t *a, const uint32_t *b,
                        const uint32_t *n, uint32_t n0inv, int limbs) {
    uint32_t t[BN_MAX_WORDS + 2];
    memset(t, 0, (size_t)(limbs + 2) * 4U);
    for (int i = 0; i < limbs; i++) {
        uint64_t carry = 0;
        uint32_t ai = a[i];
        for (int j = 0; j < limbs; j++) {
            uint64_t prod = (uint64_t)t[j] + (uint64_t)ai * b[j] + carry;
            t[j] = (uint32_t)prod;
            carry = prod >> 32;
        }
        uint64_t sum = (uint64_t)t[limbs] + carry;
        t[limbs] = (uint32_t)sum;
        t[limbs + 1] = (uint32_t)(sum >> 32);

        uint32_t m = t[0] * n0inv;
        carry = ((uint64_t)t[0] + (uint64_t)m * n[0]) >> 32;
        for (int j = 1; j < limbs; j++) {
            uint64_t p = (uint64_t)t[j] + (uint64_t)m * n[j] + carry;
            t[j - 1] = (uint32_t)p;
            carry = p >> 32;
        }
        sum = (uint64_t)t[limbs] + carry;
        t[limbs - 1] = (uint32_t)sum;
        t[limbs] = t[limbs + 1] + (uint32_t)(sum >> 32);
        t[limbs + 1] = 0;
    }
    if (t[limbs] || bn_cmp(t, n, limbs) >= 0) {
        bn_sub(t, t, n, limbs);
    }
    memcpy(r, t, (size_t)limbs * 4U);
}

static void bn_modexp_u32(uint32_t *out, const uint32_t *base, uint32_t exp,
                          const uint32_t *mod, const uint32_t *rr, uint32_t n0inv, int limbs) {
    uint32_t acc[BN_MAX_WORDS], bx[BN_MAX_WORDS], one[BN_MAX_WORDS];
    memset(one, 0, (size_t)limbs * 4U);
    one[0] = 1;
    bn_mont_mul(acc, one, rr, mod, n0inv, limbs);
    bn_mont_mul(bx, base, rr, mod, n0inv, limbs);

    int top = 31;
    while (top > 0 && ((exp >> top) & 1U) == 0U) top--;
    for (int bit = top; bit >= 0; bit--) {
        bn_mont_mul(acc, acc, acc, mod, n0inv, limbs);
        if ((exp >> bit) & 1U) bn_mont_mul(acc, acc, bx, mod, n0inv, limbs);
    }
    bn_mont_mul(out, acc, one, mod, n0inv, limbs);
}

static void bn_modinv_prime(uint32_t *out, const uint32_t *a, const uint32_t *p,
                            const uint32_t *rr, uint32_t p0inv, int limbs) {
    /* Compute a^(p-2) mod p */
    uint32_t exp[12], two[12], acc[12], ax[12], one[12];
    memset(two, 0, (size_t)limbs * 4U); two[0] = 2;
    memset(one, 0, (size_t)limbs * 4U); one[0] = 1;
    bn_sub(exp, p, two, limbs);
    bn_mont_mul(acc, one, rr, p, p0inv, limbs);
    bn_mont_mul(ax, a, rr, p, p0inv, limbs);

    int top = limbs * 32 - 1;
    while (top > 0 && ((exp[top >> 5] >> (top & 31)) & 1U) == 0U) top--;
    for (int bit = top; bit >= 0; bit--) {
        bn_mont_mul(acc, acc, acc, p, p0inv, limbs);
        if ((exp[bit >> 5] >> (bit & 31)) & 1U) bn_mont_mul(acc, acc, ax, p, p0inv, limbs);
    }
    bn_mont_mul(out, acc, one, p, p0inv, limbs);
}

/* -------------------------------------------------------------------------- */
/* RSA PKCS#1 v1.5 & RSASSA-PSS Signature Verification (<= 4096-bit)          */
/* -------------------------------------------------------------------------- */
enum {
    SIG_NONE = 0,
    SIG_RSA_PKCS1_SHA256,
    SIG_RSA_PKCS1_SHA384,
    SIG_RSA_PKCS1_SHA512,
    SIG_RSA_PSS_SHA256,
    SIG_RSA_PSS_SHA384,
    SIG_ECDSA_SHA256,
    SIG_ECDSA_SHA384,
};

static bool rsa_decrypt_em(const uint8_t *mod_be, uint32_t mod_len, uint32_t e,
                           const uint8_t *sig_be, uint32_t sig_len, uint8_t *em_out) {
    if (!mod_be || !sig_be || mod_len < 64U || mod_len > 512U || (mod_len % 4U) != 0U) return false;
    if (sig_len != mod_len || e < 3U || (mod_be[mod_len - 1U] & 1U) == 0U) return false;

    int limbs = (int)(mod_len / 4U);
    uint32_t *n   = (uint32_t *)kmalloc((size_t)limbs * 4U * 4U);
    if (!n) return false;
    uint32_t *s   = n + limbs;
    uint32_t *rr  = n + limbs * 2;
    uint32_t *m   = n + limbs * 3;

    bn_from_be(n, limbs, mod_be, mod_len);
    bn_from_be(s, limbs, sig_be, sig_len);
    if (bn_cmp(s, n, limbs) >= 0) { kfree(n); return false; }

    uint32_t n0inv = bn_mont_inv(n[0]);
    bn_mont_r2(rr, n, limbs);
    bn_modexp_u32(m, s, e, n, rr, n0inv, limbs);
    bn_to_be(em_out, mod_len, m, limbs);
    kfree(n);
    return true;
}

static bool rsa_verify_pkcs1(const uint8_t *mod_be, uint32_t mod_len, uint32_t e,
                             uint8_t hash_alg, const uint8_t *hash,
                             const uint8_t *sig, uint32_t sig_len) {
    static const uint8_t DI_SHA256[19] = {
        0x30,0x31,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x01,0x05,0x00,0x04,0x20
    };
    static const uint8_t DI_SHA384[19] = {
        0x30,0x41,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x02,0x05,0x00,0x04,0x30
    };
    static const uint8_t DI_SHA512[19] = {
        0x30,0x51,0x30,0x0d,0x06,0x09,0x60,0x86,0x48,0x01,0x65,0x03,0x04,0x02,0x03,0x05,0x00,0x04,0x40
    };
    const uint8_t *di = (hash_alg == 1) ? DI_SHA256 : (hash_alg == 2 ? DI_SHA384 : DI_SHA512);
    uint32_t hlen = (hash_alg == 1) ? 32U : (hash_alg == 2 ? 48U : 64U);

    uint8_t em[512];
    if (!rsa_decrypt_em(mod_be, mod_len, e, sig, sig_len, em)) return false;

    uint32_t tlen = 19U + hlen;
    if (mod_len < tlen + 11U) return false;
    uint32_t ps_len = mod_len - tlen - 3U;

    uint8_t diff = em[0] ^ 0x00U;
    diff |= em[1] ^ 0x01U;
    for (uint32_t i = 0; i < ps_len; i++) diff |= em[2U + i] ^ 0xFFU;
    diff |= em[2U + ps_len] ^ 0x00U;
    for (uint32_t i = 0; i < 19U; i++) diff |= em[3U + ps_len + i] ^ di[i];
    for (uint32_t i = 0; i < hlen; i++) diff |= em[3U + ps_len + 19U + i] ^ hash[i];
    return diff == 0U;
}

static bool rsa_verify_pss(const uint8_t *mod_be, uint32_t mod_len, uint32_t e,
                           uint8_t hash_alg, const uint8_t *mhash,
                           const uint8_t *sig, uint32_t sig_len) {
    uint32_t hlen = (hash_alg == 1) ? 32U : (hash_alg == 2 ? 48U : 64U);
    uint8_t em[512];
    if (!rsa_decrypt_em(mod_be, mod_len, e, sig, sig_len, em)) return false;
    if (mod_len < hlen * 2U + 2U || em[mod_len - 1U] != 0xBCU) return false;

    uint32_t db_len = mod_len - hlen - 1U;
    const uint8_t *masked_db = em;
    const uint8_t *H = em + db_len;

    uint8_t db[512];
    memcpy(db, masked_db, db_len);
    /* MGF1(H, db_len) */
    uint32_t pos = 0, ctr = 0;
    uint8_t ctr_be[4], mgf_blk[64];
    while (pos < db_len) {
        put_be32(ctr_be, ctr++);
        hash_compute(hash_alg, H, hlen, ctr_be, 4, NULL, 0, mgf_blk);
        uint32_t take = (db_len - pos < hlen) ? (db_len - pos) : hlen;
        for (uint32_t i = 0; i < take; i++) db[pos + i] ^= mgf_blk[i];
        pos += take;
    }
    db[0] &= 0x7FU; /* Clear top bit for RSA modBits = 8*mod_len */

    /* Locate 0x01 after leading zeros; verify sLen == hlen (RFC 8446/TLS 1.2) */
    uint32_t pad_len = db_len - hlen - 1U;
    for (uint32_t i = 0; i < pad_len; i++) {
        if (db[i] != 0x00U) return false;
    }
    if (db[pad_len] != 0x01U) return false;

    const uint8_t *salt = db + pad_len + 1U;
    uint8_t zeros[8] = {0,0,0,0,0,0,0,0};
    uint8_t h_prime[64];
    hash_compute(hash_alg, zeros, 8, mhash, hlen, salt, hlen, h_prime);
    return memcmp(H, h_prime, hlen) == 0;
}

/* -------------------------------------------------------------------------- */
/* ECDSA P-256 (secp256r1) & P-384 (secp384r1) Verification                   */
/* -------------------------------------------------------------------------- */
static const uint32_t P256_P[8] = {
    0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0x00000000U,0x00000000U,0x00000000U,0x00000001U,0xFFFFFFFFU
};
static const uint32_t P256_B[8] = {
    0x27D2604BU,0x3BCE3C3EU,0xCC53B0F6U,0x651D06B0U,0x769886BCU,0xB3EBBD55U,0xAA3A93E7U,0x5AC635D8U
};
static const uint32_t P256_GX[8] = {
    0xD898C296U,0xF4A13945U,0x2DEB33A0U,0x77037D81U,0x63A440F2U,0xF8BCE6E5U,0xE12C4247U,0x6B17D1F2U
};
static const uint32_t P256_GY[8] = {
    0x37BF51F5U,0xCBB64068U,0x6B315ECEU,0x2BCE3357U,0x7C0F9E16U,0x8EE7EB4AU,0xFE1A7F9BU,0x4FE342E2U
};
static const uint32_t P256_N[8] = {
    0xFC632551U,0xF3B9CAC2U,0xA7179E84U,0xBCE6FAADU,0xFFFFFFFFU,0xFFFFFFFFU,0x00000000U,0xFFFFFFFFU
};

static const uint32_t P384_P[12] = {
    0xFFFFFFFFU,0x00000000U,0x00000000U,0xFFFFFFFFU,0xFFFFFFFEU,0xFFFFFFFFU,
    0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU
};
static const uint32_t P384_B[12] = {
    0xD3EC2AEFU,0x2A85C8EDU,0x8A2ED19DU,0xC656398DU,0x5013875AU,0x0314088FU,
    0xFE814112U,0x181D9C6EU,0xE3F82D19U,0x988E056BU,0xE23EE7E4U,0xB3312FA7U
};
static const uint32_t P384_GX[12] = {
    0x72760AB7U,0x3A545E38U,0xBF55296CU,0x5502F25DU,0x82542A38U,0x59F741E0U,
    0x8BA79B98U,0x6E1D3B62U,0xF320AD74U,0x8EB1C71EU,0xBE8B0537U,0xAA87CA22U
};
static const uint32_t P384_GY[12] = {
    0x90EA0E5FU,0x7A431D7CU,0x1D7E819DU,0x0A60B1CEU,0xB5F0B8C0U,0xE9DA3113U,
    0x289A147CU,0xF8F41DBDU,0x9292DC29U,0x5D9E98BFU,0x96262C6FU,0x3617DE4AU
};
static const uint32_t P384_N[12] = {
    0xCCC52973U,0xECEC196AU,0x48B0A77AU,0x581A0DB2U,0xF4372DDFU,0xC7634D81U,
    0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU
};

typedef struct {
    int             limbs;
    const uint32_t *p;
    uint32_t        p0inv;
    uint32_t        p_rr[12];
} ec_ctx_t;

typedef struct {
    uint32_t x[12], y[12], z[12];
    bool inf;
} ec_pt_t;

static void ec_dbl(ec_pt_t *R, const ec_pt_t *P, const ec_ctx_t *c) {
    if (P->inf || bn_is_zero(P->y, c->limbs)) { R->inf = true; return; }
    int L = c->limbs;
    const uint32_t *p = c->p;
    uint32_t p0 = c->p0inv;
    uint32_t delta[12], gamma[12], beta[12], alpha[12], t1[12], t2[12];

    bn_mont_mul(delta, P->z, P->z, p, p0, L);
    bn_mont_mul(gamma, P->y, P->y, p, p0, L);
    bn_mont_mul(beta,  P->x, gamma, p, p0, L);
    bn_mod_sub(t1, P->x, delta, p, L);
    bn_mod_add(t2, P->x, delta, p, L);
    bn_mont_mul(alpha, t1, t2, p, p0, L);
    bn_mod_add(t1, alpha, alpha, p, L);
    bn_mod_add(alpha, t1, alpha, p, L); /* 3 * (x - z^2)*(x + z^2) */

    bn_mont_mul(R->x, alpha, alpha, p, p0, L);
    bn_mod_add(t1, beta, beta, p, L);
    bn_mod_add(t1, t1, t1, p, L);
    bn_mod_add(t2, t1, t1, p, L); /* 8*beta */
    bn_mod_sub(R->x, R->x, t2, p, L);

    bn_mod_add(t2, P->y, P->z, p, L);
    bn_mont_mul(t2, t2, t2, p, p0, L);
    bn_mod_sub(t2, t2, gamma, p, L);
    bn_mod_sub(R->z, t2, delta, p, L);

    bn_mod_sub(t1, t1, R->x, p, L); /* 4*beta - X3 */
    bn_mont_mul(R->y, alpha, t1, p, p0, L);
    bn_mont_mul(t1, gamma, gamma, p, p0, L);
    bn_mod_add(t1, t1, t1, p, L);
    bn_mod_add(t1, t1, t1, p, L);
    bn_mod_add(t1, t1, t1, p, L); /* 8*gamma^2 */
    bn_mod_sub(R->y, R->y, t1, p, L);
    R->inf = false;
}

static void ec_add(ec_pt_t *R, const ec_pt_t *P, const ec_pt_t *Q, const ec_ctx_t *c) {
    if (P->inf) { *R = *Q; return; }
    if (Q->inf) { *R = *P; return; }
    int L = c->limbs;
    const uint32_t *p = c->p;
    uint32_t p0 = c->p0inv;
    uint32_t z1z1[12], z2z2[12], u1[12], u2[12], s1[12], s2[12], h[12], i[12], j[12], r[12], v[12], t1[12];

    bn_mont_mul(z1z1, P->z, P->z, p, p0, L);
    bn_mont_mul(z2z2, Q->z, Q->z, p, p0, L);
    bn_mont_mul(u1, P->x, z2z2, p, p0, L);
    bn_mont_mul(u2, Q->x, z1z1, p, p0, L);
    bn_mont_mul(t1, Q->z, z2z2, p, p0, L);
    bn_mont_mul(s1, P->y, t1, p, p0, L);
    bn_mont_mul(t1, P->z, z1z1, p, p0, L);
    bn_mont_mul(s2, Q->y, t1, p, p0, L);

    if (bn_cmp(u1, u2, L) == 0) {
        if (bn_cmp(s1, s2, L) == 0) ec_dbl(R, P, c);
        else R->inf = true;
        return;
    }
    bn_mod_sub(h, u2, u1, p, L);
    bn_mod_add(i, h, h, p, L);
    bn_mont_mul(i, i, i, p, p0, L);
    bn_mont_mul(j, h, i, p, p0, L);
    bn_mod_sub(r, s2, s1, p, L);
    bn_mod_add(r, r, r, p, L);
    bn_mont_mul(v, u1, i, p, p0, L);

    bn_mont_mul(R->x, r, r, p, p0, L);
    bn_mod_sub(R->x, R->x, j, p, L);
    bn_mod_add(t1, v, v, p, L);
    bn_mod_sub(R->x, R->x, t1, p, L);

    bn_mod_sub(t1, v, R->x, p, L);
    bn_mont_mul(R->y, r, t1, p, p0, L);
    bn_mont_mul(t1, s1, j, p, p0, L);
    bn_mod_add(t1, t1, t1, p, L);
    bn_mod_sub(R->y, R->y, t1, p, L);

    bn_mod_add(t1, P->z, Q->z, p, L);
    bn_mont_mul(t1, t1, t1, p, p0, L);
    bn_mod_sub(t1, t1, z1z1, p, L);
    bn_mod_sub(t1, t1, z2z2, p, L);
    bn_mont_mul(R->z, t1, h, p, p0, L);
    R->inf = false;
}

static void ec_mul_aff(ec_pt_t *R, const uint32_t *k, const uint32_t *ax, const uint32_t *ay, const ec_ctx_t *c) {
    ec_pt_t base, acc, tmp;
    int L = c->limbs;
    memset(&base, 0, sizeof(base));
    memset(&acc, 0, sizeof(acc));
    acc.inf = true;

    uint32_t one[12];
    memset(one, 0, sizeof(one)); one[0] = 1;
    bn_mont_mul(base.x, ax, c->p_rr, c->p, c->p0inv, L);
    bn_mont_mul(base.y, ay, c->p_rr, c->p, c->p0inv, L);
    bn_mont_mul(base.z, one, c->p_rr, c->p, c->p0inv, L);
    base.inf = false;

    for (int bit = L * 32 - 1; bit >= 0; bit--) {
        ec_dbl(&tmp, &acc, c);
        acc = tmp;
        if ((k[bit >> 5] >> (bit & 31)) & 1U) {
            ec_add(&tmp, &acc, &base, c);
            acc = tmp;
        }
    }
    *R = acc;
}

static bool der_parse_ecdsa_sig(const uint8_t *sig, uint32_t slen, uint32_t *r, uint32_t *s, int limbs) {
    if (!sig || slen < 8 || sig[0] != 0x30) return false;
    uint32_t pos = 2;
    if (sig[1] & 0x80U) pos = 2U + (sig[1] & 0x7FU);
    if (pos + 2U > slen || sig[pos] != 0x02U) return false;
    uint32_t rl = sig[pos + 1];
    pos += 2U;
    if (pos + rl + 2U > slen) return false;
    const uint8_t *rp = sig + pos;
    while (rl > 0 && *rp == 0) { rp++; rl--; }
    if (rl == 0 || rl > (uint32_t)limbs * 4U) return false;
    bn_from_be(r, limbs, rp, rl);
    pos += sig[pos - 1];

    if (sig[pos] != 0x02U) return false;
    uint32_t sl = sig[pos + 1];
    pos += 2U;
    if (pos + sl > slen) return false;
    const uint8_t *sp = sig + pos;
    while (sl > 0 && *sp == 0) { sp++; sl--; }
    if (sl == 0 || sl > (uint32_t)limbs * 4U) return false;
    bn_from_be(s, limbs, sp, sl);
    return true;
}

static bool ecdsa_verify(bool is_p384, const uint8_t *q_xy,
                         const uint8_t *hash, uint32_t hash_len,
                         const uint8_t *der_sig, uint32_t der_sig_len) {
    int L = is_p384 ? 12 : 8;
    const uint32_t *cp = is_p384 ? P384_P : P256_P;
    const uint32_t *cb = is_p384 ? P384_B : P256_B;
    const uint32_t *gx = is_p384 ? P384_GX : P256_GX;
    const uint32_t *gy = is_p384 ? P384_GY : P256_GY;
    const uint32_t *cn = is_p384 ? P384_N : P256_N;
    uint32_t coord_bytes = (uint32_t)(L * 4);

    uint32_t r[12], s[12], qx[12], qy[12], z[12];
    if (!der_parse_ecdsa_sig(der_sig, der_sig_len, r, s, L)) return false;
    if (bn_is_zero(r, L) || bn_cmp(r, cn, L) >= 0) return false;
    if (bn_is_zero(s, L) || bn_cmp(s, cn, L) >= 0) return false;

    bn_from_be(qx, L, q_xy, coord_bytes);
    bn_from_be(qy, L, q_xy + coord_bytes, coord_bytes);
    if (bn_cmp(qx, cp, L) >= 0 || bn_cmp(qy, cp, L) >= 0) return false;

    uint32_t take = (hash_len > coord_bytes) ? coord_bytes : hash_len;
    bn_from_be(z, L, hash, take);
    if (bn_cmp(z, cn, L) >= 0) bn_sub(z, z, cn, L);

    ec_ctx_t ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.limbs = L;
    ctx.p = cp;
    ctx.p0inv = bn_mont_inv(cp[0]);
    bn_mont_r2(ctx.p_rr, cp, L);

    /* Verify Q is on the curve: y^2 == x^3 - 3*x + b mod p */
    uint32_t lhs[12], rhs[12], xm[12], ym[12], one[12];
    memset(one, 0, sizeof(one)); one[0] = 1;
    bn_mont_mul(xm, qx, ctx.p_rr, cp, ctx.p0inv, L);
    bn_mont_mul(ym, qy, ctx.p_rr, cp, ctx.p0inv, L);
    bn_mont_mul(lhs, ym, ym, cp, ctx.p0inv, L);
    bn_mont_mul(lhs, lhs, one, cp, ctx.p0inv, L);
    bn_mont_mul(rhs, xm, xm, cp, ctx.p0inv, L);
    bn_mont_mul(rhs, rhs, xm, cp, ctx.p0inv, L);
    bn_mont_mul(rhs, rhs, one, cp, ctx.p0inv, L);
    uint32_t tx3[12];
    bn_mod_add(tx3, qx, qx, cp, L);
    bn_mod_add(tx3, tx3, qx, cp, L);
    bn_mod_sub(rhs, rhs, tx3, cp, L);
    bn_mod_add(rhs, rhs, cb, cp, L);
    if (bn_cmp(lhs, rhs, L) != 0) return false;

    /* Compute w = s^(-1) mod n, u1 = z*w mod n, u2 = r*w mod n */
    uint32_t n_rr[12], w[12], wm[12], u1[12], u2[12], zm[12], rm[12];
    uint32_t n0inv = bn_mont_inv(cn[0]);
    bn_mont_r2(n_rr, cn, L);
    bn_modinv_prime(w, s, cn, n_rr, n0inv, L);
    bn_mont_mul(wm, w, n_rr, cn, n0inv, L);
    bn_mont_mul(zm, z, n_rr, cn, n0inv, L);
    bn_mont_mul(rm, r, n_rr, cn, n0inv, L);
    bn_mont_mul(u1, zm, wm, cn, n0inv, L);
    bn_mont_mul(u1, u1, one, cn, n0inv, L);
    bn_mont_mul(u2, rm, wm, cn, n0inv, L);
    bn_mont_mul(u2, u2, one, cn, n0inv, L);

    ec_pt_t p1, p2, sum;
    ec_mul_aff(&p1, u1, gx, gy, &ctx);
    ec_mul_aff(&p2, u2, qx, qy, &ctx);
    ec_add(&sum, &p1, &p2, &ctx);
    if (sum.inf) return false;

    /* Convert sum.Z out of Montgomery form, invert, convert sum.X/Z^2 */
    uint32_t z_std[12], z_inv[12], z_inv_m[12], z_inv2_m[12], rx[12];
    bn_mont_mul(z_std, sum.z, one, cp, ctx.p0inv, L);
    bn_modinv_prime(z_inv, z_std, cp, ctx.p_rr, ctx.p0inv, L);
    bn_mont_mul(z_inv_m, z_inv, ctx.p_rr, cp, ctx.p0inv, L);
    bn_mont_mul(z_inv2_m, z_inv_m, z_inv_m, cp, ctx.p0inv, L);
    bn_mont_mul(rx, sum.x, z_inv2_m, cp, ctx.p0inv, L);
    bn_mont_mul(rx, rx, one, cp, ctx.p0inv, L);
    if (bn_cmp(rx, cn, L) >= 0) bn_sub(rx, rx, cn, L);
    return bn_cmp(rx, r, L) == 0;
}

/* -------------------------------------------------------------------------- */
/* Full ASN.1 DER X.509 Parser, SAN Wildcards, RTC Date & Chain Verification  */
/* -------------------------------------------------------------------------- */
#define X509_MAX_CHAIN 6

typedef struct {
    const uint8_t *tbs;
    uint32_t       tbs_len;
    const uint8_t *issuer_der;
    uint32_t       issuer_der_len;
    const uint8_t *subject_der;
    uint32_t       subject_der_len;
    uint64_t       not_before;
    uint64_t       not_after;
    bool           is_ca;
    bool           host_matched;
    uint8_t        key_type;
    const uint8_t *pub_bytes;
    uint32_t       pub_len;
    uint32_t       rsa_e;
    uint8_t        sig_alg;
    const uint8_t *sig;
    uint32_t       sig_len;
    char           cn[64];
    char           issuer_cn[64];
} x509_cert_t;

static bool der_tlv(const uint8_t *b, uint32_t lim, uint32_t *pos,
                    uint8_t *tag, uint32_t *val_off, uint32_t *val_len, uint32_t *tlv_end) {
    uint32_t p = *pos;
    if (p + 2U > lim) return false;
    *tag = b[p++];
    uint8_t lb = b[p++];
    uint32_t len = 0;
    if (lb & 0x80U) {
        uint8_t nb = (uint8_t)(lb & 0x7FU);
        if (nb == 0 || nb > 3 || p + nb > lim) return false;
        for (uint8_t i = 0; i < nb; i++) len = (len << 8) | b[p++];
    } else {
        len = lb;
    }
    if (p + len > lim) return false;
    *val_off = p;
    *val_len = len;
    *tlv_end = p + len;
    *pos = p + len;
    return true;
}

static uint64_t parse_asn1_time(uint8_t tag, const uint8_t *s, uint32_t len) {
    uint32_t digits[14];
    int n = 0;
    for (uint32_t i = 0; i < len && n < 14; i++) {
        if (s[i] >= '0' && s[i] <= '9') digits[n++] = (uint32_t)(s[i] - '0');
        else break;
    }
    uint64_t year = 0;
    int off = 0;
    if (tag == 0x17U && n >= 10) { /* UTCTime: YYMMDDHHMM[SS]Z */
        uint32_t yy = digits[0] * 10U + digits[1];
        year = (yy >= 50U) ? (1900ULL + yy) : (2000ULL + yy);
        off = 2;
    } else if (tag == 0x18U && n >= 12) { /* GeneralizedTime: YYYYMMDDHHMM[SS]Z */
        year = (uint64_t)(digits[0] * 1000U + digits[1] * 100U + digits[2] * 10U + digits[3]);
        off = 4;
    } else {
        return 0ULL;
    }
    uint64_t v = year;
    for (int k = 0; k < 5; k++) {
        uint32_t pair = (off + 1 < n) ? (digits[off] * 10U + digits[off + 1]) : 0U;
        v = v * 100ULL + pair;
        off += 2;
    }
    return v;
}

static bool host_match_pattern(const char *pattern, uint32_t plen, const char *host) {
    uint32_t hlen = (uint32_t)k_strlen(host);
    if (plen == 0 || hlen == 0) return false;
    if (plen >= 2 && pattern[0] == '*' && pattern[1] == '.') {
        const char *suf = pattern + 1; /* starts at '.' */
        uint32_t slen = plen - 1U;
        if (hlen <= slen) return false;
        const char *h_dot = k_strchr(host, '.');
        if (!h_dot) return false;
        uint32_t prefix_len = (uint32_t)(h_dot - host);
        if (prefix_len == 0 || hlen - prefix_len != slen) return false;
        for (uint32_t i = 0; i < slen; i++) {
            if (k_tolower(h_dot[i]) != k_tolower(suf[i])) return false;
        }
        return true;
    }
    if (plen != hlen) return false;
    for (uint32_t i = 0; i < plen; i++) {
        if (k_tolower(pattern[i]) != k_tolower(host[i])) return false;
    }
    return true;
}

static void extract_dn_cn(const uint8_t *dn, uint32_t len, char *out, uint32_t cap) {
    out[0] = '\0';
    for (uint32_t i = 0; i + 7 < len; i++) {
        if (dn[i] == 0x06U && dn[i + 1] == 0x03U &&
            dn[i + 2] == 0x55U && dn[i + 3] == 0x04U &&
            (dn[i + 4] == 0x03U || (dn[i + 4] == 0x0AU && !out[0]))) {
            uint8_t tag = dn[i + 5];
            uint8_t sl = dn[i + 6];
            if ((tag == 0x0CU || tag == 0x13U || tag == 0x16U) && sl > 0 && i + 7U + sl <= len) {
                uint32_t take = (sl < cap - 1U) ? sl : (cap - 1U);
                for (uint32_t k = 0; k < take; k++) {
                    uint8_t c = dn[i + 7U + k];
                    out[k] = (c >= 32 && c <= 126) ? (char)c : '?';
                }
                out[take] = '\0';
                if (dn[i + 4] == 0x03U) return;
            }
        }
    }
}

static uint8_t parse_sigalg_oid(const uint8_t *oid, uint32_t olen) {
    static const uint8_t OID_RSA_256[9] = { 0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x0B };
    static const uint8_t OID_RSA_384[9] = { 0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x0C };
    static const uint8_t OID_RSA_512[9] = { 0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x0D };
    static const uint8_t OID_EC_256[8]  = { 0x2A,0x86,0x48,0xCE,0x3D,0x04,0x03,0x02 };
    static const uint8_t OID_EC_384[8]  = { 0x2A,0x86,0x48,0xCE,0x3D,0x04,0x03,0x03 };
    if (olen == 9) {
        if (memcmp(oid, OID_RSA_256, 9) == 0) return SIG_RSA_PKCS1_SHA256;
        if (memcmp(oid, OID_RSA_384, 9) == 0) return SIG_RSA_PKCS1_SHA384;
        if (memcmp(oid, OID_RSA_512, 9) == 0) return SIG_RSA_PKCS1_SHA512;
    } else if (olen == 8) {
        if (memcmp(oid, OID_EC_256, 8) == 0) return SIG_ECDSA_SHA256;
        if (memcmp(oid, OID_EC_384, 8) == 0) return SIG_ECDSA_SHA384;
    }
    return SIG_NONE;
}

static bool parse_x509_cert(const uint8_t *der, uint32_t der_len, const char *host, x509_cert_t *c) {
    memset(c, 0, sizeof(*c));
    uint32_t pos = 0, vo = 0, vl = 0, ce = 0;
    uint8_t tag = 0;
    if (!der_tlv(der, der_len, &pos, &tag, &vo, &vl, &ce) || tag != 0x30U) return false;

    uint32_t cp = vo;
    uint32_t tbs_start = cp, tbs_vo = 0, tbs_vl = 0, tbs_end = 0;
    if (!der_tlv(der, ce, &cp, &tag, &tbs_vo, &tbs_vl, &tbs_end) || tag != 0x30U) return false;
    c->tbs = der + tbs_start;
    c->tbs_len = tbs_end - tbs_start;

    /* Walk TBSCertificate children */
    uint32_t tp = tbs_vo;
    uint32_t f_vo = 0, f_vl = 0, f_end = 0;
    if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end)) return false;
    if (tag == 0xA0U) { /* optional [0] version was present */
        /* Read serialNumber (tag 0x02) */
        if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end)) return false;
    }
    /* At this point, serialNumber was read. Now read and skip signature AlgID (tag 0x30): */
    if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end)) return false;

    /* issuer Name (keep complete DER TLV for exact canonical comparison) */
    uint32_t iss_start = tp;
    if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end) || tag != 0x30U) return false;
    c->issuer_der = der + iss_start;
    c->issuer_der_len = f_end - iss_start;
    extract_dn_cn(der + f_vo, f_vl, c->issuer_cn, sizeof(c->issuer_cn));

    /* validity SEQUENCE { notBefore, notAfter } */
    if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end) || tag != 0x30U) return false;
    {
        uint32_t vp = f_vo, t1_vo, t1_vl, t1_end, t2_vo, t2_vl, t2_end;
        uint8_t t1, t2;
        if (!der_tlv(der, f_end, &vp, &t1, &t1_vo, &t1_vl, &t1_end)) return false;
        if (!der_tlv(der, f_end, &vp, &t2, &t2_vo, &t2_vl, &t2_end)) return false;
        c->not_before = parse_asn1_time(t1, der + t1_vo, t1_vl);
        c->not_after  = parse_asn1_time(t2, der + t2_vo, t2_vl);
    }

    /* subject Name */
    uint32_t sub_start = tp;
    if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end) || tag != 0x30U) return false;
    c->subject_der = der + sub_start;
    c->subject_der_len = f_end - sub_start;
    extract_dn_cn(der + f_vo, f_vl, c->cn, sizeof(c->cn));

    /* subjectPublicKeyInfo SEQUENCE */
    if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end) || tag != 0x30U) return false;
    {
        uint32_t sp = f_vo, alg_vo, alg_vl, alg_end, pk_vo, pk_vl, pk_end;
        if (!der_tlv(der, f_end, &sp, &tag, &alg_vo, &alg_vl, &alg_end) || tag != 0x30U) return false;
        if (!der_tlv(der, f_end, &sp, &tag, &pk_vo, &pk_vl, &pk_end) || tag != 0x03U || pk_vl < 2U) return false;

        uint32_t ap = alg_vo, oid_vo, oid_vl, oid_end;
        if (!der_tlv(der, alg_end, &ap, &tag, &oid_vo, &oid_vl, &oid_end) || tag != 0x06U) return false;
        const uint8_t *pk_raw = der + pk_vo + 1U;
        uint32_t pk_raw_len = pk_vl - 1U;

        static const uint8_t OID_RSA[9] = { 0x2A,0x86,0x48,0x86,0xF7,0x0D,0x01,0x01,0x01 };
        static const uint8_t OID_EC[7]  = { 0x2A,0x86,0x48,0xCE,0x3D,0x02,0x01 };
        static const uint8_t OID_P256[8] = { 0x2A,0x86,0x48,0xCE,0x3D,0x03,0x01,0x07 };
        static const uint8_t OID_P384[5] = { 0x2B,0x81,0x04,0x00,0x22 };

        if (oid_vl == 9 && memcmp(der + oid_vo, OID_RSA, 9) == 0) {
            uint32_t rp = 0, rvo, rvl, rce, nvo, nvl, nce, evo, evl, ece;
            if (!der_tlv(pk_raw, pk_raw_len, &rp, &tag, &rvo, &rvl, &rce) || tag != 0x30U) return false;
            uint32_t ip = rvo;
            if (!der_tlv(pk_raw, rce, &ip, &tag, &nvo, &nvl, &nce) || tag != 0x02U) return false;
            if (!der_tlv(pk_raw, rce, &ip, &tag, &evo, &evl, &ece) || tag != 0x02U) return false;
            const uint8_t *modp = pk_raw + nvo;
            while (nvl > 0 && *modp == 0) { modp++; nvl--; }
            c->key_type = ROOT_KEY_RSA;
            c->pub_bytes = modp;
            c->pub_len = nvl;
            uint32_t ev = 0;
            for (uint32_t k = 0; k < evl && k < 4U; k++) ev = (ev << 8) | pk_raw[evo + k];
            c->rsa_e = ev;
        } else if (oid_vl == 7 && memcmp(der + oid_vo, OID_EC, 7) == 0) {
            uint32_t co_vo, co_vl, co_end;
            if (!der_tlv(der, alg_end, &ap, &tag, &co_vo, &co_vl, &co_end) || tag != 0x06U) return false;
            if (pk_raw[0] != 0x04U) return false;
            if (co_vl == 8 && memcmp(der + co_vo, OID_P256, 8) == 0 && pk_raw_len == 65U) {
                c->key_type = ROOT_KEY_EC_P256;
                c->pub_bytes = pk_raw + 1U;
                c->pub_len = 64U;
            } else if (co_vl == 5 && memcmp(der + co_vo, OID_P384, 5) == 0 && pk_raw_len == 97U) {
                c->key_type = ROOT_KEY_EC_P384;
                c->pub_bytes = pk_raw + 1U;
                c->pub_len = 96U;
            }
        }
    }

    /* Extensions [3] EXPLICIT SEQUENCE (optional) for BasicConstraints & SAN */
    bool has_san = false;
    while (tp < tbs_end) {
        if (!der_tlv(der, tbs_end, &tp, &tag, &f_vo, &f_vl, &f_end)) break;
        if (tag == 0xA3U) {
            uint32_t ep = f_vo, sq_vo, sq_vl, sq_end;
            if (!der_tlv(der, f_end, &ep, &tag, &sq_vo, &sq_vl, &sq_end) || tag != 0x30U) break;
            uint32_t xp = sq_vo;
            while (xp < sq_end) {
                uint32_t xvo, xvl, xend;
                if (!der_tlv(der, sq_end, &xp, &tag, &xvo, &xvl, &xend) || tag != 0x30U) break;
                uint32_t yp = xvo, ovo, ovl, oend;
                if (!der_tlv(der, xend, &yp, &tag, &ovo, &ovl, &oend) || tag != 0x06U) continue;
                uint32_t bvo, bvl, bend;
                if (!der_tlv(der, xend, &yp, &tag, &bvo, &bvl, &bend)) continue;
                if (tag == 0x01U) { /* critical BOOLEAN */
                    if (!der_tlv(der, xend, &yp, &tag, &bvo, &bvl, &bend)) continue;
                }
                if (tag != 0x04U) continue;
                /* OID 2.5.29.19 = BasicConstraints (55 1D 13) */
                if (ovl == 3 && der[ovo] == 0x55U && der[ovo + 1] == 0x1DU && der[ovo + 2] == 0x13U) {
                    uint32_t bp = bvo, bc_vo, bc_vl, bc_end;
                    uint8_t btag = 0;
                    if (der_tlv(der, bend, &bp, &btag, &bc_vo, &bc_vl, &bc_end) && btag == 0x30U && bc_vl >= 3U) {
                        if (der[bc_vo] == 0x01U && der[bc_vo + 1] == 0x01U && der[bc_vo + 2] != 0) {
                            c->is_ca = true;
                        }
                    }
                }
                /* OID 2.5.29.17 = SubjectAltName (55 1D 11) */
                if (ovl == 3 && der[ovo] == 0x55U && der[ovo + 1] == 0x1DU && der[ovo + 2] == 0x11U) {
                    has_san = true;
                    uint32_t sp = bvo, san_vo, san_vl, san_end;
                    uint8_t stag = 0;
                    if (der_tlv(der, bend, &sp, &stag, &san_vo, &san_vl, &san_end) && stag == 0x30U) {
                        uint32_t np = san_vo;
                        while (np < san_end) {
                            uint32_t nvo, nvl, nend;
                            uint8_t ntag = 0;
                            if (!der_tlv(der, san_end, &np, &ntag, &nvo, &nvl, &nend)) break;
                            if (ntag == 0x82U && host && host_match_pattern((const char *)(der + nvo), nvl, host)) {
                                c->host_matched = true;
                            } else if (ntag == 0x87U && nvl == 4U && host) {
                                uint32_t qip = 0;
                                if (k_parse_ip(host, &qip) && memcmp(&qip, der + nvo, 4) == 0) {
                                    c->host_matched = true;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if (!has_san && !c->host_matched && host && c->cn[0]) {
        c->host_matched = host_match_pattern(c->cn, (uint32_t)k_strlen(c->cn), host);
    }

    /* Outer signatureAlgorithm SEQUENCE + signatureValue BIT STRING */
    uint32_t sa_vo, sa_vl, sa_end, sv_vo, sv_vl, sv_end;
    if (!der_tlv(der, ce, &cp, &tag, &sa_vo, &sa_vl, &sa_end) || tag != 0x30U) return false;
    {
        uint32_t ap = sa_vo, ovo, ovl, oend;
        if (!der_tlv(der, sa_end, &ap, &tag, &ovo, &ovl, &oend) || tag != 0x06U) return false;
        c->sig_alg = parse_sigalg_oid(der + ovo, ovl);
    }
    if (!der_tlv(der, ce, &cp, &tag, &sv_vo, &sv_vl, &sv_end) || tag != 0x03U || sv_vl < 2U) return false;
    c->sig = der + sv_vo + 1U;
    c->sig_len = sv_vl - 1U;
    return true;
}

static bool verify_sig_by_key(uint8_t key_type, const uint8_t *pub, uint32_t pub_len, uint32_t rsa_e,
                              uint8_t sig_alg, const uint8_t *msg1, uint32_t len1,
                              const uint8_t *msg2, uint32_t len2,
                              const uint8_t *msg3, uint32_t len3,
                              const uint8_t *sig, uint32_t sig_len) {
    uint8_t hash[64];
    uint8_t halg = 1;
    if (sig_alg == SIG_RSA_PKCS1_SHA384 || sig_alg == SIG_RSA_PSS_SHA384 || sig_alg == SIG_ECDSA_SHA384) halg = 2;
    else if (sig_alg == SIG_RSA_PKCS1_SHA512) halg = 3;
    else if (sig_alg == SIG_RSA_PKCS1_SHA256 || sig_alg == SIG_RSA_PSS_SHA256 || sig_alg == SIG_ECDSA_SHA256) halg = 1;
    else return false;

    hash_compute(halg, msg1, len1, msg2, len2, msg3, len3, hash);
    uint32_t hlen = (halg == 1) ? 32U : (halg == 2 ? 48U : 64U);

    if (key_type == ROOT_KEY_RSA) {
        if (sig_alg == SIG_RSA_PKCS1_SHA256 || sig_alg == SIG_RSA_PKCS1_SHA384 || sig_alg == SIG_RSA_PKCS1_SHA512) {
            return rsa_verify_pkcs1(pub, pub_len, rsa_e, halg, hash, sig, sig_len);
        }
        if (sig_alg == SIG_RSA_PSS_SHA256 || sig_alg == SIG_RSA_PSS_SHA384) {
            return rsa_verify_pss(pub, pub_len, rsa_e, halg, hash, sig, sig_len);
        }
        return false;
    }
    if (key_type == ROOT_KEY_EC_P256 && (sig_alg == SIG_ECDSA_SHA256 || sig_alg == SIG_ECDSA_SHA384)) {
        return ecdsa_verify(false, pub, hash, hlen, sig, sig_len);
    }
    if (key_type == ROOT_KEY_EC_P384 && (sig_alg == SIG_ECDSA_SHA256 || sig_alg == SIG_ECDSA_SHA384)) {
        return ecdsa_verify(true, pub, hash, hlen, sig, sig_len);
    }
    return false;
}

static bool cert_dates_ok(const x509_cert_t *c, bool *exact_rtc_ok) {
    rtc_time_t rt;
    rtc_read(&rt);
    if (c->not_before == 0 || c->not_after == 0 || c->not_before > c->not_after) {
        *exact_rtc_ok = false;
        return false;
    }
    if (rt.year >= 2024U) {
        uint64_t now_ts = (uint64_t)rt.year * 10000000000ULL +
                          (uint64_t)rt.month * 100000000ULL +
                          (uint64_t)rt.day * 1000000ULL +
                          (uint64_t)rt.hour * 10000ULL +
                          (uint64_t)rt.min * 100ULL +
                          (uint64_t)rt.sec;
        if (now_ts >= c->not_before) {
            bool ok = (now_ts <= c->not_after);
            *exact_rtc_ok = ok;
            return ok;
        }
    }
    *exact_rtc_ok = false;
    return c->not_after >= 20250101000000ULL;
}

static bool tls_verify_cert_and_ske(const uint8_t *cert_msg, uint32_t cert_msg_len,
                                    const char *host,
                                    const uint8_t *crand, const uint8_t *srand,
                                    const uint8_t *ske_params, uint16_t ske_hash_sig,
                                    const uint8_t *ske_sig, uint16_t ske_sig_len) {
    if (!cert_msg || cert_msg_len < 6U) {
        tls_set_err("Certificado X.509 ausente do servidor.");
        return false;
    }
    uint32_t list_len = get_be24(cert_msg);
    if (3U + list_len > cert_msg_len) list_len = cert_msg_len - 3U;

    x509_cert_t chain[X509_MAX_CHAIN];
    int count = 0;
    uint32_t pos = 3U;
    while (pos + 3U <= 3U + list_len && count < X509_MAX_CHAIN) {
        uint32_t clen = get_be24(cert_msg + pos);
        pos += 3U;
        if (pos + clen > 3U + list_len) break;
        if (!parse_x509_cert(cert_msg + pos, clen, count == 0 ? host : NULL, &chain[count])) {
            tls_set_err("Certificado X.509 malformado (ASN.1 DER).");
            return false;
        }
        count++;
        pos += clen;
    }
    if (count == 0) {
        tls_set_err("Cadeia de certificados vazia.");
        return false;
    }

    const x509_cert_t *leaf = &chain[0];
    k_strncpy(g_tls_info.cert_cn, leaf->cn[0] ? leaf->cn : host, sizeof(g_tls_info.cert_cn));
    k_strncpy(g_tls_info.cert_issuer, leaf->issuer_cn, sizeof(g_tls_info.cert_issuer));
    g_tls_info.host_matched = leaf->host_matched;

    if (!leaf->host_matched) {
        tls_set_err("Certificado TLS nao corresponde ao dominio (SAN/CN)!");
        return false;
    }

    bool leaf_rtc_ok = false;
    if (!cert_dates_ok(leaf, &leaf_rtc_ok)) {
        tls_set_err("Certificado TLS expirado ou data invalida!");
        return false;
    }
    g_tls_info.date_valid = leaf_rtc_ok;

    /* 1. Verify ServerKeyExchange signature using leaf certificate public key */
    uint8_t ske_alg = SIG_NONE;
    if (ske_hash_sig == 0x0401U) ske_alg = SIG_RSA_PKCS1_SHA256;
    else if (ske_hash_sig == 0x0501U) ske_alg = SIG_RSA_PKCS1_SHA384;
    else if (ske_hash_sig == 0x0601U) ske_alg = SIG_RSA_PKCS1_SHA512;
    else if (ske_hash_sig == 0x0804U) ske_alg = SIG_RSA_PSS_SHA256;
    else if (ske_hash_sig == 0x0805U) ske_alg = SIG_RSA_PSS_SHA384;
    else if (ske_hash_sig == 0x0403U) ske_alg = SIG_ECDSA_SHA256;
    else if (ske_hash_sig == 0x0503U) ske_alg = SIG_ECDSA_SHA384;

    if (ske_alg == SIG_NONE ||
        !verify_sig_by_key(leaf->key_type, leaf->pub_bytes, leaf->pub_len, leaf->rsa_e,
                           ske_alg, crand, 32, srand, 32, ske_params, 36, ske_sig, ske_sig_len)) {
        tls_set_err("Assinatura ServerKeyExchange invalida!");
        return false;
    }
    g_tls_info.ske_verified = true;

    /* 2. Verify certificate chain up to an embedded trusted Root CA */
    int cur_idx = 0;
    bool trusted = false;
    for (int hop = 0; hop < count; hop++) {
        const x509_cert_t *cur = &chain[cur_idx];
        bool dummy_rtc = false;
        if (hop > 0 && !cert_dates_ok(cur, &dummy_rtc)) {
            tls_set_err("Certificado intermediario expirado!");
            return false;
        }

        /* First check if cur's issuer is one of our embedded Root CAs */
        uint8_t iss_hash[32];
        sha256_once(cur->issuer_der, cur->issuer_der_len, iss_hash);
        for (int r = 0; r < TLS_ROOT_CA_COUNT; r++) {
            const tls_root_ca_t *root = &TLS_ROOT_CAS[r];
            if (memcmp(iss_hash, root->subj_sha256, 32) == 0) {
                if (verify_sig_by_key(root->key_type,
                                      TLS_ROOT_KEY_POOL + root->key_off, root->key_len, 65537U,
                                      cur->sig_alg, cur->tbs, cur->tbs_len, NULL, 0, NULL, 0,
                                      cur->sig, cur->sig_len)) {
                    k_strncpy(g_tls_info.root_ca_name, root->name, sizeof(g_tls_info.root_ca_name));
                    trusted = true;
                    break;
                }
            }
        }
        if (trusted) break;

        /* Otherwise locate signing intermediate in chain[] */
        int next_idx = -1;
        for (int k = 0; k < count; k++) {
            if (k == cur_idx) continue;
            if (chain[k].is_ca &&
                chain[k].subject_der_len == cur->issuer_der_len &&
                memcmp(chain[k].subject_der, cur->issuer_der, cur->issuer_der_len) == 0) {
                if (verify_sig_by_key(chain[k].key_type,
                                      chain[k].pub_bytes, chain[k].pub_len, chain[k].rsa_e,
                                      cur->sig_alg, cur->tbs, cur->tbs_len, NULL, 0, NULL, 0,
                                      cur->sig, cur->sig_len)) {
                    next_idx = k;
                    break;
                }
            }
        }
        if (next_idx < 0) break;
        cur_idx = next_idx;
    }

    if (!trusted) {
        tls_set_err("Cadeia CA nao confiavel / emissor raiz desconhecido!");
        return false;
    }
    g_tls_info.verified_chain = true;
    return true;
}

/* -------------------------------------------------------------------------- */
/* TLS 1.2 Record Layer & Handshake (Dynamic Heap Buffers = 0 bytes .bss)     */
/* -------------------------------------------------------------------------- */
#define TLS_CT_CCS       20
#define TLS_CT_ALERT     21
#define TLS_CT_HANDSHAKE 22
#define TLS_CT_APPDATA   23

#define TLS_HS_CLIENT_HELLO  1
#define TLS_HS_SERVER_HELLO  2
#define TLS_HS_CERTIFICATE   11
#define TLS_HS_SERVER_KE     12
#define TLS_HS_SERVER_DONE   14
#define TLS_HS_CLIENT_KE     16
#define TLS_HS_FINISHED      20

#define TLS_CS_ECDHE_RSA_AES128_GCM_SHA256   0xC02FU
#define TLS_CS_ECDHE_ECDSA_AES128_GCM_SHA256 0xC02BU
#define TLS_REC_CAP 18432U
#define TLS_HS_CAP  49152U

typedef struct {
    bool         enc_tx;
    bool         enc_rx;
    uint8_t      c_key[16];
    uint8_t      s_key[16];
    uint8_t      c_iv[4];
    uint8_t      s_iv[4];
    uint64_t     c_seq;
    uint64_t     s_seq;
    uint8_t      client_random[32];
    uint8_t      server_random[32];
    uint8_t      master_secret[48];
    uint16_t     cipher_suite;
    sha256_ctx_t hs_hash;
    uint8_t     *rec_buf;
    uint8_t     *pt_buf;
} tls_conn_t;

static tls_conn_t g_tc;

static bool tcp_read_exact(uint8_t *dst, uint32_t need, uint32_t timeout_ms) {
    uint32_t got = 0;
    uint32_t t0 = timer_get_ms();
    while (got < need) {
        if ((timer_get_ms() - t0) >= timeout_ms) return false;
        int n = net_tcp_recv(dst + got, need - got, 800);
        if (n > 0) {
            got += (uint32_t)n;
            t0 = timer_get_ms();
        } else if (n == 0 || n == -1) {
            return false;
        }
    }
    return true;
}

static bool tls_send_record(uint8_t ctype, const uint8_t *payload, uint16_t len) {
    uint8_t hdr[5];
    hdr[0] = ctype;
    hdr[1] = 0x03;
    hdr[2] = 0x03;
    put_be16(hdr + 3, len);
    if (!net_tcp_send(hdr, 5)) return false;
    if (len > 0 && !net_tcp_send(payload, len)) return false;
    return true;
}

static int tls_recv_record(uint8_t *out_ctype, uint8_t *out_buf, uint32_t max_len, uint32_t timeout_ms) {
    uint8_t hdr[5];
    if (!tcp_read_exact(hdr, 5, timeout_ms)) return -1;
    uint8_t ct = hdr[0];
    uint16_t rlen = get_be16(hdr + 3);
    if (rlen > max_len) return -1;
    if (rlen > 0 && !tcp_read_exact(out_buf, rlen, timeout_ms)) return -1;
    *out_ctype = ct;
    return (int)rlen;
}

static bool tls_send_encrypted(uint8_t ctype, const uint8_t *pt, uint16_t pt_len) {
    uint8_t nonce[12];
    uint8_t aad[13];
    uint8_t rec[1600];
    if ((uint32_t)pt_len + 24 > sizeof(rec)) return false;

    memcpy(nonce, g_tc.c_iv, 4);
    put_be64(nonce + 4, g_tc.c_seq);

    put_be64(aad, g_tc.c_seq);
    aad[8] = ctype;
    aad[9] = 0x03;
    aad[10] = 0x03;
    put_be16(aad + 11, pt_len);

    memcpy(rec, nonce + 4, 8);
    uint8_t tag[16];
    aes128_gcm_crypt(g_tc.c_key, nonce, aad, 13, pt, pt_len, rec + 8, tag, true);
    memcpy(rec + 8 + pt_len, tag, 16);
    g_tc.c_seq++;
    return tls_send_record(ctype, rec, (uint16_t)(8 + pt_len + 16));
}

static int tls_recv_encrypted(uint8_t *out_ctype, uint8_t *out_pt, uint32_t max_pt, uint32_t timeout_ms) {
    uint8_t ct = 0;
    int rlen = tls_recv_record(&ct, g_tc.rec_buf, TLS_REC_CAP, timeout_ms);
    if (rlen < 24) return -1;
    uint32_t ct_len = (uint32_t)(rlen - 24);
    if (ct_len > max_pt) ct_len = max_pt;

    uint8_t nonce[12];
    uint8_t aad[13];
    uint8_t tag_calc[16];
    memcpy(nonce, g_tc.s_iv, 4);
    memcpy(nonce + 4, g_tc.rec_buf, 8);

    put_be64(aad, g_tc.s_seq);
    aad[8] = ct;
    aad[9] = 0x03;
    aad[10] = 0x03;
    put_be16(aad + 11, (uint16_t)(rlen - 24));

    aes128_gcm_crypt(g_tc.s_key, nonce, aad, 13, g_tc.rec_buf + 8, (uint32_t)(rlen - 24),
                     out_pt, tag_calc, false);
    uint8_t diff = 0;
    const uint8_t *tag_rx = g_tc.rec_buf + 8 + (rlen - 24);
    for (int i = 0; i < 16; i++) diff |= (uint8_t)(tag_calc[i] ^ tag_rx[i]);
    if (diff != 0) return -1;

    g_tc.s_seq++;
    *out_ctype = ct;
    return (int)ct_len;
}

static bool tls_send_client_hello(const char *host) {
    uint8_t msg[320];
    uint32_t p = 0;
    msg[p++] = TLS_HS_CLIENT_HELLO;
    msg[p++] = 0; msg[p++] = 0; msg[p++] = 0;
    msg[p++] = 0x03; msg[p++] = 0x03;
    tls_random(g_tc.client_random, 32);
    memcpy(msg + p, g_tc.client_random, 32);
    p += 32;
    msg[p++] = 0;

    put_be16(msg + p, 4); p += 2;
    put_be16(msg + p, (uint16_t)TLS_CS_ECDHE_RSA_AES128_GCM_SHA256); p += 2;
    put_be16(msg + p, (uint16_t)TLS_CS_ECDHE_ECDSA_AES128_GCM_SHA256); p += 2;

    msg[p++] = 1; msg[p++] = 0;

    uint32_t ext_len_pos = p;
    p += 2;

    uint32_t hlen = (uint32_t)k_strlen(host);
    if (hlen > 0 && hlen < 128) {
        put_be16(msg + p, 0x0000); p += 2;
        put_be16(msg + p, (uint16_t)(hlen + 5)); p += 2;
        put_be16(msg + p, (uint16_t)(hlen + 3)); p += 2;
        msg[p++] = 0x00;
        put_be16(msg + p, (uint16_t)hlen); p += 2;
        memcpy(msg + p, host, hlen); p += hlen;
    }

    put_be16(msg + p, 0x000A); p += 2;
    put_be16(msg + p, 4); p += 2;
    put_be16(msg + p, 2); p += 2;
    put_be16(msg + p, 0x001D); p += 2; /* x25519 */

    put_be16(msg + p, 0x000B); p += 2;
    put_be16(msg + p, 2); p += 2;
    msg[p++] = 1; msg[p++] = 0;

    /* signature_algorithms */
    put_be16(msg + p, 0x000D); p += 2;
    put_be16(msg + p, 14); p += 2;
    put_be16(msg + p, 12); p += 2;
    put_be16(msg + p, 0x0403); p += 2; /* ecdsa_secp256r1_sha256 */
    put_be16(msg + p, 0x0503); p += 2; /* ecdsa_secp384r1_sha384 */
    put_be16(msg + p, 0x0804); p += 2; /* rsa_pss_rsae_sha256 */
    put_be16(msg + p, 0x0805); p += 2; /* rsa_pss_rsae_sha384 */
    put_be16(msg + p, 0x0401); p += 2; /* rsa_pkcs1_sha256 */
    put_be16(msg + p, 0x0501); p += 2; /* rsa_pkcs1_sha384 */

    put_be16(msg + ext_len_pos, (uint16_t)(p - ext_len_pos - 2));
    put_be24(msg + 1, p - 4);

    sha256_update(&g_tc.hs_hash, msg, p);
    return tls_send_record(TLS_CT_HANDSHAKE, msg, (uint16_t)p);
}

/* -------------------------------------------------------------------------- */
/* Public HTTPS GET Entry Point                                               */
/* -------------------------------------------------------------------------- */
bool tls_https_download(const char *host, uint16_t port, const char *path,
                        uint8_t *out_buf, uint32_t max_len,
                        uint32_t *out_len, int *out_status,
                        bool strip_headers, bool verbose) {
    tls_reset_info();
    memset(&g_tc, 0, sizeof(g_tc));
    sha256_init(&g_tc.hs_hash);

    g_tc.rec_buf = (uint8_t *)kmalloc(TLS_REC_CAP);
    g_tc.pt_buf  = (uint8_t *)kmalloc(TLS_REC_CAP);
    uint8_t *hs_stream = (uint8_t *)kmalloc(TLS_HS_CAP);
    uint8_t *cert_msg = NULL;
    uint32_t cert_msg_len = 0;
    uint8_t *ske_sig = NULL;
    uint16_t ske_sig_len = 0;
    uint16_t ske_hash_sig = 0;
    uint8_t  ske_params[36];

    if (!g_tc.rec_buf || !g_tc.pt_buf || !hs_stream) {
        if (g_tc.rec_buf) kfree(g_tc.rec_buf);
        if (g_tc.pt_buf) kfree(g_tc.pt_buf);
        if (hs_stream) kfree(hs_stream);
        tls_set_err("Heap insuficiente para buffers TLS.");
        return false;
    }

    uint32_t ip = 0;
    if (!net_dns_resolve(host, &ip, verbose)) {
        tls_set_err("DNS falhou para host HTTPS.");
        goto fail_no_close;
    }

    if (!net_tcp_open(ip, port)) {
        tls_set_err(net_get_last_tcp_err());
        goto fail_no_close;
    }

    if (!tls_send_client_hello(host)) {
        tls_set_err("Falha ao enviar ClientHello TLS 1.2.");
        goto fail;
    }

    uint32_t hs_pos = 0;
    bool got_sh = false, got_ske = false, got_done = false;
    uint8_t peer_x25519[32];
    memset(peer_x25519, 0, 32);

    while (!got_done) {
        uint8_t ct = 0;
        int rlen = tls_recv_record(&ct, g_tc.rec_buf, TLS_REC_CAP, 7000);
        if (rlen <= 0) {
            tls_set_err("Timeout/erro no handshake TLS 1.2.");
            goto fail;
        }
        if (ct == TLS_CT_ALERT) {
            tls_set_err("Servidor rejeitou TLS 1.2 (Alerta).");
            goto fail;
        }
        if (ct != TLS_CT_HANDSHAKE) continue;

        if (hs_pos + (uint32_t)rlen > TLS_HS_CAP) {
            tls_set_err("Cadeia handshake TLS excedeu 48KB.");
            goto fail;
        }
        memcpy(hs_stream + hs_pos, g_tc.rec_buf, (uint32_t)rlen);
        hs_pos += (uint32_t)rlen;

        uint32_t off = 0;
        while (off + 4 <= hs_pos) {
            uint8_t htype = hs_stream[off];
            uint32_t mlen = get_be24(hs_stream + off + 1);
            if (off + 4 + mlen > hs_pos) break;

            const uint8_t *m = hs_stream + off + 4;
            sha256_update(&g_tc.hs_hash, hs_stream + off, 4 + mlen);

            if (htype == TLS_HS_SERVER_HELLO && mlen >= 38) {
                uint16_t sver = get_be16(m);
                if (sver != 0x0303) {
                    tls_set_err("Servidor nao aceitou TLS 1.2.");
                    goto fail;
                }
                memcpy(g_tc.server_random, m + 2, 32);
                uint8_t sid_len = m[34];
                if (35U + sid_len + 2U <= mlen) {
                    g_tc.cipher_suite = get_be16(m + 35 + sid_len);
                }
                if (g_tc.cipher_suite != TLS_CS_ECDHE_RSA_AES128_GCM_SHA256 &&
                    g_tc.cipher_suite != TLS_CS_ECDHE_ECDSA_AES128_GCM_SHA256) {
                    tls_set_err("Cipher nao suportado (precisa AES128-GCM).");
                    goto fail;
                }
                got_sh = true;
            } else if (htype == TLS_HS_CERTIFICATE && mlen >= 6) {
                if (cert_msg) kfree(cert_msg);
                cert_msg = (uint8_t *)kmalloc(mlen);
                if (cert_msg) {
                    memcpy(cert_msg, m, mlen);
                    cert_msg_len = mlen;
                }
            } else if (htype == TLS_HS_SERVER_KE && mlen >= 40) {
                uint8_t ctype = m[0];
                uint16_t curve = get_be16(m + 1);
                uint8_t plen = m[3];
                if (ctype == 3 && curve == 0x001D && plen == 32 && 4U + 32U + 4U <= mlen) {
                    memcpy(ske_params, m, 36);
                    memcpy(peer_x25519, m + 4, 32);
                    ske_hash_sig = get_be16(m + 36);
                    uint16_t slen = get_be16(m + 38);
                    if (40U + slen <= mlen && slen > 0 && slen <= 600U) {
                        if (ske_sig) kfree(ske_sig);
                        ske_sig = (uint8_t *)kmalloc(slen);
                        if (ske_sig) {
                            memcpy(ske_sig, m + 40, slen);
                            ske_sig_len = slen;
                        }
                    }
                    got_ske = true;
                } else {
                    tls_set_err("Curva ECDHE nao suportada (use X25519).");
                    goto fail;
                }
            } else if (htype == TLS_HS_SERVER_DONE) {
                got_done = true;
            }
            off += 4 + mlen;
        }
        if (off > 0 && off < hs_pos) {
            memmove(hs_stream, hs_stream + off, hs_pos - off);
            hs_pos -= off;
        } else if (off == hs_pos) {
            hs_pos = 0;
        }
    }

    if (!got_sh || !got_ske) {
        tls_set_err("Handshake TLS incompleto do servidor.");
        goto fail;
    }

    /* Validate X.509 Certificate Chain, Hostname (SAN/CN), Dates & ServerKeyExchange */
    bool cert_ok = tls_verify_cert_and_ske(cert_msg, cert_msg_len, host,
                                           g_tc.client_random, g_tc.server_random,
                                           ske_params, ske_hash_sig, ske_sig, ske_sig_len);
    if (cert_msg) { kfree(cert_msg); cert_msg = NULL; }
    if (ske_sig)  { kfree(ske_sig);  ske_sig = NULL;  }
    if (hs_stream) { kfree(hs_stream); hs_stream = NULL; }

    if (!cert_ok && g_tls_strict_verify) {
        goto fail;
    }

    uint8_t priv_k[32], pub_k[32], pre_master[32];
    tls_random(priv_k, 32);
    x25519_pubkey(pub_k, priv_k);
    x25519_scalarmult(pre_master, priv_k, peer_x25519);

    uint8_t seed64[64];
    memcpy(seed64,      g_tc.client_random, 32);
    memcpy(seed64 + 32, g_tc.server_random, 32);
    tls_prf_sha256(pre_master, 32, "master secret", seed64, 64, g_tc.master_secret, 48);

    uint8_t kseed[64];
    memcpy(kseed,      g_tc.server_random, 32);
    memcpy(kseed + 32, g_tc.client_random, 32);
    uint8_t keyblk[40];
    tls_prf_sha256(g_tc.master_secret, 48, "key expansion", kseed, 64, keyblk, 40);
    memcpy(g_tc.c_key, keyblk + 0,  16);
    memcpy(g_tc.s_key, keyblk + 16, 16);
    memcpy(g_tc.c_iv,  keyblk + 32, 4);
    memcpy(g_tc.s_iv,  keyblk + 36, 4);

    uint8_t cke[37];
    cke[0] = TLS_HS_CLIENT_KE;
    put_be24(cke + 1, 33);
    cke[4] = 32;
    memcpy(cke + 5, pub_k, 32);
    sha256_update(&g_tc.hs_hash, cke, 37);
    if (!tls_send_record(TLS_CT_HANDSHAKE, cke, 37)) {
        tls_set_err("Falha ao enviar ClientKeyExchange.");
        goto fail;
    }

    uint8_t ccs = 1;
    if (!tls_send_record(TLS_CT_CCS, &ccs, 1)) {
        tls_set_err("Falha ao enviar ChangeCipherSpec.");
        goto fail;
    }
    g_tc.enc_tx = true;
    g_tc.c_seq = 0;

    sha256_ctx_t hcopy = g_tc.hs_hash;
    uint8_t hval[32];
    sha256_final(&hcopy, hval);
    uint8_t fin[16];
    fin[0] = TLS_HS_FINISHED;
    put_be24(fin + 1, 12);
    tls_prf_sha256(g_tc.master_secret, 48, "client finished", hval, 32, fin + 4, 12);
    sha256_update(&g_tc.hs_hash, fin, 16);
    if (!tls_send_encrypted(TLS_CT_HANDSHAKE, fin, 16)) {
        tls_set_err("Falha ao enviar Finished cifrado.");
        goto fail;
    }

    uint8_t ct = 0;
    int rlen = -1;
    for (int tries = 0; tries < 4; tries++) {
        rlen = tls_recv_record(&ct, g_tc.rec_buf, TLS_REC_CAP, 6000);
        if (rlen <= 0) break;
        if (ct == TLS_CT_CCS) break;
        if (ct == TLS_CT_HANDSHAKE) continue;
        if (ct == TLS_CT_ALERT) { rlen = -1; break; }
    }
    if (rlen <= 0 || ct != TLS_CT_CCS) {
        tls_set_err("Servidor nao confirmou ChangeCipherSpec.");
        goto fail;
    }
    g_tc.enc_rx = true;
    g_tc.s_seq = 0;

    int plen = tls_recv_encrypted(&ct, g_tc.pt_buf, TLS_REC_CAP, 6000);
    if (plen < 16 || ct != TLS_CT_HANDSHAKE || g_tc.pt_buf[0] != TLS_HS_FINISHED) {
        tls_set_err("Falha ao verificar Finished AES-128-GCM.");
        goto fail;
    }

    g_tls_info.active = true;
    g_tls_info.version = 0x0303;
    g_tls_info.cipher_suite = g_tc.cipher_suite;
    k_strcpy(g_tls_info.cipher_name,
             g_tc.cipher_suite == TLS_CS_ECDHE_ECDSA_AES128_GCM_SHA256
             ? "TLS 1.2 ECDHE-ECDSA-AES128-GCM"
             : "TLS 1.2 ECDHE-RSA-AES128-GCM");
    if (!g_tls_info.cert_cn[0]) k_strncpy(g_tls_info.cert_cn, host, sizeof(g_tls_info.cert_cn));

    char req[480];
    k_strcpy(req, "GET ");
    k_strcat(req, path);
    k_strcat(req, " HTTP/1.1\r\nHost: ");
    k_strcat(req, host);
    k_strcat(req, "\r\nUser-Agent: AetherChrome/3.10 (x86; Freestanding)\r\nAccept: text/html,application/xhtml+xml,text/plain,*/*\r\nAccept-Encoding: gzip, identity\r\nCache-Control: no-cache\r\nPragma: no-cache\r\nConnection: close\r\n\r\n");

    if (!tls_send_encrypted(TLS_CT_APPDATA, (const uint8_t *)req, (uint16_t)k_strlen(req))) {
        tls_set_err("Falha ao enviar GET HTTPS.");
        goto fail;
    }

    uint32_t total = 0;
    while (total + 1 < max_len) {
        int n = tls_recv_encrypted(&ct, g_tc.pt_buf, TLS_REC_CAP, 4500);
        if (n <= 0) break;
        if (ct == TLS_CT_ALERT) break;
        if (ct != TLS_CT_APPDATA) continue;
        uint32_t space = max_len - 1U - total;
        uint32_t take = ((uint32_t)n < space) ? (uint32_t)n : space;
        memcpy(out_buf + total, g_tc.pt_buf, take);
        total += take;
        if (take < (uint32_t)n) break;
        if (http_stream_complete(out_buf, total)) break;
    }

    net_tcp_close_conn();
    kfree(g_tc.rec_buf); g_tc.rec_buf = NULL;
    kfree(g_tc.pt_buf);  g_tc.pt_buf = NULL;

    if (total == 0) {
        tls_set_err("Resposta HTTPS vazia ou encerrada.");
        return false;
    }

    http_resp_meta_t hm;
    uint32_t final_len = http_postprocess_response(out_buf, total, max_len, strip_headers,
                                                   out_status, &hm);
    g_tls_info.was_chunked = hm.is_chunked;
    g_tls_info.was_gzip    = hm.is_gzip;
    if (out_len) *out_len = final_len;
    return true;

fail:
    net_tcp_close_conn();
fail_no_close:
    if (cert_msg)  kfree(cert_msg);
    if (ske_sig)   kfree(ske_sig);
    if (hs_stream) kfree(hs_stream);
    if (g_tc.rec_buf) { kfree(g_tc.rec_buf); g_tc.rec_buf = NULL; }
    if (g_tc.pt_buf)  { kfree(g_tc.pt_buf);  g_tc.pt_buf = NULL;  }
    return false;
}
