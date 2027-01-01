/*
 * Aether-x86 OS v2.0 - Original Bare-Metal TCP/IP & Internet Stack Implementation
 * Zero external libraries. Works with Realtek RTL8139 & RTL8101E/8136/8168/8169.
 */
#include "net.h"
#include "net_types.h"
#include "rtl8139.h"
#include "rtl8169.h"
#include "usb_net.h"
#include "timer.h"
#include "keyboard.h"
#include "mouse.h"
#include "vga.h"
#include "string.h"
#include "io.h"
#include "tls.h"
#include "http_codec.h"
#include "kheap.h"
#include "hda.h"

#define ARP_CACHE_SIZE 16
#define DNS_CACHE_SIZE 16
#define TCP_RX_MAX     24576
#define TCP_OOO_SLOTS  2

#define SEQ_LT(a, b)   ((int32_t)((a) - (b)) < 0)
#define SEQ_LEQ(a, b)  ((int32_t)((a) - (b)) <= 0)
#define SEQ_GT(a, b)   ((int32_t)((a) - (b)) > 0)
#define SEQ_GEQ(a, b)  ((int32_t)((a) - (b)) >= 0)

typedef struct {
    bool     valid;
    uint32_t ip;
    uint8_t  mac[6];
} arp_entry_t;

typedef struct {
    bool     valid;
    char     name[64];
    uint32_t ip;
    uint32_t ttl_sec;
    uint32_t expires_ms;
} dns_cache_entry_t;

typedef struct {
    bool     valid;
    uint32_t seq;
    uint16_t len;
    uint8_t  data[1460];
} tcp_ooo_slot_t;

typedef enum {
    NIC_NONE = 0,
    NIC_RTL8139 = 1,
    NIC_RTL8169 = 2,
    NIC_USB_NET = 3,
    NIC_WIFI    = 4,
} nic_type_t;

static nic_type_t   g_nic_type = NIC_NONE;
static const wifi_radio_ops_t *g_wifi_ops = NULL;
static net_config_t g_cfg;
static arp_entry_t  g_arp[ARP_CACHE_SIZE];
static dns_cache_entry_t g_dns_cache[DNS_CACHE_SIZE];
static uint16_t     g_ip_id = 1;
static uint32_t     g_icmp_rx_total = 0;
static uint32_t     g_udp_rx_total  = 0;
static uint32_t     g_tcp_rx_total  = 0;
static uint32_t     g_arp_rx_total  = 0;
static uint32_t     g_tcp_retrans_tx = 0;
static uint32_t     g_tcp_ooo_rx    = 0;
static uint32_t     g_dns_cache_hits = 0;

/* Wait flags for synchronous commands */
static volatile bool     g_icmp_got_reply = false;
static volatile uint16_t g_icmp_wait_id   = 0;
static volatile uint16_t g_icmp_wait_seq  = 0;
static volatile uint8_t  g_icmp_reply_ttl = 0;
static volatile uint32_t g_icmp_reply_src = 0;

static volatile bool     g_dhcp_got_offer = false;
static volatile bool     g_dhcp_got_ack   = false;
static volatile bool     g_dhcp_got_nak   = false;
static uint32_t          g_dhcp_xid       = 0xAE74C700U;
static uint32_t          g_dhcp_offered_ip = 0;
static uint32_t          g_dhcp_offered_srv = 0;
static uint32_t          g_dhcp_offered_mask = 0;
static uint32_t          g_dhcp_offered_gw = 0;
static uint32_t          g_dhcp_offered_dns = 0;
static uint32_t          g_dhcp_offered_lease = 0;

static volatile bool     g_dns_got_reply = false;
static volatile uint8_t  g_dns_reply_err = 0;
static volatile uint16_t g_dns_wait_id   = 0;
static uint32_t          g_dns_result_ip = 0;
static uint32_t          g_dns_result_ttl = 300;

static volatile bool     g_ntp_got_reply = false;
static uint32_t          g_ntp_tx_sec    = 0;

#define TCP_DATA_BUF_CAP 2048

/* TCP dual-connection state machine (slot 0: HTTP/TCP/FTP-Ctrl, slot 1: FTP-Data) */
typedef enum {
    TCP_CLOSED = 0,
    TCP_SYN_SENT,
    TCP_ESTABLISHED,
    TCP_FIN_WAIT,
} tcp_state_t;

typedef struct {
    tcp_state_t    state;
    uint32_t       remote_ip;
    uint16_t       remote_port;
    uint16_t       local_port;
    uint32_t       snd_una;
    uint32_t       snd_nxt;
    uint32_t       rcv_nxt;
    uint32_t       syn_tx_ms;
    uint32_t       rto_ms;
    bool           peer_fin;
    bool           peer_rst;
    uint8_t       *def_rx_buf;
    uint32_t       def_rx_cap;
    uint8_t       *rx_target;
    uint32_t       rx_cap;
    uint32_t       rx_len;
    tcp_ooo_slot_t ooo[TCP_OOO_SLOTS];
} tcp_conn_t;

static uint8_t    g_tcp_buf0[TCP_RX_MAX];
static uint8_t    g_tcp_buf1[TCP_DATA_BUF_CAP];
static tcp_conn_t g_tcp_slots[2];
#define g_tcp (g_tcp_slots[0])

static uint8_t *tcp_slot_def_buf(int idx, uint32_t *out_cap) {
    if (idx == 0) { *out_cap = TCP_RX_MAX; return g_tcp_buf0; }
    *out_cap = TCP_DATA_BUF_CAP;
    return g_tcp_buf1;
}

static uint8_t g_tx_frame[1536];
static const uint8_t BROADCAST_MAC[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
static uint16_t g_ephemeral_port = 49152;
static char g_last_tcp_err[96] = "OK";

const char *net_get_last_tcp_err(void) {
    return g_last_tcp_err;
}

/* Bare-metal UDP P2P ring buffer (direct LAN Aether <-> Aether) */
#define UDP_P2P_SLOTS   6
#define UDP_P2P_MAX_PAY 512

typedef struct {
    bool     valid;
    uint32_t src_ip;
    uint16_t src_port;
    uint16_t len;
    uint8_t  data[UDP_P2P_MAX_PAY];
} udp_p2p_slot_t;

static uint16_t       g_udp_bound_port = 0;
static udp_p2p_slot_t g_udp_rx_q[UDP_P2P_SLOTS];
static uint8_t        g_udp_rx_head = 0;
static uint8_t        g_udp_rx_tail = 0;

/* -------------------------------------------------------------------------- */
/* Hardware NIC Wrapper                                                       */
/* -------------------------------------------------------------------------- */
static bool nic_send(const uint8_t *frame, uint16_t len) {
    if (g_nic_type == NIC_RTL8139) return rtl8139_send(frame, len);
    if (g_nic_type == NIC_RTL8169) return rtl8169_send(frame, len);
    if (g_nic_type == NIC_USB_NET) return usbnet_send(frame, len);
    if (g_nic_type == NIC_WIFI && g_wifi_ops && g_wifi_ops->send_eth) return g_wifi_ops->send_eth(frame, len);
    return false;
}

bool net_link_up(void) {
    if (g_nic_type == NIC_RTL8139) return rtl8139_link_up();
    if (g_nic_type == NIC_RTL8169) return rtl8169_link_up();
    if (g_nic_type == NIC_USB_NET) return usbnet_link_up();
    if (g_nic_type == NIC_WIFI && g_wifi_ops && g_wifi_ops->link_up) return g_wifi_ops->link_up();
    return false;
}

void net_poll(void) {
    if (g_nic_type == NIC_RTL8139) rtl8139_poll();
    else if (g_nic_type == NIC_RTL8169) rtl8169_poll();
    else if (g_nic_type == NIC_USB_NET) usbnet_poll();
    else if (g_nic_type == NIC_WIFI && g_wifi_ops && g_wifi_ops->poll) g_wifi_ops->poll();
}

void net_stop_dma(void) {
    if (g_nic_type == NIC_RTL8139) rtl8139_stop();
    else if (g_nic_type == NIC_RTL8169) rtl8169_stop();
    else if (g_nic_type == NIC_USB_NET) usbnet_stop();
    else if (g_nic_type == NIC_WIFI && g_wifi_ops && g_wifi_ops->stop) g_wifi_ops->stop();
    g_nic_type = NIC_NONE;
}

static void on_eth_rx(const uint8_t *frame, uint16_t len);

bool net_register_wifi_radio(const wifi_radio_ops_t *ops) {
    if (!ops || !ops->send_eth || !ops->link_up || !ops->get_mac) return false;
    g_wifi_ops = ops;
    g_nic_type = NIC_WIFI;
    g_cfg.nic_present = true;
    k_strncpy(g_cfg.nic_name, ops->name ? ops->name : "Wi-Fi 802.11", sizeof(g_cfg.nic_name));
    ops->get_mac(g_cfg.mac);
    return true;
}

void net_wifi_rx_eth(const uint8_t *frame, uint16_t len) {
    if (frame && len >= 14U) on_eth_rx(frame, len);
}

const net_config_t *net_get_config(void) {
    return &g_cfg;
}

void net_set_static(uint32_t ip, uint32_t mask, uint32_t gw, uint32_t dns) {
    g_cfg.ip = ip;
    g_cfg.mask = mask;
    g_cfg.gateway = gw;
    g_cfg.dns = dns;
    g_cfg.dhcp_active = false;
    g_cfg.dhcp_lease_sec = 0;
    g_cfg.dhcp_lease_sec = 0;
}

/* -------------------------------------------------------------------------- */
/* Checksums (RFC 1071)                                                       */
/* -------------------------------------------------------------------------- */
static uint32_t checksum_add(uint32_t sum, const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    while (len > 1) {
        sum += ((uint32_t)p[0] << 8) | p[1];
        p += 2;
        len -= 2;
    }
    if (len == 1) {
        sum += (uint32_t)p[0] << 8;
    }
    return sum;
}

static uint16_t checksum_finish(uint32_t sum) {
    while (sum >> 16) sum = (sum & 0xFFFFU) + (sum >> 16);
    return (uint16_t)(~sum & 0xFFFFU);
}

uint16_t net_checksum(const void *data, size_t len) {
    return checksum_finish(checksum_add(0, data, len));
}

static uint16_t transport_checksum(uint8_t proto, uint32_t src_ip, uint32_t dst_ip, const void *seg, size_t len) {
    uint32_t sum = 0;
    sum = checksum_add(sum, &src_ip, 4);
    sum = checksum_add(sum, &dst_ip, 4);
    uint8_t pseudo_tail[4] = { 0, proto, (uint8_t)(len >> 8), (uint8_t)(len & 0xFF) };
    sum = checksum_add(sum, pseudo_tail, 4);
    sum = checksum_add(sum, seg, len);
    return checksum_finish(sum);
}

static uint16_t tcp_checksum(uint32_t src_ip, uint32_t dst_ip, const void *seg, size_t len) {
    return transport_checksum(IP_PROTO_TCP, src_ip, dst_ip, seg, len);
}

/* -------------------------------------------------------------------------- */
/* Ethernet & ARP                                                             */
/* -------------------------------------------------------------------------- */
static void arp_store(uint32_t ip, const uint8_t mac[6]) {
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (g_arp[i].valid && g_arp[i].ip == ip) {
            memcpy(g_arp[i].mac, mac, 6);
            return;
        }
    }
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (!g_arp[i].valid) {
            g_arp[i].valid = true;
            g_arp[i].ip = ip;
            memcpy(g_arp[i].mac, mac, 6);
            return;
        }
    }
    g_arp[0].ip = ip;
    memcpy(g_arp[0].mac, mac, 6);
}

static bool arp_lookup(uint32_t ip, uint8_t out_mac[6]) {
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (g_arp[i].valid && g_arp[i].ip == ip) {
            memcpy(out_mac, g_arp[i].mac, 6);
            return true;
        }
    }
    return false;
}

static bool eth_send(const uint8_t dst_mac[6], uint16_t ethertype, const void *payload, uint16_t plen) {
    if (plen > 1500) return false;
    eth_hdr_t *eh = (eth_hdr_t *)g_tx_frame;
    memcpy(eh->dst, dst_mac, 6);
    memcpy(eh->src, g_cfg.mac, 6);
    eh->ethertype = htons(ethertype);
    memcpy(g_tx_frame + sizeof(eth_hdr_t), payload, plen);
    return nic_send(g_tx_frame, (uint16_t)(sizeof(eth_hdr_t) + plen));
}

