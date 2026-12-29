/*
 * Aether-x86 OS v2.0 - Realtek RTL8139 Fast Ethernet Driver
 * Matches real Compaq Presario C700 RTL8139 NIC & QEMU -device rtl8139.
 */
#ifndef AETHER_RTL8139_H
#define AETHER_RTL8139_H

#include "types.h"

typedef void (*net_rx_callback_t)(const uint8_t *frame, uint16_t len);

bool rtl8139_init(net_rx_callback_t rx_cb);
bool rtl8139_is_present(void);
bool rtl8139_link_up(void);
void rtl8139_get_mac(uint8_t out_mac[6]);
bool rtl8139_send(const uint8_t *frame, uint16_t len);
void rtl8139_poll(void);
void rtl8139_stop(void);
void rtl8139_get_stats(uint32_t *tx_pkts, uint32_t *rx_pkts, uint32_t *tx_bytes, uint32_t *rx_bytes, uint16_t *io_base);

#endif
