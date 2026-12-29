/*
 * Aether-x86 OS v3.10 - HTTP/1.1 Header Parser, Chunked Decoder & RFC 1951/1952 GZIP Inflate
 * 100% Original Freestanding C. Zero external libraries, zero .bss overhead.
 */
#include "http_codec.h"
#include "kheap.h"
#include "string.h"

static bool ci_prefix(const char *s, uint32_t rem, const char *lit) {
    uint32_t i = 0;
    while (lit[i]) {
        if (i >= rem) return false;
        if (k_tolower(s[i]) != k_tolower(lit[i])) return false;
        i++;
    }
    return true;
}

static bool ci_contains_token(const char *s, uint32_t len, const char *needle) {
    uint32_t nlen = (uint32_t)k_strlen(needle);
    if (nlen == 0 || len < nlen) return false;
    for (uint32_t i = 0; i + nlen <= len; i++) {
        bool ok = true;
        for (uint32_t j = 0; j < nlen; j++) {
            if (k_tolower(s[i + j]) != k_tolower(needle[j])) {
                ok = false;
                break;
            }
        }
        if (ok) return true;
    }
    return false;
}

void http_parse_headers(const uint8_t *buf, uint32_t total, http_resp_meta_t *out) {
    memset(out, 0, sizeof(*out));
    if (!buf || total < 8) return;

    uint32_t scan_lim = (total > 8192U) ? 8192U : total;
    uint32_t hdr_end = 0;
    for (uint32_t i = 0; i + 3 < scan_lim; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' &&
            buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            hdr_end = i + 4U;
            break;
        }
    }
    if (hdr_end == 0) {
        for (uint32_t i = 0; i + 1 < scan_lim; i++) {
            if (buf[i] == '\n' && buf[i + 1] == '\n') {
                hdr_end = i + 2U;
                break;
            }
        }
    }

    const char *cb = (const char *)buf;
    if (ci_prefix(cb, total, "HTTP/")) {
        uint32_t p = 5;
        while (p < total && cb[p] != ' ' && cb[p] != '\r' && cb[p] != '\n') p++;
        while (p < total && cb[p] == ' ') p++;
        if (p < total && cb[p] >= '0' && cb[p] <= '9') {
            out->status = k_atoi(cb + p);
        }
    }

    if (hdr_end == 0) return;
    out->has_headers = true;
    out->hdr_end = hdr_end;

    uint32_t pos = 0;
    while (pos < hdr_end) {
        uint32_t lend = pos;
        while (lend < hdr_end && cb[lend] != '\r' && cb[lend] != '\n') lend++;
        uint32_t llen = lend - pos;
        if (llen == 0) break;

        if (ci_prefix(cb + pos, llen, "transfer-encoding:")) {
            const char *val = cb + pos + 18;
            uint32_t vlen = llen - 18;
            if (ci_contains_token(val, vlen, "chunked")) out->is_chunked = true;
        } else if (ci_prefix(cb + pos, llen, "content-encoding:")) {
            const char *val = cb + pos + 17;
            uint32_t vlen = llen - 17;
            if (ci_contains_token(val, vlen, "gzip")) out->is_gzip = true;
        } else if (ci_prefix(cb + pos, llen, "content-length:")) {
            const char *val = cb + pos + 15;
            uint32_t vlen = llen - 15;
            uint32_t skip = 0;
            while (skip < vlen && (val[skip] == ' ' || val[skip] == '\t')) skip++;
            if (skip < vlen && val[skip] >= '0' && val[skip] <= '9') {
                out->has_content_length = true;
                out->content_length = (uint32_t)k_atoi(val + skip);
            }
        } else if (ci_prefix(cb + pos, llen, "location:")) {
            const char *val = cb + pos + 9;
            uint32_t vlen = llen - 9;
            uint32_t skip = 0;
            while (skip < vlen && (val[skip] == ' ' || val[skip] == '\t')) skip++;
            uint32_t w = 0;
            while (skip < vlen && w + 1 < sizeof(out->location)) {
                out->location[w++] = val[skip++];
            }
            out->location[w] = '\0';
        }

        pos = lend;
        while (pos < hdr_end && (cb[pos] == '\r' || cb[pos] == '\n')) pos++;
    }
}