static void arp_send_request(uint32_t target_ip) {
    arp_pkt_t a;
    a.htype = htons(1);
    a.ptype = htons(ETH_TYPE_IPV4);
    a.hlen  = 6;
    a.plen  = 4;
    a.oper  = htons(1);
    memcpy(a.sha, g_cfg.mac, 6);
    a.spa = g_cfg.ip;
    memset(a.tha, 0, 6);
    a.tpa = target_ip;
    eth_send(BROADCAST_MAC, ETH_TYPE_ARP, &a, sizeof(a));
}

static bool arp_resolve(uint32_t ip, uint8_t out_mac[6]) {
    if (ip == 0xFFFFFFFFU) {
        memcpy(out_mac, BROADCAST_MAC, 6);
        return true;
    }
    if (arp_lookup(ip, out_mac)) return true;

    for (int attempt = 0; attempt < 3; attempt++) {
        arp_send_request(ip);
        uint32_t start = timer_get_ms();
        while ((timer_get_ms() - start) < 450) {
            net_poll();
            if (arp_lookup(ip, out_mac)) return true;
            if (kbd_check_ctrl_c()) return false;
            cpu_pause();
        }
    }
    return false;
}

static uint32_t route_next_hop(uint32_t dst_ip) {
    if (dst_ip == 0xFFFFFFFFU) return dst_ip;
    if (g_cfg.mask != 0 && ((dst_ip & g_cfg.mask) == (g_cfg.ip & g_cfg.mask))) {
        return dst_ip;
    }
    if (g_cfg.gateway != 0) return g_cfg.gateway;
    return dst_ip;
}

static bool ipv4_send(uint32_t dst_ip, uint8_t proto, const void *payload, uint16_t plen, bool broadcast_mac) {
    if (!g_cfg.nic_present) return false;
    uint8_t dst_mac[6];
    if (broadcast_mac || dst_ip == 0xFFFFFFFFU) {
        memcpy(dst_mac, BROADCAST_MAC, 6);
    } else {
        uint32_t nh = route_next_hop(dst_ip);
        if (!arp_resolve(nh, dst_mac)) return false;
    }

    uint8_t pkt[1500];
    if (sizeof(ipv4_hdr_t) + plen > sizeof(pkt)) return false;

    ipv4_hdr_t *ip = (ipv4_hdr_t *)pkt;
    ip->ver_ihl  = 0x45;
    ip->tos      = 0;
    ip->len      = htons((uint16_t)(sizeof(ipv4_hdr_t) + plen));
    ip->id       = htons(g_ip_id++);
    ip->frag_off = 0;
    ip->ttl      = 64;
    ip->proto    = proto;
    ip->checksum = 0;
    ip->src_ip   = broadcast_mac ? 0 : g_cfg.ip;
    ip->dst_ip   = dst_ip;
    ip->checksum = htons(net_checksum(ip, sizeof(ipv4_hdr_t)));

    memcpy(pkt + sizeof(ipv4_hdr_t), payload, plen);
    return eth_send(dst_mac, ETH_TYPE_IPV4, pkt, (uint16_t)(sizeof(ipv4_hdr_t) + plen));
}

static bool udp_send(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port, const void *payload, uint16_t plen, bool broadcast) {
    uint8_t seg[1472];
    if (sizeof(udp_hdr_t) + plen > sizeof(seg)) return false;
    uint16_t total_len = (uint16_t)(sizeof(udp_hdr_t) + plen);
    udp_hdr_t *u = (udp_hdr_t *)seg;
    u->src_port = htons(src_port);
    u->dst_port = htons(dst_port);
    u->len      = htons(total_len);
    u->checksum = 0;
    memcpy(seg + sizeof(udp_hdr_t), payload, plen);
    uint32_t src_ip = broadcast ? 0U : g_cfg.ip;
    uint16_t csum = transport_checksum(IP_PROTO_UDP, src_ip, dst_ip, seg, total_len);
    if (csum == 0) csum = 0xFFFFU;
    u->checksum = htons(csum);
    return ipv4_send(dst_ip, IP_PROTO_UDP, seg, total_len, broadcast);
}

/* -------------------------------------------------------------------------- */
/* Incoming Packet Handlers                                                   */
/* -------------------------------------------------------------------------- */
static void handle_arp(const uint8_t *buf, uint16_t len) {
    if (len < sizeof(arp_pkt_t)) return;
    g_arp_rx_total++;
    const arp_pkt_t *a = (const arp_pkt_t *)buf;
    if (ntohs(a->htype) != 1 || ntohs(a->ptype) != ETH_TYPE_IPV4) return;
    arp_store(a->spa, a->sha);

    if (ntohs(a->oper) == 1 && g_cfg.ip != 0 && a->tpa == g_cfg.ip) {
        arp_pkt_t rep;
        rep.htype = htons(1);
        rep.ptype = htons(ETH_TYPE_IPV4);
        rep.hlen  = 6;
        rep.plen  = 4;
        rep.oper  = htons(2);
        memcpy(rep.sha, g_cfg.mac, 6);
        rep.spa = g_cfg.ip;
        memcpy(rep.tha, a->sha, 6);
        rep.tpa = a->spa;
        eth_send(a->sha, ETH_TYPE_ARP, &rep, sizeof(rep));
    }
}

static void handle_icmp(const ipv4_hdr_t *ip, const uint8_t *buf, uint16_t len) {
    if (len < sizeof(icmp_hdr_t)) return;
    g_icmp_rx_total++;
    const icmp_hdr_t *ic = (const icmp_hdr_t *)buf;

    if (ic->type == 8 && ic->code == 0 && g_cfg.ip != 0) {
        /* Reply to incoming ping from LAN */
        uint8_t rep[1472];
        if (len > sizeof(rep)) return;
        memcpy(rep, buf, len);
        icmp_hdr_t *r = (icmp_hdr_t *)rep;
        r->type = 0;
        r->checksum = 0;
        r->checksum = htons(net_checksum(rep, len));
        ipv4_send(ip->src_ip, IP_PROTO_ICMP, rep, len, false);
    } else if (ic->type == 0 && ic->code == 0) {
        if (ntohs(ic->id) == g_icmp_wait_id && ntohs(ic->seq) == g_icmp_wait_seq) {
            g_icmp_reply_ttl = ip->ttl;
            g_icmp_reply_src = ip->src_ip;
            g_icmp_got_reply = true;
        }
    }
}

static void handle_dhcp(const uint8_t *buf, uint16_t len) {
    if (len < 240) return;
    const dhcp_pkt_t *d = (const dhcp_pkt_t *)buf;
    if (d->op != 2 || ntohl(d->xid) != g_dhcp_xid) return;
    if (ntohl(d->magic) != DHCP_MAGIC) return;

    uint8_t msg_type = 0;
    uint32_t mask = 0, gw = 0, dns = 0, srv = 0, lease = 0;
    uint16_t opt_len = (uint16_t)(len - 240);
    uint16_t i = 0;
    while (i < opt_len) {
        uint8_t code = d->options[i++];
        if (code == 0xFF) break;
        if (code == 0x00) continue;
        if (i >= opt_len) break;
        uint8_t olen = d->options[i++];
        if (i + olen > opt_len) break;
        if (code == 53 && olen >= 1) msg_type = d->options[i];
        else if (code == 1 && olen >= 4)  memcpy(&mask, &d->options[i], 4);
        else if (code == 3 && olen >= 4)  memcpy(&gw,   &d->options[i], 4);
        else if (code == 6 && olen >= 4)  memcpy(&dns,  &d->options[i], 4);
        else if (code == 51 && olen >= 4) {
            uint32_t lraw = 0;
            memcpy(&lraw, &d->options[i], 4);
            lease = ntohl(lraw);
        }
        else if (code == 54 && olen >= 4) memcpy(&srv,  &d->options[i], 4);
        i = (uint16_t)(i + olen);
    }

    if (msg_type == 2) { /* DHCPOFFER */
        g_dhcp_offered_ip    = d->yiaddr;
        g_dhcp_offered_srv   = srv ? srv : d->siaddr;
        g_dhcp_offered_mask  = mask;
        g_dhcp_offered_gw    = gw;
        g_dhcp_offered_dns   = dns;
        g_dhcp_offered_lease = lease;
        g_dhcp_got_offer     = true;
    } else if (msg_type == 5) { /* DHCPACK */
        g_cfg.ip             = d->yiaddr;
        g_cfg.mask           = mask ? mask : g_dhcp_offered_mask;
        g_cfg.gateway        = gw ? gw : g_dhcp_offered_gw;
        g_cfg.dns            = dns ? dns : g_dhcp_offered_dns;
        g_cfg.dhcp_server    = srv ? srv : g_dhcp_offered_srv;
        g_cfg.dhcp_lease_sec = lease ? lease : g_dhcp_offered_lease;
        g_cfg.dhcp_active    = true;
        g_dhcp_got_ack       = true;
    } else if (msg_type == 6) { /* DHCPNAK */
        g_dhcp_got_nak       = true;
    }
}

static uint16_t dns_skip_name(const uint8_t *msg, uint16_t len, uint16_t pos) {
    int guard = 32;
    while (pos < len && guard-- > 0) {
        uint8_t c = msg[pos];
        if (c == 0) return (uint16_t)(pos + 1);
        if ((c & 0xC0) == 0xC0) return (uint16_t)(pos + 2);
        pos = (uint16_t)(pos + 1 + c);
    }
    return len;
}

static void handle_dns(const uint8_t *buf, uint16_t len) {
    if (len < sizeof(dns_hdr_t)) return;
    const dns_hdr_t *dh = (const dns_hdr_t *)buf;
    if (ntohs(dh->id) != g_dns_wait_id) return;

    uint16_t flags = ntohs(dh->flags);
    uint8_t rcode = (uint8_t)(flags & 0x0FU);
    if (rcode != 0) {
        g_dns_reply_err = rcode;
        return;
    }

    uint16_t qd = ntohs(dh->qdcount);
    uint16_t an = ntohs(dh->ancount);
    uint16_t pos = sizeof(dns_hdr_t);

    for (uint16_t i = 0; i < qd; i++) {
        pos = dns_skip_name(buf, len, pos);
        if (pos + 4 > len) return;
        pos = (uint16_t)(pos + 4);
    }

    for (uint16_t i = 0; i < an; i++) {
        pos = dns_skip_name(buf, len, pos);
        if (pos + 10 > len) return;
        uint16_t type = (uint16_t)((buf[pos] << 8) | buf[pos + 1]);
        uint16_t cls  = (uint16_t)((buf[pos + 2] << 8) | buf[pos + 3]);
        uint32_t ttl  = ((uint32_t)buf[pos + 4] << 24) | ((uint32_t)buf[pos + 5] << 16) |
                        ((uint32_t)buf[pos + 6] << 8)  | (uint32_t)buf[pos + 7];
        uint16_t rlen = (uint16_t)((buf[pos + 8] << 8) | buf[pos + 9]);
        pos = (uint16_t)(pos + 10);
        if (pos + rlen > len) return;
        if (type == 1 && cls == 1 && rlen == 4) {
            memcpy(&g_dns_result_ip, buf + pos, 4);
            g_dns_result_ttl = ttl;
            g_dns_got_reply = true;
            return;
        }
        pos = (uint16_t)(pos + rlen);
    }
}

static void handle_udp(const ipv4_hdr_t *ip, const uint8_t *buf, uint16_t len) {
    (void)ip;
    if (len < sizeof(udp_hdr_t)) return;
    g_udp_rx_total++;
    const udp_hdr_t *u = (const udp_hdr_t *)buf;
    uint16_t dport = ntohs(u->dst_port);
    uint16_t sport = ntohs(u->src_port);
    uint16_t ulen  = ntohs(u->len);
    if (ulen < sizeof(udp_hdr_t) || ulen > len) return;
    const uint8_t *pay = buf + sizeof(udp_hdr_t);
    uint16_t plen = (uint16_t)(ulen - sizeof(udp_hdr_t));

    if (dport == 68) {
        handle_dhcp(pay, plen);
    } else if (sport == 53) {
        handle_dns(pay, plen);
    } else if (sport == 123 && plen >= 48) {
        const ntp_pkt_t *n = (const ntp_pkt_t *)pay;
        g_ntp_tx_sec = ntohl(n->tx_ts_sec);
        g_ntp_got_reply = true;
    } else if (g_udp_bound_port != 0 && dport == g_udp_bound_port && plen <= UDP_P2P_MAX_PAY) {
        uint8_t next = (uint8_t)((g_udp_rx_head + 1U) % UDP_P2P_SLOTS);
        if (next != g_udp_rx_tail) {
            udp_p2p_slot_t *sl = &g_udp_rx_q[g_udp_rx_head];
            sl->valid    = true;
            sl->src_ip   = ip->src_ip;
            sl->src_port = sport;
            sl->len      = plen;
            memcpy(sl->data, pay, plen);
            g_udp_rx_head = next;
        }
    }
}

