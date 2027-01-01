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
void usb_hid_poll(void);
int  usb_hid_mouse_count(void);
int  usb_hid_kbd_count(void);
void usbnet_get_stats(uint32_t *tx_pkts, uint32_t *rx_pkts, uint32_t *tx_bytes, uint32_t *rx_bytes);
#include "wifi_wpa2.h"

#define USB_WIFI_MAX_APS     8
#define USB_WIFI_CHIP_NONE   0
#define USB_WIFI_CHIP_RTW88  1
#define USB_WIFI_CHIP_ZT9101 2
#define USB_WIFI_CHIP_OTHER  3

typedef struct {
    bool           present;
    bool           needs_modeswitch;
    bool           switched_ok;
    bool           fw_loaded;
    bool           fw_ready;
    bool           mac_valid;
    bool           connected;
    uint8_t        stage;        /* 0=none, 1=1A2B eject, 2=probe, 3=pwr, 4=fw, 5=efuse, 6=scan, 7=assoc */
    int32_t        err_code;     /* 0=ok, negative=step error */
    uint16_t       vid;
    uint16_t       pid;
    uint16_t       fw_ver;
    uint16_t       mcufw_ctrl;
    uint16_t       sys_func;
    uint32_t       chip_cfg;
    uint32_t       fw_bytes;
    uint32_t       fw_dbg7;
    uint32_t       rx_pkts;
    uint32_t       rx_beacons;
    uint8_t        ep_in;
    uint8_t        ep_int;
    uint8_t        ep_out[4];
    uint8_t        num_out;
    uint8_t        mac[6];
    uint8_t        conn_bssid[6];
    char           conn_ssid[33];
    uint8_t        conn_ch;
    int            ap_count;
    wifi_ap_info_t aps[USB_WIFI_MAX_APS];
    char           name[40];
    char           status_msg[64];
    uint8_t        chip_type;    /* USB_WIFI_CHIP_NONE / RTW88 / ZT9101 / OTHER */
} usb_wifi_info_t;

const usb_dev_summary_t *usbnet_get_scan_devs(int *out_count);
const usb_wifi_info_t   *usb_wifi_get_info(void);
bool usb_wifi_bringup_and_scan(void);
bool usb_wifi_connect(int ap_idx, const char *passphrase);
void usbnet_print_scan(void);

/* USB 2.0 Mass Storage (EHCI Bulk-Only Transport / SCSI pendrives) */
void usb_msc_init_bus(bool verbose);
int  usb_msc_count(void);
bool usb_msc_get_info(int idx, uint32_t *out_sectors, char *out_model, int model_cap);
bool usb_msc_read(int idx, uint32_t lba, uint8_t count, void *buf);
bool usb_msc_write(int idx, uint32_t lba, uint8_t count, const void *buf);

/* USB Video Class (UVC 1.0/1.1) Webcam Driver */
typedef struct {
    bool     present;
    bool     streaming;
    bool     is_mjpeg;
    bool     bulk_ok;
    uint16_t vid;
    uint16_t pid;
    uint16_t width;
    uint16_t height;
    uint8_t  ep_in;
    uint16_t ep_mps;
    uint8_t  mult;
    uint8_t  if_vc;
    uint8_t  if_vs;
    uint8_t  alt_setting;
    uint8_t  format_idx;
    uint8_t  frame_idx;
    uint32_t frames_rx;
    uint32_t bytes_rx;
    char     name[40];
    char     status_msg[64];
} usb_cam_info_t;

const usb_cam_info_t *usb_cam_get_info(void);
bool usb_cam_start(void);
int  usb_cam_read_frame(uint8_t *out_buf, uint32_t max_len, uint32_t *out_len);
void usb_cam_stop(void);

#endif