static bool chunked_stream_finished(const uint8_t *body, uint32_t len) {
    uint32_t r = 0;
    while (r < len) {
        uint32_t sz = 0;
        bool got_d = false;
        while (r < len && body[r] != '\r' && body[r] != '\n' && body[r] != ';') {
            uint8_t c = body[r++];
            if (c >= '0' && c <= '9') { sz = (sz << 4) | (uint32_t)(c - '0'); got_d = true; }
            else if (c >= 'a' && c <= 'f') { sz = (sz << 4) | (uint32_t)(c - 'a' + 10); got_d = true; }
            else if (c >= 'A' && c <= 'F') { sz = (sz << 4) | (uint32_t)(c - 'A' + 10); got_d = true; }
            else return false;
        }
        while (r < len && body[r] != '\n') r++;
        if (r >= len) return false;
        r++; /* past '\n' */
        if (!got_d) return false;
        if (sz == 0) {
            /* Terminating chunk reached; require trailer end if enough bytes */
            return true;
        }
        if (r + sz + 2U > len) return false;
        r += sz;
        if (r < len && body[r] == '\r') r++;
        if (r < len && body[r] == '\n') r++;
    }
    return false;
}

bool http_stream_complete(const uint8_t *buf, uint32_t total) {
    http_resp_meta_t m;
    http_parse_headers(buf, total, &m);
    if (!m.has_headers) return false;

    uint32_t body_len = total - m.hdr_end;
    if (m.has_content_length) {
        return body_len >= m.content_length;
    }
    if (m.is_chunked) {
        return chunked_stream_finished(buf + m.hdr_end, body_len);
    }
    if ((m.status == 301 || m.status == 302 || m.status == 303 ||
         m.status == 307 || m.status == 308 || m.status == 204 || m.status == 304) &&
        m.location[0]) {
        return true;
    }
    return false;
}

uint32_t http_decode_chunked_inplace(uint8_t *buf, uint32_t len) {
    uint32_t r = 0, w = 0;
    while (r < len) {
        uint32_t sz = 0;
        bool got_digit = false;
        while (r < len && buf[r] != '\r' && buf[r] != '\n' && buf[r] != ';') {
            uint8_t c = buf[r++];
            if (c >= '0' && c <= '9') { sz = (sz << 4) | (uint32_t)(c - '0'); got_digit = true; }
            else if (c >= 'a' && c <= 'f') { sz = (sz << 4) | (uint32_t)(c - 'a' + 10); got_digit = true; }
            else if (c >= 'A' && c <= 'F') { sz = (sz << 4) | (uint32_t)(c - 'A' + 10); got_digit = true; }
            else break;
        }
        while (r < len && buf[r] != '\n') r++;
        if (r < len && buf[r] == '\n') r++;
        if (!got_digit || sz == 0) break;
        if (r + sz > len) sz = len - r;
        memmove(buf + w, buf + r, sz);
        w += sz;
        r += sz;
        if (r < len && buf[r] == '\r') r++;
        if (r < len && buf[r] == '\n') r++;
    }
    buf[w] = '\0';
    return w;
}

/* -------------------------------------------------------------------------- */
/* RFC 1951 DEFLATE & RFC 1952 GZIP Inflate                                   */
/* -------------------------------------------------------------------------- */
#define HUFF_MAX_BITS 15
#define HUFF_MAX_SYMS 288

typedef struct {
    uint16_t count[HUFF_MAX_BITS + 1];
    uint16_t sym[HUFF_MAX_SYMS];
} huff_tree_t;

typedef struct {
    const uint8_t *src;
    uint32_t       src_len;
    uint32_t       byte_pos;
    uint32_t       bit_buf;
    int            bit_cnt;
    bool           err;
} bit_reader_t;

static void br_fill(bit_reader_t *br, int need) {
    while (br->bit_cnt < need && br->byte_pos < br->src_len) {
        br->bit_buf |= ((uint32_t)br->src[br->byte_pos++]) << br->bit_cnt;
        br->bit_cnt += 8;
    }
}

static uint32_t br_bits(bit_reader_t *br, int n) {
    if (n == 0) return 0;
    br_fill(br, n);
    if (br->bit_cnt < n) {
        br->err = true;
        return 0;
    }
    uint32_t v = br->bit_buf & ((1U << n) - 1U);
    br->bit_buf >>= n;
    br->bit_cnt -= n;
    return v;
}

static void br_align_byte(bit_reader_t *br) {
    int discard = br->bit_cnt & 7;
    br->bit_buf >>= discard;
    br->bit_cnt -= discard;
}

static uint16_t br_read_u16_aligned(bit_reader_t *br) {
    uint32_t lo = br_bits(br, 8);
    uint32_t hi = br_bits(br, 8);
    return (uint16_t)(lo | (hi << 8));
}