static bool tcp_send_seg_seq_c(tcp_conn_t *c, uint32_t seq_num, uint8_t flags, const void *payload, uint16_t plen, bool advance_nxt) {
    uint8_t seg[1460];
    bool is_syn = ((flags & (TCP_FLAG_SYN | TCP_FLAG_ACK)) == TCP_FLAG_SYN && plen == 0);
    uint16_t hlen = is_syn ? 24U : (uint16_t)sizeof(tcp_hdr_t);
    if (hlen + plen > sizeof(seg)) return false;
    tcp_hdr_t *t = (tcp_hdr_t *)seg;
    memset(t, 0, hlen);
    t->src_port = htons(c->local_port);
    t->dst_port = htons(c->remote_port);
    t->seq      = htonl(seq_num);
    t->ack      = htonl(c->rcv_nxt);
    t->data_off = is_syn ? 0x60 : 0x50; /* 24 bytes w/ MSS on SYN, else 20 */
    t->flags    = flags;
    uint32_t cap = c->rx_target ? c->rx_cap : c->def_rx_cap;
    uint32_t avail = (cap > c->rx_len + 1U) ? (cap - 1U - c->rx_len) : 0U;
    uint16_t win = (avail > 4096U) ? 4096U : (uint16_t)avail;
    t->window   = htons(win);
    if (is_syn) {
        /* Standard MSS = 1360 bytes for mobile/RNDIS NAT friendliness */
        seg[20] = 0x02; seg[21] = 0x04;
        seg[22] = (uint8_t)(1360 >> 8);
        seg[23] = (uint8_t)(1360 & 0xFF);
    }
    if (plen > 0) memcpy(seg + hlen, payload, plen);
    t->checksum = htons(tcp_checksum(g_cfg.ip, c->remote_ip, seg, hlen + plen));
    bool sent = ipv4_send(c->remote_ip, IP_PROTO_TCP, seg, (uint16_t)(hlen + plen), false);
    if (sent && advance_nxt) {
        uint32_t seq_end = seq_num + plen;
        if (flags & TCP_FLAG_SYN) seq_end++;
        if (flags & TCP_FLAG_FIN) seq_end++;
        if (SEQ_GT(seq_end, c->snd_nxt)) {
            c->snd_nxt = seq_end;
        }
    }
    return sent;
}

static bool tcp_send_seg_c(tcp_conn_t *c, uint8_t flags, const void *payload, uint16_t plen) {
    return tcp_send_seg_seq_c(c, c->snd_nxt, flags, payload, plen, true);
}

static void tcp_deliver_in_order_c(tcp_conn_t *c, const uint8_t *pay, uint16_t plen) {
    uint8_t *dst = c->rx_target ? c->rx_target : c->def_rx_buf;
    uint32_t cap = c->rx_target ? c->rx_cap : c->def_rx_cap;
    if (!dst || cap == 0U) { c->rcv_nxt += plen; return; }
    uint32_t space = (cap > c->rx_len + 1U) ? (cap - 1U - c->rx_len) : 0U;
    uint32_t take = (plen < space) ? plen : space;
    if (take > 0) {
        memcpy(dst + c->rx_len, pay, take);
        c->rx_len += take;
        dst[c->rx_len] = '\0';
    }
    if (!c->rx_target && take < plen) {
        c->rcv_nxt += take;
    } else {
        c->rcv_nxt += plen;
    }
}

static void tcp_drain_ooo_c(tcp_conn_t *c) {
    bool progressed = true;
    while (progressed) {
        progressed = false;
        for (int i = 0; i < TCP_OOO_SLOTS; i++) {
            if (!c->ooo[i].valid) continue;
            uint32_t s = c->ooo[i].seq;
            uint16_t l = c->ooo[i].len;
            if (SEQ_LEQ(s + l, c->rcv_nxt)) {
                c->ooo[i].valid = false;
                continue;
            }
            if (SEQ_LEQ(s, c->rcv_nxt) && SEQ_GT(s + l, c->rcv_nxt)) {
                uint32_t skip = c->rcv_nxt - s;
                uint16_t rem  = (uint16_t)(l - skip);
                tcp_deliver_in_order_c(c, c->ooo[i].data + skip, rem);
                c->ooo[i].valid = false;
                progressed = true;
            }
        }
    }
}

static void handle_tcp(const ipv4_hdr_t *ip, const uint8_t *buf, uint16_t len) {
    if (len < sizeof(tcp_hdr_t)) return;
    g_tcp_rx_total++;
    const tcp_hdr_t *t = (const tcp_hdr_t *)buf;
    uint16_t sport = ntohs(t->src_port);
    uint16_t dport = ntohs(t->dst_port);

    tcp_conn_t *c = NULL;
    for (int i = 0; i < 2; i++) {
        if (g_tcp_slots[i].state != TCP_CLOSED &&
            ip->src_ip == g_tcp_slots[i].remote_ip &&
            sport == g_tcp_slots[i].remote_port &&
            dport == g_tcp_slots[i].local_port) {
            c = &g_tcp_slots[i];
            break;
        }
    }
    if (!c) return;

    uint16_t hlen = (uint16_t)((t->data_off >> 4) * 4);
    if (hlen < 20 || hlen > len) return;
    const uint8_t *pay = buf + hlen;
    uint16_t plen = (uint16_t)(len - hlen);
    uint32_t seq = ntohl(t->seq);
    uint32_t ack = ntohl(t->ack);

    if (t->flags & TCP_FLAG_RST) {
        c->peer_rst = true;
        c->state = TCP_CLOSED;
        return;
    }

    if (c->state == TCP_SYN_SENT) {
        if ((t->flags & (TCP_FLAG_SYN | TCP_FLAG_ACK)) == (TCP_FLAG_SYN | TCP_FLAG_ACK)) {
            if (SEQ_GT(ack, c->snd_una) && SEQ_LEQ(ack, c->snd_nxt)) {
                c->snd_una = ack;
            }
            uint32_t rtt = timer_get_ms() - c->syn_tx_ms;
            if (rtt < 50U) rtt = 50U;
            if (rtt > 1000U) rtt = 1000U;
            c->rto_ms = (rtt * 3U < 350U) ? 350U : (rtt * 3U > 2000U ? 2000U : rtt * 3U);
            c->rcv_nxt = seq + 1U;
            c->state = TCP_ESTABLISHED;
            tcp_send_seg_c(c, TCP_FLAG_ACK, NULL, 0);
        }
        return;
    }

    if (t->flags & TCP_FLAG_ACK) {
        if (SEQ_GT(ack, c->snd_una) && SEQ_LEQ(ack, c->snd_nxt)) {
            c->snd_una = ack;
        }
    }

    if (c->state == TCP_ESTABLISHED || c->state == TCP_FIN_WAIT) {
        if (plen > 0) {
            if (seq == c->rcv_nxt) {
                tcp_deliver_in_order_c(c, pay, plen);
                tcp_drain_ooo_c(c);
                tcp_send_seg_c(c, TCP_FLAG_ACK, NULL, 0);
            } else if (SEQ_LT(seq, c->rcv_nxt) && SEQ_GT(seq + plen, c->rcv_nxt)) {
                uint32_t skip = c->rcv_nxt - seq;
                tcp_deliver_in_order_c(c, pay + skip, (uint16_t)(plen - skip));
                tcp_drain_ooo_c(c);
                tcp_send_seg_c(c, TCP_FLAG_ACK, NULL, 0);
            } else if (SEQ_GT(seq, c->rcv_nxt) && (seq - c->rcv_nxt) <= 16384U && plen <= 1460U) {
                g_tcp_ooo_rx++;
                bool stored = false;
                for (int i = 0; i < TCP_OOO_SLOTS; i++) {
                    if (c->ooo[i].valid && c->ooo[i].seq == seq) { stored = true; break; }
                }
                if (!stored) {
                    for (int i = 0; i < TCP_OOO_SLOTS; i++) {
                        if (!c->ooo[i].valid) {
                            c->ooo[i].valid = true;
                            c->ooo[i].seq = seq;
                            c->ooo[i].len = plen;
                            memcpy(c->ooo[i].data, pay, plen);
                            break;
                        }
                    }
                }
                /* Immediate Dup-ACK signals server Fast Retransmit */
                tcp_send_seg_c(c, TCP_FLAG_ACK, NULL, 0);
            } else {
                /* Duplicate packet (our previous ACK was lost) */
                tcp_send_seg_c(c, TCP_FLAG_ACK, NULL, 0);
            }
        }
        if (t->flags & TCP_FLAG_FIN) {
            if (seq + plen == c->rcv_nxt || SEQ_LEQ(seq + plen, c->rcv_nxt)) {
                if (seq + plen == c->rcv_nxt) c->rcv_nxt++;
                c->peer_fin = true;
                tcp_send_seg_c(c, TCP_FLAG_ACK, NULL, 0);
                c->state = TCP_CLOSED;
            }
        }
    }
}

static void on_eth_rx(const uint8_t *frame, uint16_t len) {
    if (len < sizeof(eth_hdr_t)) return;
    const eth_hdr_t *eh = (const eth_hdr_t *)frame;
    uint16_t etype = ntohs(eh->ethertype);
    const uint8_t *pay = frame + sizeof(eth_hdr_t);
    uint16_t plen = (uint16_t)(len - sizeof(eth_hdr_t));

    if (etype == ETH_TYPE_ARP) {
        handle_arp(pay, plen);
    } else if (etype == ETH_TYPE_IPV4) {
        if (plen < sizeof(ipv4_hdr_t)) return;
        const ipv4_hdr_t *ip = (const ipv4_hdr_t *)pay;
        uint16_t ihl = (uint16_t)((ip->ver_ihl & 0x0F) * 4);
        if (ihl < 20 || ihl > plen) return;
        uint16_t total = ntohs(ip->len);
        if (total > plen) total = plen;
        if (total < ihl) return;

        /* Learn sender MAC for replies */
        if (ip->src_ip != 0) arp_store(ip->src_ip, eh->src);

        const uint8_t *l4 = pay + ihl;
        uint16_t l4len = (uint16_t)(total - ihl);
        if (ip->proto == IP_PROTO_ICMP) handle_icmp(ip, l4, l4len);
        else if (ip->proto == IP_PROTO_UDP) handle_udp(ip, l4, l4len);
        else if (ip->proto == IP_PROTO_TCP) handle_tcp(ip, l4, l4len);
    }
}

/* -------------------------------------------------------------------------- */
/* Init                                                                       */
/* -------------------------------------------------------------------------- */
static void activate_usb_nic(void) {
    memset(g_arp, 0, sizeof(g_arp));
    g_nic_type = NIC_USB_NET;
    g_cfg.nic_present = true;
    g_cfg.ip = 0;
    g_cfg.mask = 0;
    g_cfg.gateway = 0;
    g_cfg.dns = 0;
    g_cfg.dhcp_active = false;
    k_strncpy(g_cfg.nic_name, usbnet_get_name(), sizeof(g_cfg.nic_name));
    usbnet_get_mac(g_cfg.mac);
}

void net_background_tick(void) {
    static uint32_t last_auto_dhcp_ms = 0;
    if (g_nic_type == NIC_RTL8139 && rtl8139_link_up()) {
        if (g_cfg.ip == 0 && (timer_get_ms() - last_auto_dhcp_ms) > 6000U) {
            last_auto_dhcp_ms = timer_get_ms();
            net_dhcp_discover(false);
        }
        return;
    }
    if (g_nic_type == NIC_RTL8169 && rtl8169_link_up()) {
        if (g_cfg.ip == 0 && (timer_get_ms() - last_auto_dhcp_ms) > 6000U) {
            last_auto_dhcp_ms = timer_get_ms();
            net_dhcp_discover(false);
        }
        return;
    }
    if (g_nic_type == NIC_WIFI && g_wifi_ops && g_wifi_ops->link_up && g_wifi_ops->link_up()) {
        return;
    }

    if (g_nic_type == NIC_USB_NET) {
        usbnet_background_tick(on_eth_rx);
        if (!usbnet_is_present()) {
            /* Cleanly drop USB link without wiping state or doing a blocking full PCI/EHCI rescan */
            g_nic_type = NIC_NONE;
            g_cfg.nic_present = false;
            g_cfg.ip = 0;
            g_cfg.mask = 0;
            g_cfg.gateway = 0;
            g_cfg.dns = 0;
            g_cfg.dhcp_active = false;
            k_strcpy(g_cfg.nic_name, "USB desconectado");
        }
        return;
    }

    if (usbnet_background_tick(on_eth_rx)) {
        activate_usb_nic();
    }
}

