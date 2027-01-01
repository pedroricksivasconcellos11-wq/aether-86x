/*
 * Aether-x86 OS v2.0 - Realtek RTL8101E / RTL8136 / RTL8168 / RTL8169 Driver
 * Supports newer PCIe Compaq Presario C700 motherboard sub-models!
 */
#ifndef AETHER_RTL8169_H
#define AETHER_RTL8169_H

#include "types.h"
#include "rtl8139.h"

bool rtl8169_init(net_rx_callback_t rx_cb);
bool rtl8169_is_present(void);
bool rtl8169_link_up(void);
void rtl8169_get_mac(uint8_t out_mac[6]);
bool rtl8169_send(const uint8_t *frame, uint16_t len);
void rtl8169_poll(void);
void rtl8169_stop(void);
void rtl8169_get_stats(uint32_t *tx_pkts, uint32_t *rx_pkts, uint32_t *tx_bytes, uint32_t *rx_bytes, uint16_t *dev_id);
void rtl8169_get_debug(uint8_t *out_phy, uint16_t *out_bmsr, uint16_t *out_isr, uint8_t *out_mode);

#endif