static bool huff_build(huff_tree_t *t, const uint8_t *lens, int num_syms) {
    uint16_t offs[HUFF_MAX_BITS + 1];
    for (int i = 0; i <= HUFF_MAX_BITS; i++) t->count[i] = 0;
    for (int s = 0; s < num_syms; s++) {
        if (lens[s] > HUFF_MAX_BITS) return false;
        t->count[lens[s]]++;
    }
    t->count[0] = 0;
    uint16_t left = 1;
    for (int len = 1; len <= HUFF_MAX_BITS; len++) {
        left <<= 1;
        if (left < t->count[len]) return false;
        left = (uint16_t)(left - t->count[len]);
    }
    offs[1] = 0;
    for (int len = 1; len < HUFF_MAX_BITS; len++) {
        offs[len + 1] = (uint16_t)(offs[len] + t->count[len]);
    }
    for (int s = 0; s < num_syms; s++) {
        if (lens[s] != 0) {
            t->sym[offs[lens[s]]++] = (uint16_t)s;
        }
    }
    return true;
}

static int huff_decode(bit_reader_t *br, const huff_tree_t *t) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= HUFF_MAX_BITS; len++) {
        code |= (int)br_bits(br, 1);
        if (br->err) return -1;
        int cnt = t->count[len];
        if (code - cnt < first) {
            return (int)t->sym[index + (code - first)];
        }
        index += cnt;
        first += cnt;
        first <<= 1;
        code <<= 1;
    }
    br->err = true;
    return -1;
}

static void build_fixed_trees(huff_tree_t *lit, huff_tree_t *dist) {
    uint8_t lens[288];
    int i = 0;
    for (; i <= 143; i++) lens[i] = 8;
    for (; i <= 255; i++) lens[i] = 9;
    for (; i <= 279; i++) lens[i] = 7;
    for (; i <= 287; i++) lens[i] = 8;
    huff_build(lit, lens, 288);
    uint8_t dlens[32];
    for (int j = 0; j < 32; j++) dlens[j] = 5;
    huff_build(dist, dlens, 32);
}