bool net_try_usb_tether(bool verbose) {
    if (g_nic_type == NIC_RTL8139 && rtl8139_link_up()) return false;
    if (g_nic_type == NIC_RTL8169 && rtl8169_link_up()) return false;

    if (verbose) {
        vga_puts_color("[USB] Buscando celular Android nas portas EHCI...\n",
                       vga_get_theme()->accent);
    }
    if (usbnet_init(on_eth_rx, verbose)) {
        activate_usb_nic();
        return true;
    }

    if (verbose && usbnet_has_pending_phone()) {
        vga_puts_color("\n[USB] Celular Android acordado! Olhe a tela do celular agora:\n",
                       vga_get_theme()->prompt);
        vga_puts("      1. Abra a notificacao USB -> toque em 'Ancoragem USB'\n");
        vga_puts("      2. Aguardando ate 20s automaticamente (ESC cancela)...\n");

        uint32_t t0 = timer_get_ms();
        while ((timer_get_ms() - t0) < 20000U) {
            if (usbnet_background_tick(on_eth_rx)) {
                activate_usb_nic();
                vga_puts_color("[USB] Ancoragem USB detectada! Obtendo IP...\n",
                               vga_get_theme()->prompt);
                return true;
            }
            if (kbd_has_key()) {
                uint8_t k = kbd_getc_nonblock();
                if (k == KEY_ESC || k == KEY_CTRL_C || k == 'q' || k == 'Q') break;
            }
            timer_sleep_ms(120);
        }
    }

    if (verbose) {
        vga_puts_color("[USB] Nenhum tether Android RNDIS/CDC-ECM ativo.\n", vga_get_theme()->warn);
    }
    return false;
}

void net_init(void) {
    memset(&g_cfg, 0, sizeof(g_cfg));
    memset(g_arp, 0, sizeof(g_arp));
    memset(g_tcp_slots, 0, sizeof(g_tcp_slots));
    g_nic_type = NIC_NONE;

    if (rtl8139_init(on_eth_rx)) {
        g_nic_type = NIC_RTL8139;
        g_cfg.nic_present = true;
        k_strcpy(g_cfg.nic_name, "Realtek RTL8139 (PCI)");
        rtl8139_get_mac(g_cfg.mac);
    } else if (rtl8169_init(on_eth_rx)) {
        g_nic_type = NIC_RTL8169;
        g_cfg.nic_present = true;
        uint16_t did = 0;
        rtl8169_get_stats(NULL, NULL, NULL, NULL, &did);
        if (did == 0x8136) k_strcpy(g_cfg.nic_name, "Realtek RTL8101E/8136");
        else if (did == 0x8168) k_strcpy(g_cfg.nic_name, "Realtek RTL8168 GbE");
        else k_strcpy(g_cfg.nic_name, "Realtek RTL8169 GbE");
        rtl8169_get_mac(g_cfg.mac);
    } else if (!usbnet_init(on_eth_rx, false)) {
        k_strcpy(g_cfg.nic_name, "Nenhuma NIC / Sem USB Tether");
        return;
    } else {
        g_nic_type = NIC_USB_NET;
        g_cfg.nic_present = true;
        k_strncpy(g_cfg.nic_name, usbnet_get_name(), sizeof(g_cfg.nic_name));
        usbnet_get_mac(g_cfg.mac);
    }
}

/* -------------------------------------------------------------------------- */
/* DHCP Client                                                                */
/* -------------------------------------------------------------------------- */
bool net_dhcp_discover(bool verbose) {
    const vga_theme_t *t = vga_get_theme();
    if (verbose && (!g_cfg.nic_present || !net_link_up())) {
        net_try_usb_tether(verbose);
    }
    if (!g_cfg.nic_present || !net_link_up()) {
        if (verbose) vga_puts_color("Erro: Sem cabo RJ-45 e sem Ancoragem USB.\n", t->err);
        return false;
    }

    g_dhcp_xid = 0xAE740000U ^ timer_get_ticks() ^ ((uint32_t)g_cfg.mac[5] << 8);
    g_dhcp_got_offer = false;
    g_dhcp_got_ack   = false;
    g_dhcp_got_nak   = false;
    g_dhcp_offered_lease = 0;

    if (verbose) vga_puts("DHCP: Enviando DISCOVER pela rede...\n");

    dhcp_pkt_t p;
    memset(&p, 0, sizeof(p));
    p.op = 1; p.htype = 1; p.hlen = 6;
    p.xid = htonl(g_dhcp_xid);
    p.flags = htons(0x8000); /* Broadcast reply */
    memcpy(p.chaddr, g_cfg.mac, 6);
    p.magic = htonl(DHCP_MAGIC);
    int k = 0;
    p.options[k++] = 53; p.options[k++] = 1; p.options[k++] = 1; /* DISCOVER */
    p.options[k++] = 55; p.options[k++] = 4; p.options[k++] = 1; p.options[k++] = 3; p.options[k++] = 6; p.options[k++] = 51;
    p.options[k++] = 0xFF;

    for (int attempt = 0; attempt < 3 && !g_dhcp_got_offer; attempt++) {
        p.flags = (attempt == 1) ? htons(0x0000) : htons(0x8000);
        udp_send(0xFFFFFFFFU, 68, 67, &p, (uint16_t)(240 + k), true);
        uint32_t start = timer_get_ms();
        while ((timer_get_ms() - start) < 1500U) {
            mouse_poll();
            usb_hid_poll();
            kbd_poll_fallback();
            net_poll();
            hda_tick(timer_get_ms());
            if (g_dhcp_got_offer) break;
            if (kbd_check_ctrl_c()) return false;
            cpu_pause();
        }
    }

    if (!g_dhcp_got_offer) {
        if (verbose) vga_puts_color("DHCP: Sem resposta do roteador (verifique o cabo RJ-45).\n", t->warn);
        return false;
    }

    if (verbose) {
        vga_puts("DHCP: OFFER recebido -> IP ");
        vga_print_ip(g_dhcp_offered_ip);
        vga_puts("\nDHCP: Enviando REQUEST...\n");
    }

    memset(&p, 0, sizeof(p));
    p.op = 1; p.htype = 1; p.hlen = 6;
    p.xid = htonl(g_dhcp_xid);
    memcpy(p.chaddr, g_cfg.mac, 6);
    p.magic = htonl(DHCP_MAGIC);
    k = 0;
    p.options[k++] = 53; p.options[k++] = 1; p.options[k++] = 3; /* REQUEST */
    p.options[k++] = 50; p.options[k++] = 4; memcpy(&p.options[k], &g_dhcp_offered_ip, 4); k += 4;
    p.options[k++] = 54; p.options[k++] = 4; memcpy(&p.options[k], &g_dhcp_offered_srv, 4); k += 4;
    p.options[k++] = 55; p.options[k++] = 4; p.options[k++] = 1; p.options[k++] = 3; p.options[k++] = 6; p.options[k++] = 51;
    p.options[k++] = 0xFF;

    for (int attempt = 0; attempt < 3 && !g_dhcp_got_ack && !g_dhcp_got_nak; attempt++) {
        p.flags = (attempt == 1) ? htons(0x0000) : htons(0x8000);
        udp_send(0xFFFFFFFFU, 68, 67, &p, (uint16_t)(240 + k), true);
        uint32_t start = timer_get_ms();
        while ((timer_get_ms() - start) < 1500U) {
            mouse_poll();
            usb_hid_poll();
            kbd_poll_fallback();
            net_poll();
            hda_tick(timer_get_ms());
            if (g_dhcp_got_ack || g_dhcp_got_nak) break;
            if (kbd_check_ctrl_c()) return false;
            cpu_pause();
        }
    }

    if (g_dhcp_got_nak || !g_dhcp_got_ack) {
        if (verbose) vga_puts_color(g_dhcp_got_nak ? "DHCP: Servidor recusou (NAK).\n" : "DHCP: Timeout aguardando ACK.\n", t->warn);
        return false;
    }

    if (verbose) {
        vga_puts_color("DHCP: Conectado com sucesso!\n", t->prompt);
        net_print_ifconfig();
    }
    return true;
}

/* -------------------------------------------------------------------------- */
/* DNS Client (RFC 1035 with TTL Cache & RCODE validation)                    */
/* -------------------------------------------------------------------------- */
static bool dns_cache_lookup(const char *hostname, uint32_t *out_ip) {
    uint32_t now = timer_get_ms();
    for (int i = 0; i < DNS_CACHE_SIZE; i++) {
        if (!g_dns_cache[i].valid) continue;
        if ((int32_t)(g_dns_cache[i].expires_ms - now) <= 0) {
            g_dns_cache[i].valid = false;
            continue;
        }
        if (k_strcasecmp(g_dns_cache[i].name, hostname) == 0) {
            *out_ip = g_dns_cache[i].ip;
            g_dns_cache_hits++;
            return true;
        }
    }
    return false;
}

static void dns_cache_store(const char *hostname, uint32_t ip, uint32_t ttl_sec) {
    if (k_strlen(hostname) >= sizeof(g_dns_cache[0].name)) return;
    if (ttl_sec < 30U) ttl_sec = 30U;
    if (ttl_sec > 3600U) ttl_sec = 3600U;
    uint32_t exp_ms = timer_get_ms() + ttl_sec * 1000U;
    int slot = -1;
    for (int i = 0; i < DNS_CACHE_SIZE; i++) {
        if (g_dns_cache[i].valid && k_strcasecmp(g_dns_cache[i].name, hostname) == 0) {
            slot = i; break;
        }
        if (!g_dns_cache[i].valid && slot < 0) slot = i;
    }
    if (slot < 0) slot = (int)(timer_get_ticks() % DNS_CACHE_SIZE);
    g_dns_cache[slot].valid = true;
    k_strncpy(g_dns_cache[slot].name, hostname, sizeof(g_dns_cache[slot].name));
    g_dns_cache[slot].ip = ip;
    g_dns_cache[slot].ttl_sec = ttl_sec;
    g_dns_cache[slot].expires_ms = exp_ms;
}

bool net_dns_resolve(const char *hostname, uint32_t *out_ip, bool verbose) {
    if (k_parse_ip(hostname, out_ip)) return true;
    if (dns_cache_lookup(hostname, out_ip)) {
        if (verbose) {
            vga_puts(hostname);
            vga_puts(" -> ");
            vga_print_ip(*out_ip);
            vga_puts(" (cache DNS)\n");
        }
        return true;
    }
    const vga_theme_t *t = vga_get_theme();
    if (!g_cfg.nic_present || g_cfg.ip == 0) {
        if (verbose) vga_puts_color("Rede nao configurada. Use 'dhcp' ou 'setip'.\n", t->err);
        return false;
    }

    uint8_t pkt[256];
    memset(pkt, 0, sizeof(pkt));
    g_dns_wait_id = (uint16_t)(0x2200 + (timer_get_ticks() & 0x0FFF));
    g_dns_got_reply = false;
    g_dns_reply_err = 0;
    g_dns_result_ip = 0;
    g_dns_result_ttl = 300;

    dns_hdr_t *dh = (dns_hdr_t *)pkt;
    dh->id      = htons(g_dns_wait_id);
    dh->flags   = htons(0x0100); /* Recursion Desired */
    dh->qdcount = htons(1);

    uint16_t pos = sizeof(dns_hdr_t);
    const char *p = hostname;
    while (*p && pos < 200) {
        uint16_t len_pos = pos++;
        uint8_t llen = 0;
        while (*p && *p != '.' && pos < 200) {
            pkt[pos++] = (uint8_t)*p++;
            llen++;
        }
        pkt[len_pos] = llen;
        if (*p == '.') p++;
    }
    pkt[pos++] = 0;
    pkt[pos++] = 0; pkt[pos++] = 1; /* QTYPE = A */
    pkt[pos++] = 0; pkt[pos++] = 1; /* QCLASS = IN */

    uint16_t sport = g_ephemeral_port++;
    if (g_ephemeral_port > 60000) g_ephemeral_port = 49152;

    uint32_t dns_list[3];
    int dns_cnt = 0;
    if (g_cfg.dns != 0) dns_list[dns_cnt++] = g_cfg.dns;
    uint32_t d_goog = 0, d_cf = 0;
    k_parse_ip("8.8.8.8", &d_goog);
    k_parse_ip("1.1.1.1", &d_cf);
    if (d_goog != g_cfg.dns) dns_list[dns_cnt++] = d_goog;
    if (d_cf != g_cfg.dns)   dns_list[dns_cnt++] = d_cf;

    for (int di = 0; di < dns_cnt && !g_dns_got_reply; di++) {
        uint32_t target_dns = dns_list[di];
        int tries = (di == 0) ? 2 : 1;
        for (int attempt = 0; attempt < tries && !g_dns_got_reply; attempt++) {
            g_dns_reply_err = 0;
            udp_send(target_dns, sport, 53, pkt, pos, false);
            uint32_t start = timer_get_ms();
            while ((timer_get_ms() - start) < 1600) {
                net_poll();
                if (g_dns_got_reply || g_dns_reply_err != 0) break;
                if (kbd_check_ctrl_c()) return false;
                cpu_pause();
            }
            if (g_dns_reply_err == 3) break; /* NXDOMAIN: no point retrying same resolver */
        }
    }

    if (!g_dns_got_reply) {
        if (verbose) {
            vga_puts_color(g_dns_reply_err == 3 ? "DNS NXDOMAIN: Dominio inexistente: " : "DNS: Falha ao resolver ", t->err);
            vga_puts(hostname); vga_putc('\n');
        }
        return false;
    }
    dns_cache_store(hostname, g_dns_result_ip, g_dns_result_ttl);
    *out_ip = g_dns_result_ip;
    if (verbose) {
        vga_puts(hostname);
        vga_puts(" -> ");
        vga_print_ip(*out_ip);
        vga_puts(" (TTL="); vga_print_dec(g_dns_result_ttl); vga_puts("s)\n");
    }
    return true;
}

