/*
 * Aether-x86 OS v2.0 - Original Bare-Metal TCP/IP & Internet Stack
 * Ethernet II, ARP, IPv4, ICMP, UDP, DHCP, DNS, NTP, TCP, HTTP/1.1
 * 100% From Scratch. Zero external libraries.
 */
#ifndef AETHER_NET_H
#define AETHER_NET_H

#include "types.h"
#include "wifi_wpa2.h"

typedef struct {
    bool     nic_present;
    char     nic_name[32];
    uint8_t  mac[6];
    uint32_t ip;
    uint32_t mask;
    uint32_t gateway;
    uint32_t dns;
    uint32_t dhcp_server;
    uint32_t dhcp_lease_sec;
    bool     dhcp_active;
} net_config_t;

void net_init(void);
bool net_try_usb_tether(bool verbose);
bool net_register_wifi_radio(const wifi_radio_ops_t *ops);
void net_wifi_rx_eth(const uint8_t *frame, uint16_t len);
void net_background_tick(void);
void net_poll(void);
bool net_link_up(void);
const net_config_t *net_get_config(void);
void net_set_static(uint32_t ip, uint32_t mask, uint32_t gw, uint32_t dns);

/* Core Internet commands */
bool net_dhcp_discover(bool verbose);
bool net_dns_resolve(const char *hostname, uint32_t *out_ip, bool verbose);
void net_ping(const char *target, int count);
void net_http_get(const char *url, bool raw_mode);
void net_tcp_probe(const char *target, uint16_t port, const char *send_line);
void net_ntp_query(const char *server);

/* Diagnostics */
void net_print_ifconfig(void);
void net_print_arp(void);
void net_print_route(void);
void net_print_stats(void);
void net_print_dns_cache(void);
void net_get_debug_counts(uint32_t *out_tx, uint32_t *out_rx, uint32_t *out_arp, uint8_t *out_phy);

/* Streaming TCP API (used by TLS 1.2 / HTTPS client and RDP probe) */
bool net_tcp_open(uint32_t dst_ip, uint16_t port);
bool net_tcp_send(const void *data, uint16_t len);
int  net_tcp_recv(uint8_t *out, uint32_t max_len, uint32_t timeout_ms);
void net_tcp_close_conn(void);
bool net_tcp_is_open(void);
bool net_tcp_probe_port(const char *host, uint16_t port, char *out_msg, uint32_t msg_cap);
const char *net_get_last_tcp_err(void);

/* Bare-metal UDP socket API (used by MPGAME.AEX direct LAN P2P multiplayer) */
bool net_udp_bind(uint16_t port);
void net_udp_unbind(void);
bool net_udp_send(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port,
                  const void *data, uint16_t len, bool broadcast);
int  net_udp_recv(uint32_t *out_src_ip, uint16_t *out_src_port,
                  uint8_t *out_buf, uint16_t max_len);

/* Streaming HTTP/HTTPS download (direct & redirect-following) + DMA shutdown */
bool net_http_download(const char *url, uint8_t *out_buf, uint32_t max_len,
                       uint32_t *out_len, int *out_status, bool strip_headers, bool verbose);
bool net_http_download_follow(const char *url, uint8_t *out_buf, uint32_t max_len,
                              uint32_t *out_len, int *out_status, bool verbose,
                              char *out_final_url, uint32_t final_url_cap);
bool net_ftp_fetch(const char *url, uint8_t *out_buf, uint32_t max_len,
                   uint32_t *out_len, bool *out_is_dir, bool force_list, bool verbose);
void net_stop_dma(void);

/* Utility for protocol validation */
uint16_t net_checksum(const void *data, size_t len);

#endif
