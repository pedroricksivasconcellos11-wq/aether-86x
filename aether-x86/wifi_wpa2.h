/*
 * Aether-x86 OS v3.12 - IEEE 802.11i / WPA2-PSK Core Library
 * Real standards-compliant freestanding implementation (zero external libs):
 *   - RFC 3174 SHA-1 & RFC 2104 HMAC-SHA1
 *   - RFC 2898 / IEEE 802.11i PBKDF2-HMAC-SHA1 (4096 rounds -> 32-byte PMK)
 *   - IEEE 802.11i PRF-384 PTK derivation (KCK, KEK, TK)
 *   - IEEE 802.11i EAPOL-Key Message 2 builder with HMAC-SHA1-128 MIC
 *   - IEEE 802.11 Beacon / Probe-Response IE parser (SSID, Channel, RSN/WPA2)
 *   - Pluggable Wi-Fi radio driver interface (ready for ath5k / b43 module)
 */
#ifndef AETHER_WIFI_WPA2_H
#define AETHER_WIFI_WPA2_H

#ifdef WIFI_HOST_TEST
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#else
#include "types.h"
#endif

typedef struct {
    uint8_t kck[16]; /* Key Confirmation Key (EAPOL-Key MIC) */
    uint8_t kek[16]; /* Key Encryption Key (GTK unwrap) */
    uint8_t tk[16];  /* Temporal Key (AES-128-CCMP data frames) */
} wpa2_ptk_t;

typedef struct {
    char    ssid[33];
    uint8_t bssid[6];
    uint8_t channel;
    int8_t  rssi_dbm;
    bool    has_privacy;
    bool    has_rsn_wpa2;
    bool    has_ccmp;
    bool    has_psk;
} wifi_ap_info_t;

/* Pure crypto primitives (RFC 3174 / RFC 2104 / RFC 2898 / IEEE 802.11i) */
void wifi_sha1(const uint8_t *data, size_t len, uint8_t out[20]);
void wifi_hmac_sha1(const uint8_t *key, size_t klen,
                    const uint8_t *msg, size_t mlen,
                    uint8_t out[20]);
void wifi_pbkdf2_sha1(const uint8_t *pass, size_t pass_len,
                      const uint8_t *salt, size_t salt_len,
                      uint32_t iterations,
                      uint8_t *out, size_t out_len);

/* WPA2-PSK key hierarchy */
bool wpa2_derive_pmk(const char *passphrase, const char *ssid, uint8_t pmk_out[32]);
void wpa2_derive_ptk(const uint8_t pmk[32],
                     const uint8_t aa[6], const uint8_t spa[6],
                     const uint8_t anonce[32], const uint8_t snonce[32],
                     wpa2_ptk_t *ptk_out);

/* Builds EAPOL-Key Message 2 (returns frame byte length including 4-byte EAPOL hdr, or 0 on error) */
size_t wpa2_build_eapol_m2(const wpa2_ptk_t *ptk,
                           uint64_t replay_counter,
                           const uint8_t snonce[32],
                           const uint8_t *rsn_ie, uint16_t rsn_ie_len,
                           uint8_t *out_frame, size_t out_cap);

/* Parses 802.11 Beacon / Probe Response frame body (starting after 24-byte MAC header) */
bool wifi_parse_beacon_body(const uint8_t bssid[6], int8_t rssi_dbm,
                            const uint8_t *body, size_t body_len,
                            wifi_ap_info_t *out);

/* Pluggable radio driver interface (used when ath5k/b43 driver module attaches) */
typedef struct {
    const char *name;
    bool (*link_up)(void);
    void (*get_mac)(uint8_t out[6]);
    bool (*send_eth)(const uint8_t *frame, uint16_t len);
    void (*poll)(void);
    void (*stop)(void);
} wifi_radio_ops_t;

/* AES-128-CCMP (IEEE 802.11i) & 802.11 frame helpers */
size_t wpa2_build_eapol_m4(const wpa2_ptk_t *ptk, uint64_t replay_counter,
                           uint8_t *out_frame, size_t out_cap);
size_t wifi_build_probe_req(const uint8_t src_mac[6], const char *ssid,
                            uint8_t *out_frame, size_t out_cap);
size_t wifi_build_auth_req(const uint8_t src_mac[6], const uint8_t bssid[6],
                           uint16_t seq, uint8_t *out_frame, size_t out_cap);
size_t wifi_build_assoc_req(const uint8_t src_mac[6], const uint8_t bssid[6],
                            const char *ssid, bool wpa2_rsn, uint16_t seq,
                            uint8_t *out_frame, size_t out_cap);
size_t wifi_eth_to_80211(const uint8_t src_mac[6], const uint8_t bssid[6],
                         const uint8_t *eth_frame, size_t eth_len,
                         const uint8_t *tk, uint64_t pn, uint16_t seq,
                         uint8_t *out_80211, size_t out_cap);
size_t wifi_80211_to_eth(const uint8_t *frm, size_t frm_len,
                         const uint8_t *tk,
                         uint8_t *out_eth, size_t out_cap);

void wifi_wpa2_print_selftest(void);

#endif