/* -------------------------------------------------------------------------- */
/* ICMP Ping                                                                  */
/* -------------------------------------------------------------------------- */
void net_ping(const char *target, int count) {
    const vga_theme_t *t = vga_get_theme();
    if (!g_cfg.nic_present || g_cfg.ip == 0) {
        vga_puts_color("Rede sem IP. Conecte o cabo e rode 'dhcp' primeiro.\n", t->err);
        return;
    }
    uint32_t dst_ip = 0;
    if (!net_dns_resolve(target, &dst_ip, true)) return;

    vga_puts("PING "); vga_puts(target); vga_puts(" (");
    vga_print_ip(dst_ip); vga_puts(") 32 bytes de dados (Ctrl+C para parar):\n");

    int sent = 0, recv = 0;
    for (int seq = 1; seq <= count; seq++) {
        if (kbd_check_ctrl_c()) break;

        uint8_t pkt[40];
        icmp_hdr_t *ic = (icmp_hdr_t *)pkt;
        ic->type = 8;
        ic->code = 0;
        ic->id   = htons(0xA700);
        ic->seq  = htons((uint16_t)seq);
        for (int i = 0; i < 32; i++) pkt[8 + i] = (uint8_t)('A' + (i % 26));
        ic->checksum = 0;
        ic->checksum = htons(net_checksum(pkt, sizeof(pkt)));

        g_icmp_wait_id   = 0xA700;
        g_icmp_wait_seq  = (uint16_t)seq;
        g_icmp_got_reply = false;

        uint32_t t0 = timer_get_ms();
        bool ok = ipv4_send(dst_ip, IP_PROTO_ICMP, pkt, sizeof(pkt), false);
        sent++;
        if (!ok) {
            vga_puts_color("  Falha ARP/rota para destino.\n", t->warn);
        } else {
            while ((timer_get_ms() - t0) < 1500) {
                net_poll();
                if (g_icmp_got_reply) break;
                if (kbd_check_ctrl_c()) goto done;
                cpu_pause();
            }
            if (g_icmp_got_reply) {
                uint32_t rtt = timer_get_ms() - t0;
                recv++;
                vga_puts_color("  Resposta de ", t->prompt);
                vga_print_ip(g_icmp_reply_src);
                vga_puts(": seq="); vga_print_dec((uint32_t)seq);
                vga_puts(" ttl="); vga_print_dec(g_icmp_reply_ttl);
                vga_puts(" tempo="); vga_print_dec(rtt); vga_puts("ms\n");
            } else {
                vga_puts_color("  Timeout esperando resposta ICMP.\n", t->warn);
            }
        }
        if (seq < count) timer_sleep_ms(600);
    }
done:
    vga_puts("Estatisticas: "); vga_print_dec((uint32_t)sent);
    vga_puts(" enviados, "); vga_print_dec((uint32_t)recv);
    vga_puts(" recebidos.\n");
}

/* -------------------------------------------------------------------------- */
/* TCP Client Helpers                                                         */
/* -------------------------------------------------------------------------- */
static bool tcp_connect_slot(int slot, uint32_t dst_ip, uint16_t port, uint8_t *ext_buf, uint32_t ext_cap) {
    if (slot < 0 || slot > 1) return false;
    tcp_conn_t *c = &g_tcp_slots[slot];
    memset(c, 0, sizeof(*c));
    c->def_rx_buf  = tcp_slot_def_buf(slot, &c->def_rx_cap);
    c->rx_target   = ext_buf;
    c->rx_cap      = ext_buf ? ext_cap : c->def_rx_cap;
    c->remote_ip   = dst_ip;
    c->remote_port = port;
    c->local_port  = g_ephemeral_port++;
    if (g_ephemeral_port > 60000) g_ephemeral_port = 49152;
    uint32_t isn   = 0x10000000U + ((timer_get_ticks() + (uint32_t)slot * 777U) * 12345U);
    c->snd_una     = isn;
    c->snd_nxt     = isn;
    c->rto_ms      = 650U;
    c->state       = TCP_SYN_SENT;

    char ipb[20], rxb[12], pb[8];
    k_format_ip(dst_ip, ipb);
    k_utoa(port, pb, 10);

    uint32_t tcp_rx_before = g_tcp_rx_total;
    bool any_tx = false;
    uint32_t t0 = timer_get_ms();
    uint32_t next_syn = 0;
    int syn_sent = 0;

    while ((timer_get_ms() - t0) < 6500U) {
        uint32_t elapsed = timer_get_ms() - t0;
        if (syn_sent < 3 && elapsed >= next_syn) {
            if (syn_sent > 0) g_tcp_retrans_tx++;
            c->syn_tx_ms = timer_get_ms();
            if (tcp_send_seg_seq_c(c, isn, TCP_FLAG_SYN, NULL, 0, true)) {
                any_tx = true;
            }
            syn_sent++;
            next_syn = (syn_sent == 1) ? 1500U : 3300U;
        }
        net_poll();
        if (c->state == TCP_ESTABLISHED) {
            k_strcpy(g_last_tcp_err, "OK");
            return true;
        }
        if (c->peer_rst) {
            k_strcpy(g_last_tcp_err, "TCP RST de ");
            k_strcat(g_last_tcp_err, ipb);
            k_strcat(g_last_tcp_err, ":");
            k_strcat(g_last_tcp_err, pb);
            return false;
        }
        if (kbd_check_ctrl_c()) {
            k_strcpy(g_last_tcp_err, "Cancelado pelo usuario.");
            c->state = TCP_CLOSED;
            return false;
        }
        cpu_pause();
    }

    c->state = TCP_CLOSED;
    if (!any_tx) {
        uint8_t dummy_mac[6];
        uint32_t nh = route_next_hop(dst_ip);
        if (!arp_lookup(nh, dummy_mac)) {
            k_strcpy(g_last_tcp_err, "ARP gateway falhou antes de TCP ");
        } else {
            k_strcpy(g_last_tcp_err, "Falha TX USB/NIC em ");
        }
        k_strcat(g_last_tcp_err, ipb);
    } else {
        k_utoa(g_tcp_rx_total - tcp_rx_before, rxb, 10);
        k_strcpy(g_last_tcp_err, "Timeout 3x SYN ");
        k_strcat(g_last_tcp_err, ipb);
        k_strcat(g_last_tcp_err, ":");
        k_strcat(g_last_tcp_err, pb);
        k_strcat(g_last_tcp_err, " rx=");
        k_strcat(g_last_tcp_err, rxb);
    }
    return false;
}

static bool tcp_connect_buf(uint32_t dst_ip, uint16_t port, uint8_t *ext_buf, uint32_t ext_cap) {
    return tcp_connect_slot(0, dst_ip, port, ext_buf, ext_cap);
}

static bool tcp_connect(uint32_t dst_ip, uint16_t port) {
    return tcp_connect_slot(0, dst_ip, port, NULL, 0);
}

static void tcp_close_slot(int slot) {
    if (slot < 0 || slot > 1) return;
    tcp_conn_t *c = &g_tcp_slots[slot];
    if (c->state == TCP_ESTABLISHED) {
        c->state = TCP_FIN_WAIT;
        uint32_t fin_seq = c->snd_nxt;
        tcp_send_seg_seq_c(c, fin_seq, TCP_FLAG_FIN | TCP_FLAG_ACK, NULL, 0, true);
        uint32_t t0 = timer_get_ms();
        bool retried = false;
        while ((timer_get_ms() - t0) < 950U && c->state != TCP_CLOSED) {
            net_poll();
            if (!retried && (timer_get_ms() - t0) >= 450U && SEQ_LEQ(c->snd_una, fin_seq)) {
                g_tcp_retrans_tx++;
                tcp_send_seg_seq_c(c, fin_seq, TCP_FLAG_FIN | TCP_FLAG_ACK, NULL, 0, false);
                retried = true;
            }
            cpu_pause();
        }
    }
    c->state = TCP_CLOSED;
}

static void tcp_close(void) {
    tcp_close_slot(0);
}

bool net_tcp_open(uint32_t dst_ip, uint16_t port) {
    return tcp_connect(dst_ip, port);
}

bool net_tcp_is_open(void) {
    return g_tcp.state == TCP_ESTABLISHED;
}

static bool tcp_send_slot(int slot, const void *data, uint16_t len) {
    if (slot < 0 || slot > 1) return false;
    tcp_conn_t *c = &g_tcp_slots[slot];
    if (c->state != TCP_ESTABLISHED || !data) return false;
    const uint8_t *p = (const uint8_t *)data;
    uint16_t rem = len;
    while (rem > 0) {
        uint16_t chunk = rem > 1360 ? 1360 : rem;
        uint32_t seg_seq = c->snd_nxt;
        uint32_t target_ack = seg_seq + chunk;

        if (!tcp_send_seg_seq_c(c, seg_seq, TCP_FLAG_PSH | TCP_FLAG_ACK, p, chunk, true)) {
            k_strcpy(g_last_tcp_err, "TCP TX falhou no driver NIC.");
            return false;
        }

        uint32_t rto = c->rto_ms ? c->rto_ms : 600U;
        bool acked = false;
        for (int attempt = 0; attempt <= 4; attempt++) {
            uint32_t t0 = timer_get_ms();
            while ((timer_get_ms() - t0) < rto) {
                net_poll();
                if (SEQ_GEQ(c->snd_una, target_ack)) {
                    acked = true;
                    break;
                }
                if (c->peer_rst || c->state == TCP_CLOSED) {
                    k_strcpy(g_last_tcp_err, "Conexao encerrada durante envio TCP.");
                    return false;
                }
                if (kbd_check_ctrl_c()) return false;
                cpu_pause();
            }
            if (acked) break;
            if (attempt < 4) {
                /* Retransmit strictly unacknowledged tail with exponential backoff */
                uint32_t acked_off = SEQ_GT(c->snd_una, seg_seq) ? (c->snd_una - seg_seq) : 0U;
                if (acked_off < chunk) {
                    g_tcp_retrans_tx++;
                    tcp_send_seg_seq_c(c, seg_seq + acked_off, TCP_FLAG_PSH | TCP_FLAG_ACK,
                                       p + acked_off, (uint16_t)(chunk - acked_off), false);
                }
                rto = (rto * 2U > 2200U) ? 2200U : (rto * 2U);
            }
        }
        if (!acked) {
            k_strcpy(g_last_tcp_err, "TCP timeout aguardando ACK (4x retrans).");
            return false;
        }
        p += chunk;
        rem = (uint16_t)(rem - chunk);
    }
    return true;
}

bool net_tcp_send(const void *data, uint16_t len) {
    return tcp_send_slot(0, data, len);
}

static int tcp_recv_slot(int slot, uint8_t *out, uint32_t max_len, uint32_t timeout_ms) {
    if (slot < 0 || slot > 1 || !out || max_len == 0) return -1;
    tcp_conn_t *c = &g_tcp_slots[slot];
    uint8_t *buf = c->rx_target ? c->rx_target : c->def_rx_buf;
    if (!buf) return -1;
    uint32_t t0 = timer_get_ms();
    while (c->rx_len == 0) {
        net_poll();
        if (c->rx_len > 0) break;
        if (c->peer_rst) return -1;
        if (c->peer_fin || c->state == TCP_CLOSED) return 0;
        if ((timer_get_ms() - t0) >= timeout_ms) return -2; /* timeout */
        if (kbd_check_ctrl_c()) return -1;
        cpu_pause();
    }
    uint32_t take = c->rx_len < max_len ? c->rx_len : max_len;
    memcpy(out, buf, take);
    if (take < c->rx_len) {
        memmove(buf, buf + take, c->rx_len - take);
        c->rx_len -= take;
    } else {
        c->rx_len = 0;
    }
    buf[c->rx_len] = '\0';
    return (int)take;
}

