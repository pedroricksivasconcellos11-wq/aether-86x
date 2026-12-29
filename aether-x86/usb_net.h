/*
 * Aether-x86 OS v2.6.1 (Compaq Presario C700) - USB 2.0 EHCI & Android Tethering
 * Pure Bare-Metal C Driver for USB RNDIS & CDC-ECM (No external libraries).
 */
#ifndef AETHER_USB_NET_H
#define AETHER_USB_NET_H

#include "types.h"
#include "rtl8139.h" /* net_rx_callback_t */

typedef enum {
    USB_NET_NONE = 0,
    USB_NET_RNDIS = 1,
    USB_NET_CDC_ECM = 2,
} usb_net_proto_t;

typedef struct {
    bool            present;
    uint16_t        vid;
    uint16_t        pid;
    uint8_t         port;
    uint8_t         ctrl_idx;
    usb_net_proto_t proto;
    char            desc[48];
} usb_dev_summary_t;

bool usbnet_init(net_rx_callback_t rx_cb, bool verbose);
bool usbnet_background_tick(net_rx_callback_t rx_cb);
bool usbnet_has_pending_phone(void);
bool usbnet_is_present(void);
bool usbnet_link_up(void);
void usbnet_get_mac(uint8_t out_mac[6]);
const char *usbnet_get_name(void);
bool usbnet_send(const uint8_t *frame, uint16_t len);
void usbnet_poll(void);
void usbnet_stop(void);
void usbnet_release_for_bios(void);
void usbnet_get_stats(uint32_t *tx_pkts, uint32_t *rx_pkts, uint32_t *tx_bytes, uint32_t *rx_bytes);
const usb_dev_summary_t *usbnet_get_scan_devs(int *out_count);
void usbnet_print_scan(void);

#endif
