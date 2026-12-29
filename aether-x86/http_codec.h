/*
 * Aether-x86 OS v3.10 - HTTP/1.1 Codec (Headers, Chunked, Redirects, RFC 1951/1952 GZIP)
 * 100% Original Freestanding C. Zero external libraries.
 */
#ifndef AETHER_HTTP_CODEC_H
#define AETHER_HTTP_CODEC_H

#include "types.h"

typedef struct {
    int      status;
    uint32_t hdr_end;
    bool     has_headers;
    bool     is_chunked;
    bool     is_gzip;
    bool     has_content_length;
    uint32_t content_length;
    char     location[192];
} http_resp_meta_t;

void     http_parse_headers(const uint8_t *buf, uint32_t total, http_resp_meta_t *out);
bool     http_stream_complete(const uint8_t *buf, uint32_t total);
uint32_t http_decode_chunked_inplace(uint8_t *buf, uint32_t len);
bool     http_is_gzip(const uint8_t *buf, uint32_t len);
bool     http_gunzip(const uint8_t *src, uint32_t src_len,
                     uint8_t *dst, uint32_t dst_cap, uint32_t *out_len);
bool     http_gunzip_inplace(uint8_t *buf, uint32_t *io_len, uint32_t buf_cap);
uint32_t http_postprocess_response(uint8_t *buf, uint32_t total, uint32_t buf_cap,
                                   bool strip_headers, int *out_status, http_resp_meta_t *out_meta);
void     http_resolve_url(const char *base, const char *rel, char *out, uint32_t cap);

#endif