int net_tcp_recv(uint8_t *out, uint32_t max_len, uint32_t timeout_ms) {
    return tcp_recv_slot(0, out, max_len, timeout_ms);
}

void net_tcp_close_conn(void) {
    tcp_close_slot(0);
}

bool net_tcp_probe_port(const char *host, uint16_t port, char *out_msg, uint32_t msg_cap) {
    if (!out_msg || msg_cap < 16) return false;
    if (!g_cfg.nic_present || g_cfg.ip == 0) {
        k_strncpy(out_msg, "Sem rede/IP (use DHCP ou USB).", msg_cap);
        return false;
    }
    uint32_t ip = 0;
    if (!net_dns_resolve(host, &ip, false)) {
        k_strncpy(out_msg, "DNS falhou para o destino.", msg_cap);
        return false;
    }
    if (!tcp_connect(ip, port)) {
        k_strncpy(out_msg, "Porta fechada / sem resposta.", msg_cap);
        return false;
    }
    tcp_close();
    char ipb[20], pb[10];
    k_format_ip(ip, ipb);
    k_utoa(port, pb, 10);
    k_strncpy(out_msg, "TCP OK! Conectou em ", msg_cap);
    k_strcat(out_msg, ipb);
    k_strcat(out_msg, ":");
    k_strcat(out_msg, pb);
    return true;
}

void net_tcp_probe(const char *target, uint16_t port, const char *send_line) {
    const vga_theme_t *t = vga_get_theme();
    uint32_t ip = 0;
    if (!net_dns_resolve(target, &ip, true)) return;
    vga_puts("TCP: Conectando em "); vga_print_ip(ip);
    vga_putc(':'); vga_print_dec(port); vga_puts("...\n");

    if (!tcp_connect(ip, port)) {
        vga_puts_color("TCP: Falha na conexao (porta fechada ou timeout).\n", t->err);
        return;
    }
    vga_puts_color("TCP: Conectado!\n", t->prompt);
    if (send_line && send_line[0]) {
        char buf[256];
        k_strncpy(buf, send_line, 250);
        k_strcat(buf, "\r\n");
        net_tcp_send(buf, (uint16_t)k_strlen(buf));
    }
    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 2500 && g_tcp.state != TCP_CLOSED) {
        net_poll();
        if (kbd_check_ctrl_c()) break;
        cpu_pause();
    }
    if (g_tcp.rx_len > 0) {
        uint32_t show = (g_tcp.rx_len > 800) ? 800 : g_tcp.rx_len;
        for (uint32_t i = 0; i < show; i++) {
            char c = (char)g_tcp.def_rx_buf[i];
            if (c == '\r') continue;
            if (c == '\n' || k_isprint(c)) vga_putc(c);
        }
        vga_putc('\n');
    } else {
        vga_puts("(sem dados recebidos)\n");
    }
    tcp_close();
}

/* -------------------------------------------------------------------------- */
/* HTTP/1.1 Browser / Curl Client                                             */
/* -------------------------------------------------------------------------- */
static void print_html_rendered(const char *text, uint32_t len) {
    bool in_tag = false;
    bool in_script = false;
    int line_count = 0;
    const vga_theme_t *t = vga_get_theme();

    for (uint32_t i = 0; i < len; i++) {
        char c = text[i];
        if (c == '<') {
            if (k_strncmp(text + i, "<script", 7) == 0 || k_strncmp(text + i, "<style", 6) == 0) in_script = true;
            else if (k_strncmp(text + i, "</script", 8) == 0 || k_strncmp(text + i, "</style", 7) == 0) in_script = false;
            else if (k_strncmp(text + i, "<br", 3) == 0 || k_strncmp(text + i, "</p", 3) == 0 ||
                     k_strncmp(text + i, "</h", 3) == 0 || k_strncmp(text + i, "</div", 5) == 0 ||
                     k_strncmp(text + i, "<li", 3) == 0) {
                vga_putc('\n');
                line_count++;
            }
            in_tag = true;
            continue;
        }
        if (c == '>') { in_tag = false; continue; }
        if (in_tag || in_script) continue;

        if (c == '&') {
            if (k_strncmp(text + i, "&amp;", 5) == 0)  { c = '&'; i += 4; }
            else if (k_strncmp(text + i, "&lt;", 4) == 0)   { c = '<'; i += 3; }
            else if (k_strncmp(text + i, "&gt;", 4) == 0)   { c = '>'; i += 3; }
            else if (k_strncmp(text + i, "&nbsp;", 6) == 0) { c = ' '; i += 5; }
            else if (k_strncmp(text + i, "&quot;", 6) == 0) { c = '"'; i += 5; }
        }
        if (c == '\r') continue;
        if (c == '\n') {
            line_count++;
        }
        if (c == '\n' || c == '\t' || k_isprint(c)) vga_putc(c);

        if (line_count >= 18) {
            vga_puts_color("\n-- [Espaco: continuar | Q: sair] --", t->accent);
            uint8_t k = kbd_getc();
            vga_putc('\n');
            if (k == 'q' || k == 'Q' || k == KEY_ESC || k == KEY_CTRL_C) return;
            line_count = 0;
        }
    }
    vga_putc('\n');
}

static http_resp_meta_t g_last_http_meta;

void net_http_get(const char *url, bool raw_mode) {
    const vga_theme_t *t = vga_get_theme();
    if (!g_cfg.nic_present || g_cfg.ip == 0) {
        vga_puts_color("Rede sem IP. Conecte o cabo RJ-45 e execute 'dhcp'.\n", t->err);
        return;
    }

    uint32_t rx_len = 0;
    int status = 0;
    char final_url[224];
    bool is_https = (k_strncmp(url, "https://", 8) == 0);
    if (is_https) {
        vga_puts_color("HTTPS/TLS 1.2: Conectando + validando certificado X.509...\n", t->accent);
    } else {
        vga_puts("HTTP/1.1 GET "); vga_puts(url); vga_puts("...\n");
    }

    uint32_t buf_cap = 65536U;
    uint8_t *dl_buf = (uint8_t *)kmalloc(buf_cap);
    if (!dl_buf) {
        vga_puts_color("Memoria heap insuficiente.\n", t->err);
        return;
    }

    if (!net_http_download_follow(url, dl_buf, buf_cap - 1U, &rx_len, &status, true,
                                  final_url, sizeof(final_url))) {
        if (k_strncmp(final_url, "https://", 8) == 0 || is_https) {
            vga_puts_color("TLS: ", t->err);
            vga_puts(tls_get_last_info()->error_msg);
            vga_putc('\n');
        } else {
            vga_puts_color("HTTP: Falha ao carregar pagina.\n", t->err);
        }
        kfree(dl_buf);
        return;
    }

    const tls_info_t *ti = tls_get_last_info();
    vga_puts_color("HTTP ", t->prompt);
    vga_print_dec((uint32_t)status);
    vga_puts(" | "); vga_print_dec(rx_len); vga_puts(" bytes");
    if (ti->active ? ti->was_chunked : g_last_http_meta.is_chunked) vga_puts(" [chunked]");
    if (ti->active ? ti->was_gzip    : g_last_http_meta.is_gzip)    vga_puts(" [gzip]");
    vga_putc('\n');
    if (k_strcmp(final_url, url) != 0) {
        vga_puts("URL final: "); vga_puts(final_url); vga_putc('\n');
    }

    if (ti->active) {
        vga_puts_color(ti->verified_chain ? "TLS OK: " : "TLS: ", ti->verified_chain ? t->prompt : t->warn);
        vga_puts(ti->cipher_name);
        if (ti->cert_cn[0]) { vga_puts(" | CN="); vga_puts(ti->cert_cn); }
        if (ti->root_ca_name[0]) { vga_puts(" | CA="); vga_puts(ti->root_ca_name); }
        vga_putc('\n');
    }
    vga_puts("----------------------------------------------------------------\n");
    if (!raw_mode) {
        print_html_rendered((const char *)dl_buf, rx_len);
    } else {
        for (uint32_t i = 0; i < rx_len && i < 2400U; i++) {
            char c = (char)dl_buf[i];
            if (c == '\r') continue;
            if (c == '\n' || k_isprint(c)) vga_putc(c);
        }
        vga_putc('\n');
    }
    kfree(dl_buf);
}

bool net_http_download(const char *url, uint8_t *out_buf, uint32_t max_len,
                       uint32_t *out_len, int *out_status, bool strip_headers, bool verbose) {
    if (out_len) *out_len = 0;
    if (out_status) *out_status = 0;
    memset(&g_last_http_meta, 0, sizeof(g_last_http_meta));
    if (!g_cfg.nic_present || g_cfg.ip == 0 || !out_buf || max_len < 64) return false;

    bool is_https = (k_strncmp(url, "https://", 8) == 0);
    const char *p = url;
    if (is_https) p += 8;
    else if (k_strncmp(p, "http://", 7) == 0) p += 7;

    char host[96];
    char path[160];
    uint16_t port = is_https ? 443 : 80;
    int hi = 0;
    while (*p && *p != '/' && *p != ':' && *p != '?' && hi < 94) host[hi++] = *p++;
    host[hi] = '\0';
    if (*p == ':') {
        p++;
        port = (uint16_t)k_atoi(p);
        while (*p && *p != '/' && *p != '?') p++;
    }
    if (*p == '/') {
        k_strncpy(path, p, sizeof(path));
    } else if (*p == '?') {
        path[0] = '/';
        k_strncpy(path + 1, p, sizeof(path) - 1);
    } else {
        k_strcpy(path, "/");
    }

    if (is_https) {
        return tls_https_download(host, port, path, out_buf, max_len, out_len, out_status, strip_headers, verbose);
    }

    tls_reset_info();

    uint32_t ip = 0;
    if (!net_dns_resolve(host, &ip, verbose)) return false;

    if (!tcp_connect_buf(ip, port, out_buf, max_len)) {
        return false;
    }

    char req[480];
    k_strcpy(req, "GET ");
    k_strcat(req, path);
    k_strcat(req, " HTTP/1.1\r\nHost: ");
    k_strcat(req, host);
    k_strcat(req, "\r\nUser-Agent: AetherChrome/3.10 (x86; Freestanding)\r\nAccept: text/html,application/xhtml+xml,text/plain,*/*\r\nAccept-Encoding: gzip, identity\r\nCache-Control: no-cache\r\nPragma: no-cache\r\nConnection: close\r\n\r\n");

    if (!net_tcp_send(req, (uint16_t)k_strlen(req))) {
        tcp_close();
        return false;
    }

    uint32_t t0 = timer_get_ms();
    uint32_t last_rx = t0;
    uint32_t prev_len = 0;
    while ((timer_get_ms() - t0) < 25000U && g_tcp.state != TCP_CLOSED) {
        net_poll();
        if (g_tcp.rx_len != prev_len) {
            prev_len = g_tcp.rx_len;
            last_rx = timer_get_ms();
            if (http_stream_complete(out_buf, g_tcp.rx_len)) break;
        } else if (g_tcp.rx_len > 0 && (timer_get_ms() - last_rx) > 3500U) {
            break;
        }
        if (kbd_check_ctrl_c()) break;
        cpu_pause();
    }
    tcp_close();

    uint32_t total = g_tcp.rx_len;
    if (total == 0) return false;

    uint32_t final_len = http_postprocess_response(out_buf, total, max_len, strip_headers,
                                                   out_status, &g_last_http_meta);
    if (out_len) *out_len = final_len;
    return true;
}

bool net_http_download_follow(const char *url, uint8_t *out_buf, uint32_t max_len,
                              uint32_t *out_len, int *out_status, bool verbose,
                              char *out_final_url, uint32_t final_url_cap) {
    char cur[224];
    k_strncpy(cur, url, sizeof(cur));
    if (out_final_url && final_url_cap > 0) k_strncpy(out_final_url, cur, final_url_cap);

    for (int hop = 0; hop < 5; hop++) {
        uint32_t rx_len = 0;
        int st = 0;
        if (!net_http_download(cur, out_buf, max_len, &rx_len, &st, true, verbose)) {
            if (out_status) *out_status = st;
            if (out_final_url && final_url_cap > 0) k_strncpy(out_final_url, cur, final_url_cap);
            return false;
        }
        if (st == 301 || st == 302 || st == 303 || st == 307 || st == 308) {
            http_resp_meta_t rm;
            http_parse_headers(out_buf, rx_len, &rm);
            if (!rm.location[0]) {
                if (out_status) *out_status = st;
                if (out_len) *out_len = rx_len;
                return true;
            }
            char next_url[224];
            http_resolve_url(cur, rm.location, next_url, sizeof(next_url));
            k_strncpy(cur, next_url, sizeof(cur));
            if (out_final_url && final_url_cap > 0) k_strncpy(out_final_url, cur, final_url_cap);
            if (verbose) {
                vga_puts("HTTP Redirect "); vga_print_dec((uint32_t)st);
                vga_puts(" -> "); vga_puts(cur); vga_putc('\n');
            }
            continue;
        }
        if (out_status) *out_status = st;
        if (out_len) *out_len = rx_len;
        if (out_final_url && final_url_cap > 0) k_strncpy(out_final_url, cur, final_url_cap);
        return true;
    }
    return false;
}