static bool build_dynamic_trees(bit_reader_t *br, huff_tree_t *lit, huff_tree_t *dist) {
    static const uint8_t CL_ORDER[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    uint32_t hlit  = br_bits(br, 5) + 257U;
    uint32_t hdist = br_bits(br, 5) + 1U;
    uint32_t hclen = br_bits(br, 4) + 4U;
    if (br->err || hlit > 286U || hdist > 30U || hclen > 19U) return false;

    uint8_t cl_lens[19];
    memset(cl_lens, 0, sizeof(cl_lens));
    for (uint32_t i = 0; i < hclen; i++) {
        cl_lens[CL_ORDER[i]] = (uint8_t)br_bits(br, 3);
    }
    if (br->err) return false;

    huff_tree_t cl_tree;
    if (!huff_build(&cl_tree, cl_lens, 19)) return false;

    uint8_t all_lens[288 + 32];
    memset(all_lens, 0, sizeof(all_lens));
    uint32_t total_codes = hlit + hdist;
    uint32_t idx = 0;
    while (idx < total_codes) {
        int s = huff_decode(br, &cl_tree);
        if (s < 0) return false;
        if (s < 16) {
            all_lens[idx++] = (uint8_t)s;
        } else {
            uint8_t rep_val = 0;
            uint32_t rep_cnt = 0;
            if (s == 16) {
                if (idx == 0) return false;
                rep_val = all_lens[idx - 1];
                rep_cnt = br_bits(br, 2) + 3U;
            } else if (s == 17) {
                rep_val = 0;
                rep_cnt = br_bits(br, 3) + 3U;
            } else {
                rep_val = 0;
                rep_cnt = br_bits(br, 7) + 11U;
            }
            if (br->err || idx + rep_cnt > total_codes) return false;
            for (uint32_t k = 0; k < rep_cnt; k++) all_lens[idx++] = rep_val;
        }
    }
    if (!huff_build(lit, all_lens, (int)hlit)) return false;
    if (!huff_build(dist, all_lens + hlit, (int)hdist)) return false;
    return true;
}

static bool inflate_stream(bit_reader_t *br, uint8_t *dst, uint32_t dst_cap, uint32_t *out_len) {
    static const uint16_t LEN_BASE[29] = {
        3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,
        35,43,51,59,67,83,99,115,131,163,195,227,258
    };
    static const uint8_t LEN_EXTRA[29] = {
        0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,
        3,3,3,3,4,4,4,4,5,5,5,5,0
    };
    static const uint16_t DIST_BASE[30] = {
        1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,
        257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577
    };
    static const uint8_t DIST_EXTRA[30] = {
        0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,
        7,7,8,8,9,9,10,10,11,11,12,12,13,13
    };

    huff_tree_t *lit = (huff_tree_t *)kmalloc(sizeof(huff_tree_t));
    huff_tree_t *dist = (huff_tree_t *)kmalloc(sizeof(huff_tree_t));
    if (!lit || !dist) {
        if (lit) kfree(lit);
        if (dist) kfree(dist);
        return false;
    }

    uint32_t out_pos = 0;
    bool ok = true;
    uint32_t bfinal = 0;

    do {
        bfinal = br_bits(br, 1);
        uint32_t btype = br_bits(br, 2);
        if (br->err) { ok = false; break; }

        if (btype == 0U) {
            br_align_byte(br);
            uint16_t len = br_read_u16_aligned(br);
            uint16_t nlen = br_read_u16_aligned(br);
            if (br->err || ((uint32_t)len + (uint32_t)nlen) != 0xFFFFU) { ok = false; break; }
            for (uint16_t i = 0; i < len; i++) {
                uint8_t b = (uint8_t)br_bits(br, 8);
                if (br->err || out_pos >= dst_cap) { ok = false; break; }
                dst[out_pos++] = b;
            }
            if (!ok) break;
        } else if (btype == 1U || btype == 2U) {
            if (btype == 1U) {
                build_fixed_trees(lit, dist);
            } else if (!build_dynamic_trees(br, lit, dist)) {
                ok = false;
                break;
            }
            for (;;) {
                int sym = huff_decode(br, lit);
                if (sym < 0 || br->err) { ok = false; break; }
                if (sym < 256) {
                    if (out_pos >= dst_cap) { ok = false; break; }
                    dst[out_pos++] = (uint8_t)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li < 0 || li >= 29) { ok = false; break; }
                    uint32_t mlen = LEN_BASE[li] + br_bits(br, LEN_EXTRA[li]);
                    int dsym = huff_decode(br, dist);
                    if (dsym < 0 || dsym >= 30 || br->err) { ok = false; break; }
                    uint32_t dval = DIST_BASE[dsym] + br_bits(br, DIST_EXTRA[dsym]);
                    if (br->err || dval == 0 || dval > out_pos) { ok = false; break; }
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
            ok = false;
            break;
        }
    } while (!bfinal);

    kfree(lit);
    kfree(dist);
    *out_len = out_pos;
    return ok;
}

bool http_is_gzip(const uint8_t *buf, uint32_t len) {
    return buf && len >= 18U && buf[0] == 0x1FU && buf[1] == 0x8BU && buf[2] == 0x08U;
}

static uint32_t rd_le32_u(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool http_gunzip(const uint8_t *src, uint32_t src_len,
                 uint8_t *dst, uint32_t dst_cap, uint32_t *out_len) {
    if (out_len) *out_len = 0;
    if (!http_is_gzip(src, src_len) || !dst || dst_cap == 0) return false;

    uint8_t flg = src[3];
    uint32_t pos = 10;

    if (flg & 0x04U) { /* FEXTRA */
        if (pos + 2U > src_len) return false;
        uint16_t xlen = (uint16_t)(src[pos] | ((uint16_t)src[pos + 1] << 8));
        pos += 2U + xlen;
    }
    if (flg & 0x08U) { /* FNAME */
        while (pos < src_len && src[pos] != 0) pos++;
        pos++;
    }
    if (flg & 0x10U) { /* FCOMMENT */
        while (pos < src_len && src[pos] != 0) pos++;
        pos++;
    }
    if (flg & 0x02U) { /* FHCRC */
        pos += 2U;
    }
    if (pos + 8U > src_len) return false;

    bit_reader_t br;
    memset(&br, 0, sizeof(br));
    br.src = src;
    br.src_len = src_len - 8U;
    br.byte_pos = pos;

    uint32_t dec_len = 0;
    if (!inflate_stream(&br, dst, dst_cap, &dec_len)) return false;

    br_align_byte(&br);
    uint32_t consumed_byte = br.byte_pos - (uint32_t)(br.bit_cnt / 8);
    if (consumed_byte + 8U <= src_len) {
        uint32_t exp_crc   = rd_le32_u(src + consumed_byte);
        uint32_t exp_isize = rd_le32_u(src + consumed_byte + 4U);
        uint32_t act_crc   = k_crc32(dst, dec_len);
        if (act_crc != exp_crc || (dec_len & 0xFFFFFFFFU) != exp_isize) {
            return false;
        }
    }

    if (out_len) *out_len = dec_len;
    return true;
}

bool http_gunzip_inplace(uint8_t *buf, uint32_t *io_len, uint32_t buf_cap) {
    if (!buf || !io_len || *io_len == 0 || buf_cap < 2U) return false;
    if (!http_is_gzip(buf, *io_len)) return false;

    uint32_t clen = *io_len;
    uint8_t *tmp = (uint8_t *)kmalloc(clen);
    if (!tmp) return false;
    memcpy(tmp, buf, clen);

    uint32_t out_len = 0;
    bool ok = http_gunzip(tmp, clen, buf, buf_cap - 1U, &out_len);
    if (ok) {
        buf[out_len] = '\0';
        *io_len = out_len;
    } else {
        /* Restore original bytes if decompression overflows buffer */
        memcpy(buf, tmp, clen);
    }
    kfree(tmp);
    return ok;
}

uint32_t http_postprocess_response(uint8_t *buf, uint32_t total, uint32_t buf_cap,
                                   bool strip_headers, int *out_status, http_resp_meta_t *out_meta) {
    http_resp_meta_t meta;
    http_parse_headers(buf, total, &meta);
    if (out_status) *out_status = meta.status;
    if (out_meta) *out_meta = meta;

    if (strip_headers && meta.has_headers && meta.hdr_end <= total) {
        int st = meta.status;
        bool is_redir = (st == 301 || st == 302 || st == 303 || st == 307 || st == 308);
        if (!is_redir) {
            uint32_t blen = total - meta.hdr_end;
            memmove(buf, buf + meta.hdr_end, blen);
            buf[blen] = '\0';
            if (meta.is_chunked) {
                blen = http_decode_chunked_inplace(buf, blen);
            }
            if ((meta.is_gzip || http_is_gzip(buf, blen)) && blen > 0) {
                http_gunzip_inplace(buf, &blen, buf_cap);
            }
            return blen;
        }
    }

    if (total < buf_cap) buf[total] = '\0';
    return total;
}

void http_resolve_url(const char *base, const char *rel, char *out, uint32_t cap) {
    if (!out || cap == 0) return;
    out[0] = '\0';
    if (!rel || !rel[0]) return;
    if (k_strncmp(rel, "http://", 7) == 0 || k_strncmp(rel, "https://", 8) == 0) {
        k_strncpy(out, rel, cap);
        return;
    }

    bool is_https = (base && k_strncmp(base, "https://", 8) == 0);
    if (rel[0] == '/' && rel[1] == '/') {
        k_strcpy(out, is_https ? "https:" : "http:");
        k_strncpy(out + (is_https ? 6 : 5), rel, cap - (is_https ? 6U : 5U));
        return;
    }

    const char *p = base ? base : "";
    if (k_strncmp(p, "https://", 8) == 0) { k_strcpy(out, "https://"); p += 8; }
    else if (k_strncmp(p, "http://", 7) == 0) { k_strcpy(out, "http://"); p += 7; }
    else { k_strcpy(out, "http://"); }

    uint32_t i = (uint32_t)k_strlen(out);
    while (*p && *p != '/' && i + 2U < cap) out[i++] = *p++;
    out[i] = '\0';

    if (rel[0] == '/') {
        k_strncpy(out + i, rel, cap - i);
    } else if (rel[0] == '?') {
        const char *q = base ? k_strchr(p, '?') : NULL;
        uint32_t path_len = q ? (uint32_t)(q - p) : (uint32_t)k_strlen(p);
        if (path_len == 0 && i + 1U < cap) { out[i++] = '/'; }
        else if (i + path_len < cap) { memcpy(out + i, p, path_len); i += path_len; }
        out[i] = '\0';
        k_strncpy(out + i, rel, cap - i);
    } else {
        /* Resolve relative path against base directory */
        const char *last_slash = NULL;
        for (const char *s = p; *s && *s != '?'; s++) {
            if (*s == '/') last_slash = s;
        }
        if (last_slash) {
            uint32_t dir_len = (uint32_t)(last_slash - p + 1);
            if (i + dir_len < cap) {
                memcpy(out + i, p, dir_len);
                i += dir_len;
                out[i] = '\0';
            }
        } else if (i + 1U < cap) {
            out[i++] = '/';
            out[i] = '\0';
        }
        k_strncpy(out + i, rel, cap - i);
    }
}
