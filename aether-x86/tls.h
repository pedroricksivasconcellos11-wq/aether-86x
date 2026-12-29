/*
 * Aether-x86 OS v3.5 - Bare-Metal TLS 1.2 & HTTPS Client
 * 100% Original Freestanding C: SHA-256, HMAC, PRF, AES-128-GCM, X25519, SNI.
 * Zero external libraries.
 */
#ifndef AETHER_TLS_H
#define AETHER_TLS_H

#include "types.h"

typedef struct {
    bool     active;            /* True if last request used active TLS 1.2 */
    bool     verified_chain;    /* True if X.509 chain -> trusted Root CA, date, host & SKE verified */
    bool     host_matched;      /* True if SAN/CN matched requested host */
    bool     date_valid;        /* True if certificate validity brackets current date */
    bool     ske_verified;      /* True if ServerKeyExchange signature verified with leaf key */
    bool     was_chunked;       /* True if HTTPS response used Transfer-Encoding: chunked */
    bool     was_gzip;          /* True if HTTPS response was inflated from Content-Encoding: gzip */
    uint16_t version;           /* 0x0303 = TLS 1.2 */
    uint16_t cipher_suite;      /* 0xC02F / 0xC02B */
    char     cipher_name[44];
    char     cert_cn[64];
    char     cert_issuer[64];
    char     root_ca_name[36];
    char     error_msg[80];
} tls_info_t;

const tls_info_t *tls_get_last_info(void);
void tls_reset_info(void);
void tls_set_strict_verify(bool strict);
bool tls_get_strict_verify(void);

/* Performs full DNS + TCP:443 + TLS 1.2 handshake + X.509 verification + HTTPS GET */
bool tls_https_download(const char *host, uint16_t port, const char *path,
                        uint8_t *out_buf, uint32_t max_len,
                        uint32_t *out_len, int *out_status,
                        bool strip_headers, bool verbose);

#endif