/* -------------------------------------------------------------------------- */
/* RFC 959 FTP Client (PASV/EPSV + Directory LIST + Binary File RETR)         */
/* -------------------------------------------------------------------------- */
static int ftp_read_reply(char *line_buf, uint32_t line_cap, uint32_t timeout_ms) {
    char acc[512];
    uint32_t acc_len = 0;
    uint32_t t0 = timer_get_ms();
    int code = 0;
    char prefix[5] = { 0, 0, 0, 0, 0 };

    if (line_buf && line_cap > 0) line_buf[0] = '\0';

    while ((timer_get_ms() - t0) < timeout_ms) {
        uint8_t ch[64];
        int n = tcp_recv_slot(0, ch, sizeof(ch) - 1, 180);
        if (n > 0) {
            for (int i = 0; i < n; i++) {
                char c = (char)ch[i];
                if (c == '\r') continue;
                if (acc_len + 1 < sizeof(acc)) acc[acc_len++] = c;
                if (c == '\n') {
                    acc[acc_len] = '\0';
                    /* Scan the latest completed line in acc */
                    uint32_t ls = acc_len >= 2 ? acc_len - 2 : 0;
                    while (ls > 0 && acc[ls - 1] != '\n') ls--;
                    const char *ln = acc + ls;
                    if (ln[0] >= '0' && ln[0] <= '9' &&
                        ln[1] >= '0' && ln[1] <= '9' &&
                        ln[2] >= '0' && ln[2] <= '9') {
                        int cval = (ln[0] - '0') * 100 + (ln[1] - '0') * 10 + (ln[2] - '0');
                        if (!prefix[0]) {
                            if (ln[3] == '-') {
                                prefix[0] = ln[0]; prefix[1] = ln[1];
                                prefix[2] = ln[2]; prefix[3] = ' ';
                                prefix[4] = '\0';
                            } else if (ln[3] == ' ' || ln[3] == '\n' || ln[3] == '\0') {
                                code = cval;
                                if (line_buf && line_cap > 0) k_strncpy(line_buf, ln, line_cap);
                                return code;
                            }
                        } else if (k_strncmp(ln, prefix, 4) == 0) {
                            code = cval;
                            if (line_buf && line_cap > 0) k_strncpy(line_buf, ln, line_cap);
                            return code;
                        }
                    }
                }
            }
        } else if (n == 0 || n == -1) {
            break;
        }
        if (kbd_check_ctrl_c()) break;
    }
    acc[acc_len] = '\0';
    if (line_buf && line_cap > 0 && !line_buf[0]) k_strncpy(line_buf, acc, line_cap);
    return code;
}

static bool ftp_send_cmd(const char *cmd, const char *arg, char *reply, uint32_t rcap, int *out_code) {
    char line[256];
    k_strncpy(line, cmd, sizeof(line) - 4);
    if (arg && arg[0]) {
        k_strcat(line, " ");
        int rem = (int)sizeof(line) - (int)k_strlen(line) - 4;
        if (rem > 0) k_strncpy(line + k_strlen(line), arg, (uint32_t)rem);
    }
    k_strcat(line, "\r\n");
    if (!tcp_send_slot(0, line, (uint16_t)k_strlen(line))) {
        if (out_code) *out_code = 0;
        return false;
    }
    int code = ftp_read_reply(reply, rcap, 4500U);
    if (out_code) *out_code = code;
    return code > 0;
}

static bool ftp_parse_pasv(const char *reply, uint32_t fallback_ip, uint32_t *out_ip, uint16_t *out_port) {
    const char *p = k_strchr(reply, '(');
    if (!p) {
        /* Some servers omit '(' and return "227 Entering Passive Mode h1,h2,h3,h4,p1,p2" */
        p = reply;
        while (*p && !(*p >= '0' && *p <= '9')) p++;
        if (p == reply + 3 || k_strncmp(reply, "227", 3) == 0) {
            p = reply + 3;
            while (*p && !(*p >= '0' && *p <= '9')) p++;
        }
    } else {
        p++;
    }
    uint32_t nums[6];
    int cnt = 0;
    while (*p && cnt < 6) {
        if (*p >= '0' && *p <= '9') {
            uint32_t v = 0;
            while (*p >= '0' && *p <= '9') { v = v * 10U + (uint32_t)(*p - '0'); p++; }
            nums[cnt++] = v & 0xFFU;
        } else {
            p++;
        }
    }
    if (cnt != 6) return false;
    uint32_t ip = (nums[0] << 24) | (nums[1] << 16) | (nums[2] << 8) | nums[3];
    /* RFC 1918 NAT/Android FTP edge case: if server reports 0.0.0.0 or 127.0.0.1, reuse control IP */
    if (ip == 0 || (ip >> 24) == 127U) ip = fallback_ip;
    uint16_t port = (uint16_t)((nums[4] << 8) | nums[5]);
    if (port == 0) return false;
    *out_ip = ip;
    *out_port = port;
    return true;
}

static bool ftp_parse_epsv(const char *reply, uint16_t *out_port) {
    const char *p = k_strchr(reply, '(');
    if (!p) return false;
    char delim = p[1];
    if (!delim) return false;
    /* Format: (|||port|) */
    int bars = 0;
    p++;
    while (*p && bars < 3) {
        if (*p == delim) bars++;
        p++;
    }
    if (bars < 3 || !(*p >= '0' && *p <= '9')) return false;
    uint32_t port = 0;
    while (*p >= '0' && *p <= '9') { port = port * 10U + (uint32_t)(*p - '0'); p++; }
    if (port == 0 || port > 65535U) return false;
    *out_port = (uint16_t)port;
    return true;
}

static bool ftp_open_data_pasv(uint32_t ctrl_ip, uint8_t *out_buf, uint32_t max_len) {
    char reply[256];
    int code = 0;
    uint32_t data_ip = ctrl_ip;
    uint16_t data_port = 0;

    if (ftp_send_cmd("PASV", NULL, reply, sizeof(reply), &code) && code == 227 &&
        ftp_parse_pasv(reply, ctrl_ip, &data_ip, &data_port)) {
        return tcp_connect_slot(1, data_ip, data_port, out_buf, max_len);
    }
    if (ftp_send_cmd("EPSV", NULL, reply, sizeof(reply), &code) && code == 229 &&
        ftp_parse_epsv(reply, &data_port)) {
        return tcp_connect_slot(1, ctrl_ip, data_port, out_buf, max_len);
    }
    k_strcpy(g_last_tcp_err, reply[0] ? reply : "FTP PASV/EPSV falhou");
    return false;
}

static uint32_t ftp_drain_data(uint32_t timeout_ms) {
    tcp_conn_t *dc = &g_tcp_slots[1];
    uint32_t t0 = timer_get_ms();
    uint32_t last_rx = t0;
    uint32_t prev_len = 0;
    while ((timer_get_ms() - t0) < timeout_ms) {
        net_poll();
        if (dc->rx_len != prev_len) {
            prev_len = dc->rx_len;
            last_rx = timer_get_ms();
        }
        if (dc->peer_fin || dc->peer_rst || dc->state == TCP_CLOSED) break;
        if (dc->rx_len >= dc->rx_cap) break;
        if (dc->rx_len > 0 && (timer_get_ms() - last_rx) > 3500U) break;
        if (kbd_check_ctrl_c()) break;
        cpu_pause();
    }
    uint32_t got = dc->rx_len;
    tcp_close_slot(1);
    return got;
}

bool net_ftp_fetch(const char *url, uint8_t *out_buf, uint32_t max_len,
                   uint32_t *out_len, bool *out_is_dir, bool force_list, bool verbose) {
    if (out_len) *out_len = 0;
    if (out_is_dir) *out_is_dir = false;
    if (!g_cfg.nic_present || g_cfg.ip == 0 || !url || !out_buf || max_len < 64) {
        k_strcpy(g_last_tcp_err, "Sem rede/IP (use DHCP ou USB)");
        return false;
    }

    const char *p = url;
    if (k_strncmp(p, "ftp://", 6) == 0) p += 6;

    /* Optional user[:pass]@ */
    char user[48]; k_strcpy(user, "anonymous");
    char pass[48]; k_strcpy(pass, "aether@local");
    const char *at = k_strchr(p, '@');
    const char *slash = k_strchr(p, '/');
    if (at && (!slash || at < slash)) {
        int ui = 0;
        while (p < at && *p != ':' && ui < 46) user[ui++] = *p++;
        user[ui] = '\0';
        if (*p == ':') {
            p++;
            int pi = 0;
            while (p < at && pi < 46) pass[pi++] = *p++;
            pass[pi] = '\0';
        } else {
            pass[0] = '\0';
        }
        p = at + 1;
    }

    char host[96];
    char path[160];
    uint16_t port = 21;
    int hi = 0;
    while (*p && *p != '/' && *p != ':' && hi < 94) host[hi++] = *p++;
    host[hi] = '\0';
    if (*p == ':') {
        p++;
        uint32_t pv = (uint32_t)k_atoi(p);
        if (pv > 0 && pv <= 65535U) port = (uint16_t)pv;
        while (*p && *p != '/') p++;
    }
    if (*p == '/') k_strncpy(path, p, sizeof(path));
    else k_strcpy(path, "/");

    uint32_t ip = 0;
    if (!net_dns_resolve(host, &ip, verbose)) {
        k_strcpy(g_last_tcp_err, "FTP: host/IP invalido");
        return false;
    }

    if (!tcp_connect_slot(0, ip, port, NULL, 0)) {
        return false;
    }

    char reply[256];
    int code = ftp_read_reply(reply, sizeof(reply), 5000U);
    if (code != 220 && code != 120) {
        k_strcpy(g_last_tcp_err, reply[0] ? reply : "FTP sem banner 220");
        tcp_close_slot(0);
        return false;
    }

    /* Authentication (anonymous or custom credentials) */
    if (!ftp_send_cmd("USER", user, reply, sizeof(reply), &code)) {
        k_strcpy(g_last_tcp_err, "FTP USER falhou");
        tcp_close_slot(0);
        return false;
    }
    if (code == 331 || code == 332) {
        if (!ftp_send_cmd("PASS", pass[0] ? pass : "aether@local", reply, sizeof(reply), &code)) {
            k_strcpy(g_last_tcp_err, "FTP PASS falhou");
            tcp_close_slot(0);
            return false;
        }
    }
    if (code != 230 && code != 202) {
        k_strcpy(g_last_tcp_err, reply[0] ? reply : "FTP login recusado");
        tcp_close_slot(0);
        return false;
    }

    /* Binary mode for lossless .EXE / .AEX transfers */
    ftp_send_cmd("TYPE", "I", reply, sizeof(reply), &code);

    uint32_t plen = k_strlen(path);
    bool want_dir = force_list || (plen == 0) || (k_strcmp(path, "/") == 0) || (path[plen - 1] == '/');

    if (!want_dir) {
        if (ftp_open_data_pasv(ip, out_buf, max_len)) {
            const char *rpath = (path[0] == '/') ? (path + 1) : path;
            bool ok_retr = ftp_send_cmd("RETR", rpath[0] ? rpath : path, reply, sizeof(reply), &code);
            if (!ok_retr || code == 550 || code == 553) {
                /* Might be full path from root */
                tcp_close_slot(1);
                if (ftp_open_data_pasv(ip, out_buf, max_len)) {
                    ok_retr = ftp_send_cmd("RETR", path, reply, sizeof(reply), &code);
                }
            }
            if (ok_retr && (code == 150 || code == 125)) {
                uint32_t got = ftp_drain_data(25000U);
                ftp_read_reply(reply, sizeof(reply), 2000U);
                ftp_send_cmd("QUIT", NULL, reply, sizeof(reply), &code);
                tcp_close_slot(0);
                if (out_len) *out_len = got;
                if (out_is_dir) *out_is_dir = false;
                k_strcpy(g_last_tcp_err, "OK");
                return true;
            }
            tcp_close_slot(1);
            /* If RETR failed because path is a directory, auto-fallback to LIST */
            want_dir = true;
        }
    }

    if (want_dir) {
        if (path[0] && k_strcmp(path, "/") != 0) {
            if (!ftp_send_cmd("CWD", path, reply, sizeof(reply), &code) || code >= 500) {
                if (path[0] == '/' && path[1]) {
                    ftp_send_cmd("CWD", path + 1, reply, sizeof(reply), &code);
                }
            }
        }
        if (!ftp_open_data_pasv(ip, out_buf, max_len)) {
            tcp_close_slot(0);
            return false;
        }
        if (!ftp_send_cmd("LIST", NULL, reply, sizeof(reply), &code) || (code != 150 && code != 125)) {
            tcp_close_slot(1);
            if (!ftp_open_data_pasv(ip, out_buf, max_len) ||
                !ftp_send_cmd("NLST", NULL, reply, sizeof(reply), &code) || (code != 150 && code != 125)) {
                k_strcpy(g_last_tcp_err, reply[0] ? reply : "FTP LIST falhou");
                tcp_close_slot(1);
                tcp_close_slot(0);
                return false;
            }
        }
        uint32_t got = ftp_drain_data(12000U);
        if (got < max_len) out_buf[got] = '\0';
        ftp_read_reply(reply, sizeof(reply), 2000U);
        ftp_send_cmd("QUIT", NULL, reply, sizeof(reply), &code);
        tcp_close_slot(0);
        if (out_len) *out_len = got;
        if (out_is_dir) *out_is_dir = true;
        k_strcpy(g_last_tcp_err, "OK");
        return true;
    }

    tcp_close_slot(0);
    return false;
}

/* -------------------------------------------------------------------------- */
/* NTP Time Client (UDP port 123)                                             */
/* -------------------------------------------------------------------------- */
void net_ntp_query(const char *server) {
    const vga_theme_t *t = vga_get_theme();
    uint32_t ip = 0;
    const char *host = (server && server[0]) ? server : "216.239.35.0";
    if (!net_dns_resolve(host, &ip, true)) return;

    ntp_pkt_t p;
    memset(&p, 0, sizeof(p));
    p.li_vn_mode = 0x1B; /* LI=0, VN=3, Mode=3 (Client) */

    g_ntp_got_reply = false;
    g_ntp_tx_sec = 0;
    udp_send(ip, g_ephemeral_port++, 123, &p, sizeof(p), false);

    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 2500) {
        net_poll();
        if (g_ntp_got_reply) break;
        if (kbd_check_ctrl_c()) return;
        cpu_pause();
    }

    if (!g_ntp_got_reply || g_ntp_tx_sec < 2208988800U) {
        vga_puts_color("NTP: Sem resposta do servidor de hora.\n", t->warn);
        return;
    }

    uint32_t unix_sec = g_ntp_tx_sec - 2208988800U;
    uint32_t sec_day  = unix_sec % 86400U;
    uint32_t hh = sec_day / 3600U;
    uint32_t mm = (sec_day % 3600U) / 60U;
    uint32_t ss = sec_day % 60U;
    int32_t brt_h = (int32_t)hh - 3;
    if (brt_h < 0) brt_h += 24;

    vga_puts_color("NTP Sincronizado! UTC: ", t->prompt);
    if (hh < 10) vga_putc('0');
    vga_print_dec(hh);
    vga_putc(':');
    if (mm < 10) vga_putc('0');
    vga_print_dec(mm);
    vga_putc(':');
    if (ss < 10) vga_putc('0');
    vga_print_dec(ss);
    vga_puts(" | Brasilia (BRT): ");
    if (brt_h < 10) vga_putc('0');
    vga_print_dec((uint32_t)brt_h);
    vga_putc(':');
    if (mm < 10) vga_putc('0');
    vga_print_dec(mm);
    vga_putc(':');
    if (ss < 10) vga_putc('0');
    vga_print_dec(ss);
    vga_putc('\n');
}

/* -------------------------------------------------------------------------- */
/* Diagnostics Printers                                                       */
/* -------------------------------------------------------------------------- */
void net_print_ifconfig(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== CONFIGURACAO DE REDE (eth0) ===\n", t->accent);
    vga_puts("Placa NIC:   "); vga_puts(g_cfg.nic_name); vga_putc('\n');
    if (!g_cfg.nic_present) return;
    vga_puts("Estado Link: ");
    if (net_link_up()) vga_puts_color("CONECTADO (UP)\n", t->prompt);
    else vga_puts_color("SEM CABO (DOWN)\n", t->warn);
    vga_puts("MAC:         "); vga_print_mac(g_cfg.mac); vga_putc('\n');
    vga_puts("IPv4:        "); vga_print_ip(g_cfg.ip);
    vga_puts(g_cfg.dhcp_active ? " (DHCP)\n" : " (ESTATICO)\n");
    vga_puts("Mascara:     "); vga_print_ip(g_cfg.mask); vga_putc('\n');
    vga_puts("Gateway:     "); vga_print_ip(g_cfg.gateway); vga_putc('\n');
    vga_puts("DNS:         "); vga_print_ip(g_cfg.dns); vga_putc('\n');
    if (g_cfg.dhcp_active && g_cfg.dhcp_lease_sec > 0) {
        vga_puts("Lease DHCP:  "); vga_print_dec(g_cfg.dhcp_lease_sec); vga_puts("s\n");
    }
}

void net_print_arp(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== TABELA ARP ===\n", t->accent);
    int c = 0;
    for (int i = 0; i < ARP_CACHE_SIZE; i++) {
        if (g_arp[i].valid) {
            vga_print_ip(g_arp[i].ip);
            vga_puts("  ->  ");
            vga_print_mac(g_arp[i].mac);
            vga_putc('\n');
            c++;
        }
    }
    if (!c) vga_puts("(cache ARP vazio)\n");
}

void net_print_dns_cache(void) {
    const vga_theme_t *t = vga_get_theme();
    uint32_t now = timer_get_ms();
    vga_puts_color("=== CACHE DNS (TTL) ===\n", t->accent);
    int c = 0;
    for (int i = 0; i < DNS_CACHE_SIZE; i++) {
        if (g_dns_cache[i].valid && (int32_t)(g_dns_cache[i].expires_ms - now) > 0) {
            uint32_t rem_s = (g_dns_cache[i].expires_ms - now) / 1000U;
            vga_puts(g_dns_cache[i].name);
            vga_puts(" -> ");
            vga_print_ip(g_dns_cache[i].ip);
            vga_puts(" (TTL "); vga_print_dec(rem_s); vga_puts("s)\n");
            c++;
        }
    }
    if (!c) vga_puts("(cache DNS vazio)\n");
}

void net_print_route(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== TABELA DE ROTEAMENTO ===\n", t->accent);
    vga_puts("Destino       Gateway       Mascara\n");
    vga_puts("0.0.0.0       "); vga_print_ip(g_cfg.gateway); vga_puts("  0.0.0.0 (padrao)\n");
    uint32_t net = g_cfg.ip & g_cfg.mask;
    vga_print_ip(net); vga_puts("  0.0.0.0       "); vga_print_ip(g_cfg.mask); vga_putc('\n');
}

void net_print_stats(void) {
    const vga_theme_t *t = vga_get_theme();
    uint32_t txp = 0, rxp = 0, txb = 0, rxb = 0;
    uint16_t extra = 0;
    if (g_nic_type == NIC_RTL8139) rtl8139_get_stats(&txp, &rxp, &txb, &rxb, &extra);
    else if (g_nic_type == NIC_RTL8169) rtl8169_get_stats(&txp, &rxp, &txb, &rxb, &extra);
    else if (g_nic_type == NIC_USB_NET) usbnet_get_stats(&txp, &rxp, &txb, &rxb);

    vga_puts_color("=== ESTATISTICAS DA PILHA TCP/IP ===\n", t->accent);
    vga_puts("TX: "); vga_print_dec(txp); vga_puts(" pacotes ("); vga_print_dec(txb); vga_puts(" B)\n");
    vga_puts("RX: "); vga_print_dec(rxp); vga_puts(" pacotes ("); vga_print_dec(rxb); vga_puts(" B)\n");
    vga_puts("ARP RX: "); vga_print_dec(g_arp_rx_total);
    vga_puts(" | ICMP RX: "); vga_print_dec(g_icmp_rx_total);
    vga_puts(" | UDP RX: "); vga_print_dec(g_udp_rx_total);
    vga_puts(" | TCP RX: "); vga_print_dec(g_tcp_rx_total);
    vga_putc('\n');
    vga_puts("TCP Retrans TX: "); vga_print_dec(g_tcp_retrans_tx);
    vga_puts(" | TCP OoO RX: "); vga_print_dec(g_tcp_ooo_rx);
    vga_puts(" | DNS Cache Hits: "); vga_print_dec(g_dns_cache_hits);
    vga_putc('\n');
}

void net_get_debug_counts(uint32_t *out_tx, uint32_t *out_rx, uint32_t *out_arp, uint8_t *out_phy) {
    uint32_t txp = 0, rxp = 0, txb = 0, rxb = 0;
    uint16_t extra = 0;
    uint8_t phy = 0;
    if (g_nic_type == NIC_RTL8139) rtl8139_get_stats(&txp, &rxp, &txb, &rxb, &extra);
    else if (g_nic_type == NIC_RTL8169) {
        rtl8169_get_stats(&txp, &rxp, &txb, &rxb, &extra);
        rtl8169_get_debug(&phy, NULL, NULL, NULL);
    } else if (g_nic_type == NIC_USB_NET) usbnet_get_stats(&txp, &rxp, &txb, &rxb);
    if (out_tx)  *out_tx  = txp;
    if (out_rx)  *out_rx  = rxp;
    if (out_arp) *out_arp = g_arp_rx_total;
    if (out_phy) *out_phy = phy;
}

/* -------------------------------------------------------------------------- */
/* Bare-Metal UDP Socket API (Direct LAN Peer-to-Peer without Central Server) */
/* -------------------------------------------------------------------------- */
bool net_udp_bind(uint16_t port) {
    if (port == 0 || port == 68) return false;
    g_udp_bound_port = port;
    g_udp_rx_head = 0;
    g_udp_rx_tail = 0;
    for (int i = 0; i < UDP_P2P_SLOTS; i++) g_udp_rx_q[i].valid = false;
    return true;
}

void net_udp_unbind(void) {
    g_udp_bound_port = 0;
    g_udp_rx_head = 0;
    g_udp_rx_tail = 0;
}

bool net_udp_send(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port,
                  const void *data, uint16_t len, bool broadcast) {
    if (!g_cfg.nic_present || !data || len == 0 || len > UDP_P2P_MAX_PAY) return false;
    if (broadcast) {
        /* Use 255.255.255.255 with broadcast_mac=false so src_ip stays g_cfg.ip */
        uint32_t bcast_ip = 0xFFFFFFFFU;
        uint8_t seg[1472];
        uint16_t total_len = (uint16_t)(sizeof(udp_hdr_t) + len);
        udp_hdr_t *u = (udp_hdr_t *)seg;
        u->src_port = htons(src_port);
        u->dst_port = htons(dst_port);
        u->len      = htons(total_len);
        u->checksum = 0;
        memcpy(seg + sizeof(udp_hdr_t), data, len);
        uint16_t csum = transport_checksum(IP_PROTO_UDP, g_cfg.ip, bcast_ip, seg, total_len);
        if (csum == 0) csum = 0xFFFFU;
        u->checksum = htons(csum);
        return ipv4_send(bcast_ip, IP_PROTO_UDP, seg, total_len, false);
    }
    return udp_send(dst_ip, src_port, dst_port, data, len, false);
}

int net_udp_recv(uint32_t *out_src_ip, uint16_t *out_src_port,
                 uint8_t *out_buf, uint16_t max_len) {
    if (!g_udp_bound_port || !out_buf || max_len == 0) return 0;
    net_poll();
    if (g_udp_rx_tail == g_udp_rx_head) return 0;
    udp_p2p_slot_t *sl = &g_udp_rx_q[g_udp_rx_tail];
    g_udp_rx_tail = (uint8_t)((g_udp_rx_tail + 1U) % UDP_P2P_SLOTS);
    if (!sl->valid) return 0;
    uint16_t copy = sl->len;
    if (copy > max_len) copy = max_len;
    memcpy(out_buf, sl->data, copy);
    if (out_src_ip) *out_src_ip = sl->src_ip;
    if (out_src_port) *out_src_port = sl->src_port;
    sl->valid = false;
    return (int)copy;
}
