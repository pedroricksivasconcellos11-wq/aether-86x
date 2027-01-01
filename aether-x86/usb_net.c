/*
 * Aether-x86 OS v2.6.1 (Compaq Presario C700) - Pure Bare-Metal USB 2.0 EHCI
 * Host Controller + Android USB Tethering (RNDIS & CDC-ECM) Driver.
 * 100% Original Freestanding C. Zero external libraries.
 */
#include "usb_net.h"
#include "net.h"
#include "pci.h"
#include "paging.h"
#include "timer.h"
#include "vga.h"
#include "string.h"
#include "cpu.h"
#include "io.h"
#include "mouse.h"
#include "keyboard.h"
#include "fat32.h"
#include "kheap.h"

/* -------------------------------------------------------------------------- */
/* EHCI Hardware Structures (USB 2.0 EHCI Specification Rev 1.0)              */
/* -------------------------------------------------------------------------- */
typedef struct __attribute__((packed, aligned(64))) {
    volatile uint32_t next_qtd;
    volatile uint32_t alt_next_qtd;
    volatile uint32_t token;
    volatile uint32_t buf_ptr[5];
    volatile uint32_t ext_buf_ptr[5];
    uint32_t          _pad[3];
} ehci_qtd_t;

typedef struct __attribute__((packed, aligned(64))) {
    volatile uint32_t horiz_next;
    volatile uint32_t ep_chars;
    volatile uint32_t ep_caps;
    volatile uint32_t cur_qtd;
    /* Overlay qTD fields (including 64-bit ext_buf_ptr) */
    volatile uint32_t next_qtd;
    volatile uint32_t alt_next_qtd;
    volatile uint32_t token;
    volatile uint32_t buf_ptr[5];
    volatile uint32_t ext_buf_ptr[5];
    uint32_t          _pad[7];
} ehci_qh_t;

typedef struct __attribute__((packed)) {
    uint8_t  bmRequestType;
    uint8_t  bRequest;
    uint16_t wValue;
    uint16_t wIndex;
    uint16_t wLength;
} usb_setup_t;

typedef struct {
    bool              active;
    volatile uint8_t *op;
    int               nports;
    uint8_t           bus;
    uint8_t           slot;
    uint8_t           func;
    uint8_t           found_eecp;
    uint16_t          orig_legsup_hi;
    uint32_t          orig_legctlsts;
} ehci_ctrl_t;

/* EHCI Register Offsets (from Operational Base) */
#define EHCI_OP_USBCMD      0x00
#define EHCI_OP_USBSTS      0x04
#define EHCI_OP_USBINTR     0x08
#define EHCI_OP_CTRLDSSEG   0x10
#define EHCI_OP_PERIODIC    0x14
#define EHCI_OP_ASYNCLIST   0x18
#define EHCI_OP_CONFIGFLAG  0x40
#define EHCI_OP_PORTSC(p)   (0x44U + 4U * (uint32_t)(p))

/* Token bits */
#define QTD_TOK_DT          (1U << 31)
#define QTD_TOK_LEN(n)      (((uint32_t)(n) & 0x7FFFU) << 16)
#define QTD_TOK_CERR(n)     (((uint32_t)(n) & 0x3U) << 10)
#define QTD_TOK_PID_OUT     (0U << 8)
#define QTD_TOK_PID_IN      (1U << 8)
#define QTD_TOK_PID_SETUP   (2U << 8)
#define QTD_TOK_ACTIVE      (1U << 7)
#define QTD_TOK_HALTED      (1U << 6)
#define QTD_TOK_ERR_MASK    (0x7CU)

/* RNDIS Constants */
#define RNDIS_MSG_PACKET        0x00000001U
#define RNDIS_MSG_INIT          0x00000002U
#define RNDIS_MSG_INIT_CMPLT    0x80000002U
#define RNDIS_MSG_QUERY         0x00000004U
#define RNDIS_MSG_QUERY_CMPLT   0x80000004U
#define RNDIS_MSG_SET           0x00000005U
#define RNDIS_MSG_SET_CMPLT     0x80000005U

#define OID_GEN_CURRENT_FILTER  0x0001010EU
#define OID_802_3_PERMANENT_ADR 0x01010101U
#define OID_802_3_CURRENT_ADR   0x01010102U

#define PORT_ST_EMPTY   0
#define PORT_ST_OTHER   1
#define PORT_ST_PHONE   2
#define PORT_ST_TETHER  3

#define MAX_HID_DEVS    6
#define MAX_USB_HUBS    4
#define MAX_HUB_PORTS   10
#define MAX_USB_MSC_DEVS 4

typedef struct {
    bool     active;
    bool     ready;
    uint8_t  cidx;
    uint8_t  root_port;
    uint8_t  addr;
    uint8_t  speed;
    uint8_t  hub_addr;
    uint8_t  hub_port;
    uint16_t ep0_mps;
    uint8_t  if_num;
    uint8_t  lun;
    uint8_t  ep_in;
    uint8_t  ep_out;
    uint16_t ep_in_mps;
    uint16_t ep_out_mps;
    uint8_t  dt_in;
    uint8_t  dt_out;
    uint32_t tag;
    uint32_t sectors;
    uint32_t block_size;
    uint16_t vid;
    uint16_t pid;
    char     model[36];
} msc_state_t;

typedef struct {
    bool        active;
    bool        is_kbd;
    bool        use_boot;
    uint8_t     cidx;
    uint8_t     addr;
    uint8_t     speed;     /* 0=FS, 1=LS, 2=HS */
    uint8_t     hub_addr;  /* 0 if direct root HS */
    uint8_t     hub_port;  /* 1-based hub port */
    uint8_t     ep_in;
    uint8_t     ep_mps;
    uint8_t     dt;
    uint8_t     errs;
    uint8_t     report_id; /* 0 = no report ID */
    uint8_t     btn_off;   /* bit offset */
    uint8_t     x_off;
    uint8_t     x_bits;
    uint8_t     y_off;
    uint8_t     y_bits;
    uint8_t     w_off;
    uint8_t     w_bits;
    uint8_t     prev_keys[6];
    uint8_t     rep_hid;
    uint8_t     rep_mods;
    uint32_t    rep_next_ms;
    ehci_qh_t  *qh;
    ehci_qtd_t *qtd;
    uint8_t    *buf;
} hid_dev_t;

typedef struct {
    bool     active;
    uint8_t  cidx;
    uint8_t  root_port;
    uint8_t  addr;
    uint8_t  nports;
    uint8_t  depth;
    uint8_t  port_state[MAX_HUB_PORTS + 1];
    uint32_t port_retry_ms[MAX_HUB_PORTS + 1];
} usb_hub_t;

/* -------------------------------------------------------------------------- */
/* DMA-Aligned Static Pools (Zero malloc, page-aligned for EHCI 4KB safety)   */
/* -------------------------------------------------------------------------- */
static uint32_t    g_periodic_lists[4][1024] __attribute__((aligned(4096)));
static ehci_qh_t   g_ctrl_heads[4];
static ehci_qh_t   g_ctrl_qh;
static ehci_qh_t   g_tx_qh;
static ehci_qh_t   g_rx_qh;
static ehci_qh_t   g_hid_qhs[MAX_HID_DEVS];
static ehci_qh_t   g_msc_qh;

static ehci_qtd_t  g_qtd_pool[4];
static ehci_qtd_t  g_rx_qtd;
static ehci_qtd_t  g_tx_qtd;
static ehci_qtd_t  g_hid_qtds[MAX_HID_DEVS];
static ehci_qtd_t  g_msc_qtd;

static usb_setup_t g_setup_pkt __attribute__((aligned(64)));
static uint8_t     g_ctrl_buf[1024] __attribute__((aligned(4096)));
static uint8_t     g_rx_buf[2048]   __attribute__((aligned(4096)));
static uint8_t     g_tx_buf[2048]   __attribute__((aligned(4096)));
static uint8_t     g_hid_bufs[MAX_HID_DEVS][64] __attribute__((aligned(4096)));
static uint8_t     g_msc_buf[4096]  __attribute__((aligned(4096)));

/* Controller & Port Discovery State */
static ehci_ctrl_t       g_ehcis[4];
static int               g_ehci_count   = 0;
static bool              g_ehci_inited  = false;
static uint8_t           g_port_state[4][16];
static uint32_t          g_port_retry_ms[4][16];
static uint8_t           g_next_addr[4];
static hid_dev_t         g_hid_devs[MAX_HID_DEVS];
static usb_hub_t         g_hubs[MAX_USB_HUBS];
static msc_state_t       g_msc_devs[MAX_USB_MSC_DEVS];
static int               g_bg_hub_idx   = 0;
static uint8_t           g_bg_hub_port  = 1;

/* Active Tethering Device State */
static volatile uint8_t *g_ehci_op        = NULL;
static ehci_qh_t        *g_active_head    = NULL;
static int               g_active_cidx    = -1;
static int               g_active_port    = -1;
static bool              g_present        = false;
static bool              g_pending_phone  = false;
static bool              g_rx_armed       = false;
static usb_net_proto_t   g_proto          = USB_NET_NONE;
static net_rx_callback_t g_rx_cb          = NULL;

static uint8_t  g_dev_addr     = 0;
static uint8_t  g_ctrl_if      = 0;
static uint8_t  g_data_if      = 0;
static uint8_t  g_data_alt     = 0;
static uint8_t  g_ep_in        = 0;
static uint16_t g_ep_in_mps    = 512;
static uint8_t  g_ep_out       = 0;
static uint16_t g_ep_out_mps   = 512;
static uint8_t  g_rx_dt        = 0;
static uint8_t  g_tx_dt        = 0;
static uint32_t g_rndis_req_id = 1;
static uint16_t g_vid          = 0;
static uint16_t g_pid          = 0;
static uint8_t  g_tx_fails     = 0;
static uint8_t  g_rx_errs      = 0;

static uint8_t  g_mac[6]       = { 0x02, 0xAE, 0x74, 0xC7, 0x00, 0x01 };
static char     g_name[32]     = "USB Tethering";

static uint32_t g_tx_pkts  = 0;
static uint32_t g_rx_pkts  = 0;
static uint32_t g_tx_bytes = 0;
static uint32_t g_rx_bytes = 0;

static usb_dev_summary_t g_scan_devs[16];
static int               g_scan_count = 0;
static usb_wifi_info_t   g_usb_wifi;

/* -------------------------------------------------------------------------- */
/* MMIO & Barrier Helpers                                                     */
/* -------------------------------------------------------------------------- */
static inline void cpu_barrier(void) {
    __asm__ volatile("" ::: "memory");
}

static inline uint32_t ehci_read(volatile uint8_t *base, uint32_t off) {
    return *(volatile uint32_t *)(base + off);
}

static inline void ehci_write(volatile uint8_t *base, uint32_t off, uint32_t val) {
    *(volatile uint32_t *)(base + off) = val;
    (void)*(volatile uint32_t *)(base + off);
}

static void qtd_set_buf(ehci_qtd_t *q, const void *buf, uint32_t len) {
    uintptr_t a = (uintptr_t)buf;
    q->buf_ptr[0] = (uint32_t)a;
    if (len == 0) {
        for (int i = 1; i < 5; i++) q->buf_ptr[i] = 0;
        return;
    }
    uintptr_t page = (a & ~0xFFFU) + 0x1000U;
    for (int i = 1; i < 5; i++) {
        q->buf_ptr[i] = (uint32_t)page;
        page += 0x1000U;
    }
}

static void ehci_doorbell_sync(volatile uint8_t *op) {
    if (!op) return;
    ehci_write(op, EHCI_OP_USBSTS, (1U << 5));
    uint32_t cmd = ehci_read(op, EHCI_OP_USBCMD);
    ehci_write(op, EHCI_OP_USBCMD, cmd | (1U << 6));
    /* Fast busy-poll first (~1-2ms) so async doorbell doesn't stall keyboard/UI */
    for (int i = 0; i < 2500; i++) {
        if (ehci_read(op, EHCI_OP_USBSTS) & (1U << 5)) {
            ehci_write(op, EHCI_OP_USBSTS, (1U << 5));
            return;
        }
        io_wait();
    }
    for (int i = 0; i < 10; i++) {
        if (ehci_read(op, EHCI_OP_USBSTS) & (1U << 5)) {
            ehci_write(op, EHCI_OP_USBSTS, (1U << 5));
            return;
        }
        timer_sleep_ms(1);
    }
}

static void ehci_unlink_to_head(volatile uint8_t *op, ehci_qh_t *head) {
    if (!head) return;
    head->horiz_next = (uint32_t)(uintptr_t)head | 0x02U;
    cpu_barrier();
    ehci_doorbell_sync(op);
}

static void ehci_init_head_qh(ehci_qh_t *head) {
    memset(head, 0, sizeof(*head));
    head->horiz_next   = (uint32_t)(uintptr_t)head | 0x02U;
    head->ep_chars     = (1U << 15) | (64U << 16) | (2U << 12); /* H=1, HS, 64B */
    head->ep_caps      = (1U << 30); /* Mult = 1 */
    head->next_qtd     = 1U;
    head->alt_next_qtd = 1U;
    head->token        = QTD_TOK_HALTED;
}

static void ehci_stop_controller(volatile uint8_t *op) {
    if (!op) return;
    uint32_t cmd = ehci_read(op, EHCI_OP_USBCMD);
    ehci_write(op, EHCI_OP_USBCMD, cmd & ~1U);
    for (int i = 0; i < 40; i++) {
        if (ehci_read(op, EHCI_OP_USBSTS) & (1U << 12)) break;
        timer_sleep_ms(1);
    }
}

static bool ehci_start_controller(const pci_device_t *dev, int idx) {
    if (idx < 0 || idx >= 4) return false;
    if ((dev->bar[0] & 1U) || dev->bar[0] == 0) return false;
    uint32_t mmio_phys = dev->bar[0] & ~0xFU;
    if (mmio_phys < 0x00100000U) return false;

    pci_enable_bus_master(dev);

    if (paging_is_enabled() && !paging_map_mmio(mmio_phys, 0x2000U)) {
        return false;
    }

    volatile uint8_t *cap = (volatile uint8_t *)(uintptr_t)mmio_phys;
    uint8_t  caplen    = cap[0];
    uint32_t hcsparams = *(volatile uint32_t *)(cap + 0x04);
    uint32_t hccparams = *(volatile uint32_t *)(cap + 0x08);
    if (caplen < 0x10 || caplen > 0x80) return false;

    /* BIOS -> OS Legacy Ownership Handoff (Compaq Presario C700 ICH8M) */
    uint8_t found_eecp = 0;
    uint16_t orig_legsup_hi = 0;
    uint32_t orig_legctlsts = 0;
    uint8_t eecp = (uint8_t)((hccparams >> 8) & 0xFFU);
    int guard = 8;
    while (eecp >= 0x40 && guard-- > 0) {
        uint32_t leg = pci_cfg_read32(dev->bus, dev->slot, dev->func, eecp);
        if ((leg & 0xFFU) == 0x01U) {
            found_eecp = eecp;
            orig_legsup_hi = (uint16_t)(leg >> 16);
            orig_legctlsts = pci_cfg_read32(dev->bus, dev->slot, dev->func, (uint8_t)(eecp + 4));
            pci_cfg_write16(dev->bus, dev->slot, dev->func, (uint8_t)(eecp + 2),
                            (uint16_t)((leg >> 16) | 0x0100U));
            for (int w = 0; w < 80; w++) {
                uint32_t cur = pci_cfg_read32(dev->bus, dev->slot, dev->func, eecp);
                if ((cur & (1U << 16)) == 0) break;
                timer_sleep_ms(2);
            }
            pci_cfg_write16(dev->bus, dev->slot, dev->func, (uint8_t)(eecp + 4), 0);
            break;
        }
        eecp = (uint8_t)((leg >> 8) & 0xFFU);
    }

    volatile uint8_t *op = cap + caplen;
    ehci_stop_controller(op);

    /* Host Controller Reset */
    ehci_write(op, EHCI_OP_USBCMD, ehci_read(op, EHCI_OP_USBCMD) | (1U << 1));
    for (int i = 0; i < 100; i++) {
        if ((ehci_read(op, EHCI_OP_USBCMD) & (1U << 1)) == 0) break;
        timer_sleep_ms(1);
    }
    if (ehci_read(op, EHCI_OP_USBCMD) & (1U << 1)) return false;

    ehci_init_head_qh(&g_ctrl_heads[idx]);
    for (int f = 0; f < 1024; f++) g_periodic_lists[idx][f] = 1U;
    g_next_addr[idx] = 2U;

    ehci_write(op, EHCI_OP_USBINTR, 0);
    ehci_write(op, EHCI_OP_USBSTS, 0x3FU);
    ehci_write(op, EHCI_OP_CTRLDSSEG, 0);
    ehci_write(op, EHCI_OP_PERIODIC, (uint32_t)(uintptr_t)g_periodic_lists[idx]);
    ehci_write(op, EHCI_OP_ASYNCLIST, (uint32_t)(uintptr_t)&g_ctrl_heads[idx]);

    /* Enable Periodic + Async Schedule + Run (125us microframe SOFs active) */
    ehci_write(op, EHCI_OP_USBCMD, (8U << 16) | (1U << 5) | (1U << 4) | 1U);
    for (int i = 0; i < 40; i++) {
        if ((ehci_read(op, EHCI_OP_USBSTS) & (1U << 12)) == 0) break;
        timer_sleep_ms(1);
    }

    /* Route ALL ports to EHCI and power them on */
    ehci_write(op, EHCI_OP_CONFIGFLAG, 1U);

    int nports = (int)(hcsparams & 0x0FU);
    if (nports > 15) nports = 15;
    for (int p = 0; p < nports; p++) {
        uint32_t sc = ehci_read(op, EHCI_OP_PORTSC(p));
        /* Clear PortOwner (bit 13) + R/WC change bits (0x2A), assert Port Power (bit 12) */
        sc = (sc & ~(0x2AU | (1U << 13))) | (1U << 12);
        ehci_write(op, EHCI_OP_PORTSC(p), sc);
    }
    /* Full USB 2.0 T_ATTDB attach debounce + power-good settle time (>= 100ms) */
    timer_sleep_ms(120);

    g_ehcis[idx].active         = true;
    g_ehcis[idx].op             = op;
    g_ehcis[idx].nports         = nports;
    g_ehcis[idx].bus            = dev->bus;
    g_ehcis[idx].slot           = dev->slot;
    g_ehcis[idx].func           = dev->func;
    g_ehcis[idx].found_eecp     = found_eecp;
    g_ehcis[idx].orig_legsup_hi = orig_legsup_hi;
    g_ehcis[idx].orig_legctlsts = orig_legctlsts;
    return true;
}

static void ensure_all_ehci_running(void) {
    if (!g_ehci_inited) {
        memset(g_ehcis, 0, sizeof(g_ehcis));
        memset(g_port_state, 0, sizeof(g_port_state));
        memset(g_port_retry_ms, 0, sizeof(g_port_retry_ms));
        memset(g_hid_devs, 0, sizeof(g_hid_devs));
        memset(g_hubs, 0, sizeof(g_hubs));
        memset(g_msc_devs, 0, sizeof(g_msc_devs));
        g_bg_hub_idx = 0;
        g_bg_hub_port = 1;
        g_ehci_count = 0;
        int total = pci_get_count();
        for (int i = 0; i < total && g_ehci_count < 4; i++) {
            const pci_device_t *d = pci_get_device(i);
            if (!d) continue;
            if (d->class_code == 0x0C && d->subclass == 0x03 && d->prog_if == 0x20) {
                if (ehci_start_controller(d, g_ehci_count)) {
                    g_ehci_count++;
                }
            }
        }
        g_ehci_inited = true;
        return;
    }

    /* Guarantee controllers remain running with CONFIGFLAG=1 and PortPower=1 */
    for (int c = 0; c < g_ehci_count; c++) {
        if (!g_ehcis[c].active || !g_ehcis[c].op) continue;
        volatile uint8_t *op = g_ehcis[c].op;
        if (ehci_read(op, EHCI_OP_USBSTS) & (1U << 12)) {
            ehci_init_head_qh(&g_ctrl_heads[c]);
            ehci_write(op, EHCI_OP_PERIODIC, (uint32_t)(uintptr_t)g_periodic_lists[c]);
            ehci_write(op, EHCI_OP_ASYNCLIST, (uint32_t)(uintptr_t)&g_ctrl_heads[c]);
            ehci_write(op, EHCI_OP_USBCMD, (8U << 16) | (1U << 5) | (1U << 4) | 1U);
            ehci_write(op, EHCI_OP_CONFIGFLAG, 1U);
            for (int p = 0; p < g_ehcis[c].nports; p++) {
                uint32_t sc = ehci_read(op, EHCI_OP_PORTSC(p));
                ehci_write(op, EHCI_OP_PORTSC(p), (sc & ~(0x2AU | (1U << 13))) | (1U << 12));
            }
            timer_sleep_ms(100);
        }
    }
}

/* -------------------------------------------------------------------------- */
/* EHCI Control & Synchronous Bulk Transfers                                  */
/* -------------------------------------------------------------------------- */
static uint8_t alloc_usb_addr(int cidx) {
    if (cidx < 0 || cidx >= 4) return 0;
    if (g_next_addr[cidx] < 2U || g_next_addr[cidx] > 126U) return 0;
    return g_next_addr[cidx]++;
}

static int ehci_ctrl_xfer_ex(uint8_t addr, uint16_t ep0_mps,
                             uint8_t speed, uint8_t hub_addr, uint8_t hub_port,
                             uint8_t bmReq, uint8_t bReq, uint16_t wVal, uint16_t wIdx,
                             void *data, uint16_t wLen) {
    if (!g_ehci_op || !g_active_head) return -1;
    if (wLen > sizeof(g_ctrl_buf)) return -1;
    if (ep0_mps == 0) ep0_mps = 8;

    bool dir_in = (bmReq & 0x80U) != 0;
    g_setup_pkt.bmRequestType = bmReq;
    g_setup_pkt.bRequest      = bReq;
    g_setup_pkt.wValue        = wVal;
    g_setup_pkt.wIndex        = wIdx;
    g_setup_pkt.wLength       = wLen;

    if (!dir_in && wLen > 0 && data) {
        memcpy(g_ctrl_buf, data, wLen);
    }

    ehci_qtd_t *q_setup  = &g_qtd_pool[0];
    ehci_qtd_t *q_data   = &g_qtd_pool[1];
    ehci_qtd_t *q_status = &g_qtd_pool[2];

    memset(q_setup, 0, sizeof(ehci_qtd_t));
    memset(q_data, 0, sizeof(ehci_qtd_t));
    memset(q_status, 0, sizeof(ehci_qtd_t));

    q_setup->alt_next_qtd = 1U;
    q_setup->token        = QTD_TOK_LEN(8) | QTD_TOK_CERR(3) | QTD_TOK_PID_SETUP | QTD_TOK_ACTIVE;
    qtd_set_buf(q_setup, &g_setup_pkt, 8);

    if (wLen > 0) {
        q_setup->next_qtd     = (uint32_t)(uintptr_t)q_data;
        q_data->next_qtd      = (uint32_t)(uintptr_t)q_status;
        q_data->alt_next_qtd  = 1U;
        q_data->token         = QTD_TOK_DT | QTD_TOK_LEN(wLen) | QTD_TOK_CERR(3) |
                                (dir_in ? QTD_TOK_PID_IN : QTD_TOK_PID_OUT) | QTD_TOK_ACTIVE;
        qtd_set_buf(q_data, g_ctrl_buf, wLen);
    } else {
        q_setup->next_qtd = (uint32_t)(uintptr_t)q_status;
    }

    q_status->next_qtd     = 1U;
    q_status->alt_next_qtd = 1U;
    q_status->token        = QTD_TOK_DT | QTD_TOK_CERR(3) |
                             (dir_in ? QTD_TOK_PID_OUT : QTD_TOK_PID_IN) | QTD_TOK_ACTIVE;

    memset(&g_ctrl_qh, 0, sizeof(g_ctrl_qh));
    g_ctrl_qh.horiz_next   = (uint32_t)(uintptr_t)g_active_head | 0x02U;
    uint32_t c_flag        = (speed != 2U) ? (1U << 27) : 0U; /* Control EP flag for LS/FS TT */
    g_ctrl_qh.ep_chars     = (uint32_t)addr | ((uint32_t)(speed & 3U) << 12) |
                             (1U << 14) | c_flag | ((uint32_t)ep0_mps << 16);
    g_ctrl_qh.ep_caps      = (1U << 30);
    if (speed != 2U && hub_addr != 0U) {
        g_ctrl_qh.ep_caps |= ((uint32_t)(hub_port & 0x7FU) << 23) |
                             ((uint32_t)(hub_addr & 0x7FU) << 16);
    }
    g_ctrl_qh.next_qtd     = (uint32_t)(uintptr_t)q_setup;
    g_ctrl_qh.alt_next_qtd = 1U;

    bool was_rx = (g_rx_armed && g_active_cidx >= 0 &&
                   g_ehcis[g_active_cidx].op == g_ehci_op &&
                   g_active_head == &g_ctrl_heads[g_active_cidx]);
    if (was_rx) {
        g_active_head->horiz_next = (uint32_t)(uintptr_t)g_active_head | 0x02U;
        cpu_barrier();
        ehci_doorbell_sync(g_ehci_op);
    }

    cpu_barrier();
    g_active_head->horiz_next = (uint32_t)(uintptr_t)&g_ctrl_qh | 0x02U;
    cpu_barrier();

    bool ok = false;
    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 200U) {
        uint32_t st = q_status->token;
        uint32_t er = q_setup->token | (wLen ? q_data->token : 0U) | st;
        if (er & QTD_TOK_HALTED) break;
        if ((st & QTD_TOK_ACTIVE) == 0 &&
            (q_setup->token & QTD_TOK_ACTIVE) == 0 &&
            (wLen == 0 || (q_data->token & QTD_TOK_ACTIVE) == 0)) {
            ok = true;
            break;
        }
        cpu_pause();
    }

    ehci_unlink_to_head(g_ehci_op, g_active_head);
    if (was_rx) {
        g_active_head->horiz_next = (uint32_t)(uintptr_t)&g_rx_qh | 0x02U;
        cpu_barrier();
    }
    if (!ok) return -1;

    if (dir_in && wLen > 0) {
        uint32_t rem = (q_data->token >> 16) & 0x7FFFU;
        uint32_t got = (wLen >= rem) ? (wLen - rem) : 0U;
        if (data && got > 0) memcpy(data, g_ctrl_buf, got);
        return (int)got;
    }
    return (int)wLen;
}

static int ehci_ctrl_xfer(uint8_t addr, uint16_t ep0_mps,
                          uint8_t bmReq, uint8_t bReq, uint16_t wVal, uint16_t wIdx,
                          void *data, uint16_t wLen) {
    return ehci_ctrl_xfer_ex(addr, ep0_mps, 2U, 0U, 0U, bmReq, bReq, wVal, wIdx, data, wLen);
}

static bool ehci_bulk_out(const uint8_t *buf, uint16_t len) {
    if (!g_ehci_op || !g_active_head || !g_present || g_ep_out == 0 || len == 0 || len > sizeof(g_tx_buf)) return false;

    memcpy(g_tx_buf, buf, len);

    memset(&g_tx_qtd, 0, sizeof(g_tx_qtd));
    g_tx_qtd.next_qtd     = 1U;
    g_tx_qtd.alt_next_qtd = 1U;
    g_tx_qtd.token        = (g_tx_dt ? QTD_TOK_DT : 0U) | QTD_TOK_LEN(len) |
                            QTD_TOK_CERR(3) | QTD_TOK_PID_OUT | QTD_TOK_ACTIVE;
    qtd_set_buf(&g_tx_qtd, g_tx_buf, len);

    memset(&g_tx_qh, 0, sizeof(g_tx_qh));
    g_tx_qh.ep_chars     = (uint32_t)g_dev_addr | ((uint32_t)(g_ep_out & 0x0FU) << 8) |
                           (2U << 12) | (1U << 14) | ((uint32_t)g_ep_out_mps << 16);
    g_tx_qh.ep_caps      = (1U << 30);
    g_tx_qh.next_qtd     = (uint32_t)(uintptr_t)&g_tx_qtd;
    g_tx_qh.alt_next_qtd = 1U;

    bool was_rx = g_rx_armed;
    if (was_rx) {
        g_active_head->horiz_next = (uint32_t)(uintptr_t)g_active_head | 0x02U;
        cpu_barrier();
        ehci_doorbell_sync(g_ehci_op);
    }

    g_tx_qh.horiz_next = (uint32_t)(uintptr_t)g_active_head | 0x02U;
    cpu_barrier();
    g_active_head->horiz_next = (uint32_t)(uintptr_t)&g_tx_qh | 0x02U;
    cpu_barrier();

    bool ok = false;
    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 80U) {
        uint32_t tok = g_tx_qtd.token;
        if ((tok & QTD_TOK_ACTIVE) == 0) {
            if ((tok & (QTD_TOK_HALTED | QTD_TOK_ERR_MASK)) == 0) {
                g_tx_dt = (uint8_t)((tok & QTD_TOK_DT) ? 1 : 0);
                ok = true;
            } else if (tok & QTD_TOK_HALTED) {
                g_tx_dt = 0;
            }
            break;
        }
        cpu_pause();
    }

    ehci_unlink_to_head(g_ehci_op, g_active_head);

    if (ok) {
        g_tx_fails = 0;
    } else if (++g_tx_fails >= 3) {
        /* Avoid freezing GUI with repeated 80ms stalls on a broken USB cable/tether */
        g_present = false;
        g_rx_armed = false;
        return false;
    }

    if (was_rx) {
        g_active_head->horiz_next = (uint32_t)(uintptr_t)&g_rx_qh | 0x02U;
        cpu_barrier();
    }
    return ok;
}

static void arm_rx_qh(void) {
    if (!g_ehci_op || !g_active_head || !g_present || g_ep_in == 0) return;
    memset(&g_rx_qtd, 0, sizeof(g_rx_qtd));
    g_rx_qtd.next_qtd     = 1U;
    g_rx_qtd.alt_next_qtd = 1U;
    g_rx_qtd.token        = (g_rx_dt ? QTD_TOK_DT : 0U) | QTD_TOK_LEN(sizeof(g_rx_buf)) |
                            QTD_TOK_CERR(3) | QTD_TOK_PID_IN | QTD_TOK_ACTIVE;
    qtd_set_buf(&g_rx_qtd, g_rx_buf, sizeof(g_rx_buf));

    memset(&g_rx_qh, 0, sizeof(g_rx_qh));
    g_rx_qh.horiz_next   = (uint32_t)(uintptr_t)g_active_head | 0x02U;
    g_rx_qh.ep_chars     = (uint32_t)g_dev_addr | ((uint32_t)(g_ep_in & 0x0FU) << 8) |
                           (2U << 12) | (1U << 14) | ((uint32_t)g_ep_in_mps << 16);
    g_rx_qh.ep_caps      = (1U << 30);
    g_rx_qh.next_qtd     = (uint32_t)(uintptr_t)&g_rx_qtd;
    g_rx_qh.alt_next_qtd = 1U;

    cpu_barrier();
    g_active_head->horiz_next = (uint32_t)(uintptr_t)&g_rx_qh | 0x02U;
    cpu_barrier();
    g_rx_armed = true;
}

/* -------------------------------------------------------------------------- */
/* RNDIS Control Handshake Helpers                                            */
/* -------------------------------------------------------------------------- */
static bool rndis_send_cmd(const void *msg, uint16_t len) {
    return ehci_ctrl_xfer(g_dev_addr, 64, 0x21, 0x00, 0, g_ctrl_if, (void *)(uintptr_t)msg, len) >= 0;
}

static int rndis_recv_resp(void *buf, uint16_t max_len) {
    for (int retry = 0; retry < 25; retry++) {
        int n = ehci_ctrl_xfer(g_dev_addr, 64, 0xA1, 0x01, 0, g_ctrl_if, buf, max_len);
        if (n >= 12) return n;
        timer_sleep_ms(10);
    }
    return -1;
}

static bool rndis_init_handshake(void) {
    uint32_t req[8];
    uint8_t  rsp[128];

    memset(req, 0, sizeof(req));
    req[0] = RNDIS_MSG_INIT;
    req[1] = 24;
    req[2] = g_rndis_req_id++;
    req[3] = 1;
    req[4] = 0;
    req[5] = 2048;
    if (!rndis_send_cmd(req, 24)) return false;

    memset(rsp, 0, sizeof(rsp));
    int n = rndis_recv_resp(rsp, sizeof(rsp));
    if (n < 16) return false;
    uint32_t *r32 = (uint32_t *)rsp;
    if (r32[0] != RNDIS_MSG_INIT_CMPLT || r32[3] != 0) return false;

    memset(req, 0, sizeof(req));
    req[0] = RNDIS_MSG_QUERY;
    req[1] = 28;
    req[2] = g_rndis_req_id++;
    req[3] = OID_802_3_CURRENT_ADR;
    req[4] = 0;
    req[5] = 0;
    if (rndis_send_cmd(req, 28)) {
        memset(rsp, 0, sizeof(rsp));
        n = rndis_recv_resp(rsp, sizeof(rsp));
        if (n >= 24 && r32[0] == RNDIS_MSG_QUERY_CMPLT && r32[3] == 0 && r32[4] >= 6) {
            uint32_t off = 8U + r32[5];
            if (off + 6 <= (uint32_t)n) {
                memcpy(g_mac, rsp + off, 6);
                g_mac[0] = (uint8_t)((g_mac[0] & 0xFEU) | 0x02U);
                g_mac[5] ^= 0x5AU;
            }
        }
    }

    memset(req, 0, sizeof(req));
    req[0] = RNDIS_MSG_SET;
    req[1] = 32;
    req[2] = g_rndis_req_id++;
    req[3] = OID_GEN_CURRENT_FILTER;
    req[4] = 4;
    req[5] = 20;
    req[7] = 0x0000000FU;
    if (!rndis_send_cmd(req, 32)) return false;

    memset(rsp, 0, sizeof(rsp));
    n = rndis_recv_resp(rsp, sizeof(rsp));
    if (n >= 16 && r32[0] == RNDIS_MSG_SET_CMPLT && r32[3] == 0) {
        return true;
    }
    return true;
}

static int hex_nibble(uint16_t ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

static void read_cdc_ecm_mac(uint8_t i_mac) {
    if (i_mac == 0) return;
    uint8_t sbuf[64];
    int n = ehci_ctrl_xfer(g_dev_addr, 64, 0x80, 0x06, (uint16_t)(0x0300U | i_mac), 0x0409, sbuf, 32);
    if (n >= 26) {
        for (int b = 0; b < 6; b++) {
            uint16_t c1 = (uint16_t)(sbuf[2 + b * 4] | (sbuf[3 + b * 4] << 8));
            uint16_t c2 = (uint16_t)(sbuf[4 + b * 4] | (sbuf[5 + b * 4] << 8));
            int h1 = hex_nibble(c1), h2 = hex_nibble(c2);
            if (h1 >= 0 && h2 >= 0) g_mac[b] = (uint8_t)((h1 << 4) | h2);
        }
    }
}

/* -------------------------------------------------------------------------- */
/* USB Configuration Descriptor Parser (Finds RNDIS / CDC-ECM or Phone Class) */
/* -------------------------------------------------------------------------- */
static bool probe_config_tethering(uint8_t addr, uint8_t cfg_idx, uint8_t *out_cfg_val,
                                   usb_net_proto_t *out_proto, uint8_t *out_ctrl_if,
                                   uint8_t *out_data_if, uint8_t *out_data_alt,
                                   uint8_t *out_ep_in, uint16_t *out_in_mps,
                                   uint8_t *out_ep_out, uint16_t *out_out_mps,
                                   uint8_t *out_imac, uint8_t *out_first_cls,
                                   uint8_t *out_num_if, char *out_class_desc) {
    uint8_t hdr[9];
    if (ehci_ctrl_xfer(addr, 64, 0x80, 0x06, (uint16_t)(0x0200U | cfg_idx), 0, hdr, 9) < 9) {
        return false;
    }
    *out_cfg_val = hdr[5] ? hdr[5] : 1;
    *out_num_if  = hdr[4];

    uint16_t total_len = (uint16_t)(hdr[2] | ((uint16_t)hdr[3] << 8));
    if (total_len < 9) total_len = 9;
    if (total_len > 768) total_len = 768;
    uint8_t cfg[768];
    int got = ehci_ctrl_xfer(addr, 64, 0x80, 0x06, (uint16_t)(0x0200U | cfg_idx), 0, cfg, total_len);
    if (got < 9) return false;

    *out_cfg_val = cfg[5] ? cfg[5] : 1;
    *out_num_if  = cfg[4];
    *out_proto   = USB_NET_NONE;
    *out_imac    = 0;

    bool have_ctrl = false;
    bool in_data_if = false;
    uint8_t cur_if = 0, cur_alt = 0;
    uint8_t ep_in = 0, ep_out = 0;
    uint16_t in_mps = 512, out_mps = 512;
    uint8_t best_data_if = 0, best_data_alt = 0;
    uint8_t first_cls = 0, first_sub = 0;
    bool seen_if = false;

    int pos = 0;
    while (pos + 2 <= got) {
        uint8_t dlen  = cfg[pos];
        uint8_t dtype = cfg[pos + 1];
        if (dlen < 2 || pos + dlen > got) break;

        if (dtype == 0x04 && dlen >= 9) { /* Interface Descriptor */
            cur_if  = cfg[pos + 2];
            cur_alt = cfg[pos + 3];
            uint8_t cls = cfg[pos + 5];
            uint8_t sub = cfg[pos + 6];
            uint8_t pro = cfg[pos + 7];
            if (!seen_if) {
                seen_if   = true;
                first_cls = cls;
                first_sub = sub;
            }

            in_data_if = false;

            if ((cls == 0xE0 && sub == 0x01 && pro == 0x03) ||
                (cls == 0xEF && sub == 0x04 && pro == 0x01) ||
                (cls == 0x02 && sub == 0x02 && pro == 0xFF)) {
                *out_proto   = USB_NET_RNDIS;
                *out_ctrl_if = cur_if;
                have_ctrl    = true;
            } else if (cls == 0x02 && sub == 0x06) { /* CDC-ECM */
                *out_proto   = USB_NET_CDC_ECM;
                *out_ctrl_if = cur_if;
                have_ctrl    = true;
            } else if (have_ctrl && cls == 0x0A) { /* CDC Data */
                in_data_if = true;
                ep_in = 0; ep_out = 0;
            }
        } else if (dtype == 0x24 && dlen >= 4 && have_ctrl) {
            if (cfg[pos + 2] == 0x0F && dlen >= 5) {
                *out_imac = cfg[pos + 3];
            }
        } else if (dtype == 0x05 && dlen >= 7 && in_data_if) {
            uint8_t  ep_addr = cfg[pos + 2];
            uint8_t  attrs   = cfg[pos + 3] & 0x03U;
            uint16_t mps     = (uint16_t)(cfg[pos + 4] | ((uint16_t)(cfg[pos + 5] & 0x07U) << 8));
            if (attrs == 0x02U) {
                if (ep_addr & 0x80U) { ep_in = ep_addr & 0x0FU; in_mps = mps ? mps : 512; }
                else                 { ep_out = ep_addr & 0x0FU; out_mps = mps ? mps : 512; }
                if (ep_in && ep_out) {
                    best_data_if  = cur_if;
                    best_data_alt = cur_alt;
                    *out_data_if  = best_data_if;
                    *out_data_alt = best_data_alt;
                    *out_ep_in    = ep_in;
                    *out_in_mps   = in_mps;
                    *out_ep_out   = ep_out;
                    *out_out_mps  = out_mps;
                    *out_first_cls = first_cls;
                    return true;
                }
            }
        }
        pos += dlen;
    }

    *out_first_cls = first_cls;
    if (out_class_desc) {
        if (first_cls == 0x08) k_strcpy(out_class_desc, "Pendrive USB (Mass Storage)");
        else if (first_cls == 0x03) k_strcpy(out_class_desc, "USB HID (Mouse/Teclado)");
        else if (first_cls == 0x09) k_strcpy(out_class_desc, "USB Hub");
        else if (first_cls == 0x02 && first_sub == 0x0D) {
            k_strcpy(out_class_desc, "Android CDC-NCM (use modo RNDIS)");
        } else if (!seen_if || first_cls == 0x00 || first_cls == 0xFF || first_cls == 0x06) {
            k_strcpy(out_class_desc, "Celular Android (Ative Ancoragem USB!)");
        } else {
            k_strcpy(out_class_desc, "USB Classe 0x");
            char hb[4]; k_utoa(first_cls, hb, 16); k_strcat(out_class_desc, hb);
            k_strcat(out_class_desc, "/"); k_utoa(first_sub, hb, 16); k_strcat(out_class_desc, hb);
        }
    }
    return false;
}

static void record_scan_dev(int cidx, int port, uint16_t vid, uint16_t pid,
                            usb_net_proto_t proto, const char *desc) {
    /* Update existing entry for same (ctrl_idx, port) if already listed */
    for (int i = 0; i < g_scan_count; i++) {
        if (g_scan_devs[i].ctrl_idx == (uint8_t)cidx && g_scan_devs[i].port == (uint8_t)port) {
            g_scan_devs[i].present = true;
            g_scan_devs[i].vid = vid;
            g_scan_devs[i].pid = pid;
            g_scan_devs[i].proto = proto;
            k_strncpy(g_scan_devs[i].desc, desc, sizeof(g_scan_devs[i].desc));
            return;
        }
    }
    if (g_scan_count < 16) {
        usb_dev_summary_t *s = &g_scan_devs[g_scan_count++];
        s->present  = true;
        s->vid      = vid;
        s->pid      = pid;
        s->port     = (uint8_t)port;
        s->ctrl_idx = (uint8_t)cidx;
        s->proto    = proto;
        k_strncpy(s->desc, desc, sizeof(s->desc));
    }
}

/* -------------------------------------------------------------------------- */
/* USB HID Wireless Mouse & Boot Keyboard Driver (EHCI Periodic + TT Splits)  */
/* -------------------------------------------------------------------------- */
static void hid_arm_slot(hid_dev_t *h) {
    ehci_qtd_t *q = h->qtd;
    memset(q, 0, sizeof(*q));
    q->next_qtd     = 1U;
    q->alt_next_qtd = 1U;
    q->token        = (h->dt ? QTD_TOK_DT : 0U) | QTD_TOK_LEN(h->ep_mps) |
                      QTD_TOK_CERR(3) | QTD_TOK_PID_IN | QTD_TOK_ACTIVE;
    qtd_set_buf(q, h->buf, h->ep_mps);
    cpu_barrier();
    h->qh->cur_qtd      = 0U;
    h->qh->next_qtd     = (uint32_t)(uintptr_t)q;
    h->qh->alt_next_qtd = 1U;
    h->qh->token        = (h->dt ? QTD_TOK_DT : 0U);
    cpu_barrier();
}

static bool hid_slot_linked(int cidx, ehci_qh_t *target) {
    uint32_t p = g_periodic_lists[cidx][0];
    int guard = 16;
    while ((p & 1U) == 0 && guard-- > 0) {
        ehci_qh_t *cur = (ehci_qh_t *)(uintptr_t)(p & ~0x1FU);
        if (cur == target) return true;
        p = cur->horiz_next;
    }
    return false;
}

static void hid_register_periodic(hid_dev_t *h) {
    ehci_qh_t *qh = h->qh;
    memset(qh, 0, sizeof(*qh));
    qh->ep_chars = (uint32_t)h->addr | ((uint32_t)(h->ep_in & 0x0FU) << 8) |
                   ((uint32_t)(h->speed & 3U) << 12) | (1U << 14) |
                   ((uint32_t)h->ep_mps << 16);
    qh->ep_caps  = (1U << 30) | 0x01U; /* Mult=1, S-Mask=microframe 0 */
    if (h->speed != 2U && h->hub_addr != 0U) {
        qh->ep_caps |= ((uint32_t)(h->hub_port & 0x7FU) << 23) |
                       ((uint32_t)(h->hub_addr & 0x7FU) << 16) |
                       (0x1CU << 8); /* C-Mask=microframes 2,3,4 */
    }
    hid_arm_slot(h);
    if (!hid_slot_linked(h->cidx, qh)) {
        qh->horiz_next = g_periodic_lists[h->cidx][0];
        cpu_barrier();
        uint32_t ptr = (uint32_t)(uintptr_t)qh | 0x02U;
        for (int f = 0; f < 1024; f += 2) {
            g_periodic_lists[h->cidx][f] = ptr; /* 500 Hz low-latency polling (2 ms) */
        }
        cpu_barrier();
    }
}

static int hid_alloc_slot(int cidx, uint8_t addr, uint8_t ep_in) {
    /* Reuse existing slot for same endpoint if present */
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (g_hid_devs[i].active && g_hid_devs[i].cidx == (uint8_t)cidx &&
            g_hid_devs[i].addr == addr && g_hid_devs[i].ep_in == ep_in) {
            return i;
        }
    }
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (!g_hid_devs[i].active) return i;
    }
    return -1;
}

static int32_t hid_read_bits(const uint8_t *buf, uint32_t len, uint32_t bit_off, uint32_t bits, bool is_signed) {
    if (bits == 0 || bits > 16) return 0;
    uint32_t val = 0;
    for (uint32_t i = 0; i < bits; i++) {
        uint32_t bpos = bit_off + i;
        uint32_t byte = bpos >> 3;
        if (byte >= len) break;
        if (buf[byte] & (1U << (bpos & 7U))) val |= (1U << i);
    }
    if (is_signed && (val & (1U << (bits - 1U)))) {
        val |= ~((1U << bits) - 1U);
    }
    return (int32_t)val;
}

static int8_t clamp_i8(int32_t v) {
    if (v > 127)  return 127;
    if (v < -127) return -127;
    return (int8_t)v;
}

/* Minimal HID Report Descriptor parser for non-boot / Report-ID / 12-bit/16-bit 2.4GHz mice */
static bool hid_parse_mouse_rdesc(const uint8_t *rd, int rlen, hid_dev_t *out) {
    uint32_t usage_page = 0;
    uint32_t rep_size = 0, rep_count = 0;
    uint32_t usages[16];
    int n_usages = 0;
    uint32_t cur_rid = 0;
    uint32_t id_bits[16];
    memset(id_bits, 0, sizeof(id_bits));

    int col_depth = 0;
    int mouse_col_depth = -1;
    uint32_t col_usage_page = 0, col_usage = 0;
    bool got_btn = false, got_x = false, got_y = false, got_w = false;

    int i = 0;
    while (i < rlen) {
        uint8_t b = rd[i++];
        if (b == 0xFEU) { /* Long item */
            if (i + 2 > rlen) break;
            uint8_t dsz = rd[i];
            i += 2 + dsz;
            continue;
        }
        uint8_t sz_code = b & 0x03U;
        uint8_t dsz = (sz_code == 3U) ? 4U : sz_code;
        uint8_t type = (b >> 2) & 0x03U;
        uint8_t tag  = (b >> 4) & 0x0FU;
        if (i + dsz > rlen) break;
        uint32_t val = 0;
        for (uint8_t k = 0; k < dsz; k++) val |= ((uint32_t)rd[i + k] << (8U * k));
        i += dsz;

        if (type == 1U) { /* Global */
            if (tag == 0U) usage_page = val;
            else if (tag == 7U) rep_size = val;
            else if (tag == 9U) rep_count = val;
            else if (tag == 8U) { /* Report ID */
                cur_rid = val & 0x0FU;
                if (id_bits[cur_rid] == 0) id_bits[cur_rid] = 8U;
            }
        } else if (type == 2U) { /* Local */
            if (tag == 0U && n_usages < 16) {
                usages[n_usages++] = val;
                col_usage_page = usage_page;
                col_usage = val;
            } else if (tag == 1U && n_usages == 0) {
                col_usage_page = usage_page;
                col_usage = val;
            }
        } else if (type == 0U) { /* Main */
            if (tag == 10U) { /* Collection */
                col_depth++;
                if (val == 0x01U && col_usage_page == 0x01U && col_usage == 0x02U && mouse_col_depth < 0) {
                    mouse_col_depth = col_depth;
                }
                n_usages = 0;
            } else if (tag == 12U) { /* End Collection */
                if (col_depth == mouse_col_depth) mouse_col_depth = -1;
                if (col_depth > 0) col_depth--;
                n_usages = 0;
            } else if (tag == 8U) { /* Input */
                uint32_t bit_pos = id_bits[cur_rid];
                bool is_const = (val & 0x01U) != 0;
                if (mouse_col_depth >= 0 && !is_const && rep_size > 0 && rep_size <= 16) {
                    for (uint32_t c = 0; c < rep_count; c++) {
                        uint32_t u = (c < (uint32_t)n_usages) ? usages[c] : (n_usages > 0 ? usages[n_usages - 1] : 0U);
                        if (usage_page == 0x09U && !got_btn) {
                            got_btn = true;
                            out->report_id = (uint8_t)cur_rid;
                            out->btn_off = (uint8_t)bit_pos;
                        } else if (usage_page == 0x01U && u == 0x30U && !got_x) {
                            got_x = true;
                            out->report_id = (uint8_t)cur_rid;
                            out->x_off = (uint8_t)bit_pos;
                            out->x_bits = (uint8_t)rep_size;
                        } else if (usage_page == 0x01U && u == 0x31U && !got_y) {
                            got_y = true;
                            out->y_off = (uint8_t)bit_pos;
                            out->y_bits = (uint8_t)rep_size;
                        } else if (usage_page == 0x01U && u == 0x38U && !got_w) {
                            got_w = true;
                            out->w_off = (uint8_t)bit_pos;
                            out->w_bits = (uint8_t)rep_size;
                        }
                        bit_pos += rep_size;
                    }
                    id_bits[cur_rid] = bit_pos;
                } else {
                    id_bits[cur_rid] = bit_pos + rep_size * rep_count;
                }
                n_usages = 0;
            } else {
                n_usages = 0;
            }
        }
    }
    return got_x && got_y;
}

static uint8_t usb_hid_keycode_to_aether(uint8_t kc, uint8_t mods) {
    bool shift = (mods & 0x22U) != 0;
    bool ctrl  = (mods & 0x11U) != 0;
    if (kc >= 0x04 && kc <= 0x1D) {
        uint8_t ch = (uint8_t)('a' + (kc - 0x04));
        if (ctrl) {
            if (ch == 'c') return KEY_CTRL_C;
            if (ch == 'q') return KEY_CTRL_Q;
            if (ch == 's') return KEY_CTRL_S;
            if (ch == 'l') return KEY_CTRL_L;
        }
        return shift ? (uint8_t)(ch - 32) : ch;
    }
    static const char num_n[10] = { '1','2','3','4','5','6','7','8','9','0' };
    static const char num_s[10] = { '!','@','#','$','%','^','&','*','(',')' };
    if (kc >= 0x1E && kc <= 0x27) return (uint8_t)(shift ? num_s[kc - 0x1E] : num_n[kc - 0x1E]);
    switch (kc) {
        case 0x28: return '\n';
        case 0x29: return KEY_ESC;
        case 0x2A: return '\b';
        case 0x2B: return '\t';
        case 0x2C: return ' ';
        case 0x2D: return shift ? '_' : '-';
        case 0x2E: return shift ? '+' : '=';
        case 0x2F: return shift ? '{' : '[';
        case 0x30: return shift ? '}' : ']';
        case 0x31: return shift ? '|' : '\\';
        case 0x33: return shift ? ':' : ';';
        case 0x34: return shift ? '"' : '\'';
        case 0x35: return shift ? '~' : '`';
        case 0x36: return shift ? '<' : ',';
        case 0x37: return shift ? '>' : '.';
        case 0x38: return shift ? '?' : '/';
        case 0x3A: return KEY_F1;
        case 0x3E: return KEY_F5;
        case 0x4A: return KEY_HOME;
        case 0x4B: return KEY_PGUP;
        case 0x4C: return KEY_DEL;
        case 0x4D: return KEY_END;
        case 0x4E: return KEY_PGDN;
        case 0x4F: return KEY_RIGHT;
        case 0x50: return KEY_LEFT;
        case 0x51: return KEY_DOWN;
        case 0x52: return KEY_UP;
        default:   return KEY_NONE;
    }
}

static bool hid_key_repeatable(uint8_t kc) {
    /* Never auto-repeat action/function/escape keys to prevent accidental spam */
    if (kc == 0x28U || kc == 0x29U || kc == 0x2BU) return false; /* Enter, Esc, Tab */
    if (kc >= 0x39U && kc <= 0x45U) return false;                /* CapsLock, F1-F12 */
    return true;
}

void usb_hid_poll(void) {
    uint32_t now_ms = timer_get_ms();
    int preset = kbd_get_repeat_preset();
    uint32_t rep_delay = (preset >= 2) ? 175U : (preset == 1 ? 240U : 400U);
    uint32_t rep_rate  = (preset >= 2) ? 20U  : (preset == 1 ? 32U  : 55U);

    for (int i = 0; i < MAX_HID_DEVS; i++) {
        hid_dev_t *h = &g_hid_devs[i];
        if (!h->active || !h->qtd || !h->qh || !h->buf) continue;
        uint32_t tok = h->qtd->token;

        if ((tok & QTD_TOK_ACTIVE) == 0U) {
            if ((tok & (QTD_TOK_HALTED | QTD_TOK_ERR_MASK)) == 0U) {
                h->errs = 0;
                h->dt = (uint8_t)((tok & QTD_TOK_DT) ? 1U : 0U);
                uint32_t rem = (tok >> 16) & 0x7FFFU;
                uint32_t actual = (h->ep_mps >= rem) ? (uint32_t)(h->ep_mps - rem) : 0U;

                if (h->is_kbd && actual >= 3U) {
                    uint8_t mods = h->buf[0];
                    uint8_t cur[6];
                    memset(cur, 0, sizeof(cur));
                    bool rep_still_held = false;
                    uint8_t fallback_held = 0U;
                    for (int k = 0; k < 6 && (uint32_t)(2 + k) < actual; k++) {
                        cur[k] = h->buf[2 + k];
                        if (cur[k] == 0U || cur[k] == 0x01U) continue;
                        if (cur[k] == h->rep_hid) rep_still_held = true;
                        fallback_held = cur[k];
                        bool seen = false;
                        for (int p = 0; p < 6; p++) {
                            if (h->prev_keys[p] == cur[k]) { seen = true; break; }
                        }
                        if (!seen) {
                            uint8_t mapped = usb_hid_keycode_to_aether(cur[k], mods);
                            if (mapped != KEY_NONE) {
                                kbd_inject_key(mapped);
                                h->rep_hid     = cur[k];
                                h->rep_mods    = mods;
                                h->rep_next_ms = now_ms + rep_delay;
                                rep_still_held = true;
                            }
                        }
                    }
                    if (!rep_still_held) {
                        if (fallback_held != 0U) {
                            h->rep_hid     = fallback_held;
                            h->rep_mods    = mods;
                            h->rep_next_ms = now_ms + rep_delay;
                        } else {
                            h->rep_hid = 0U;
                        }
                    } else if (h->rep_mods != mods) {
                        h->rep_mods = mods;
                    }
                    memcpy(h->prev_keys, cur, 6);
                } else if (!h->is_kbd && actual >= 3U) {
                    if (h->use_boot) {
                        uint8_t btn = h->buf[0] & 0x07U;
                        int8_t  dx  = (int8_t)h->buf[1];
                        int8_t  dy  = (int8_t)h->buf[2];
                        int8_t  wh  = (actual >= 4U) ? (int8_t)h->buf[3] : 0;
                        mouse_handle_usb_hid_report(btn, dx, dy, wh);
                    } else if (h->report_id == 0U || (actual >= 4U && h->buf[0] == h->report_id)) {
                        uint8_t btn = (uint8_t)(hid_read_bits(h->buf, actual, h->btn_off, 3, false) & 0x07);
                        int32_t dx  = hid_read_bits(h->buf, actual, h->x_off, h->x_bits, true);
                        int32_t dy  = hid_read_bits(h->buf, actual, h->y_off, h->y_bits, true);
                        int32_t wh  = h->w_bits ? hid_read_bits(h->buf, actual, h->w_off, h->w_bits, true) : 0;
                        mouse_handle_usb_hid_report(btn, clamp_i8(dx), clamp_i8(dy), clamp_i8(wh));
                    }
                }
            } else if (tok & QTD_TOK_HALTED) {
                h->rep_hid = 0U;
                if (++h->errs >= 24U) {
                    h->active = false;
                    continue;
                }
            }
            hid_arm_slot(h);
        }

        /* Software typematic auto-repeat while USB HID key remains held (report stays idle) */
        if (h->is_kbd && h->rep_hid != 0U && hid_key_repeatable(h->rep_hid) &&
            (int32_t)(now_ms - h->rep_next_ms) >= 0) {
            uint8_t mapped = usb_hid_keycode_to_aether(h->rep_hid, h->rep_mods);
            if (mapped != KEY_NONE) {
                kbd_inject_key(mapped);
            }
            h->rep_next_ms = now_ms + rep_rate;
        }
    }
}

int usb_hid_mouse_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (g_hid_devs[i].active && !g_hid_devs[i].is_kbd) n++;
    }
    return n;
}

int usb_hid_kbd_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_HID_DEVS; i++) {
        if (g_hid_devs[i].active && g_hid_devs[i].is_kbd) n++;
    }
    return n;
}

/* -------------------------------------------------------------------------- */
/* Realtek 8811CU / 8821CU (rtw8821cu) Bare-Metal USB Wi-Fi Driver            */
/* Based on lwfinger/rtw88 register sequences + linux-firmware RTW8821C.BIN   */
/* -------------------------------------------------------------------------- */
typedef struct {
    bool     attached;
    uint8_t  chip_type; /* USB_WIFI_CHIP_RTW88 or USB_WIFI_CHIP_ZT9101 */
    int      cidx;
    int      root_port;
    uint8_t  addr;
    uint8_t  speed;
    uint8_t  hub_addr;
    uint8_t  hub_port;
    uint16_t ep0_mps;
    uint8_t  ep_in;
    uint16_t ep_in_mps;
    uint8_t  ep_int;
    uint8_t  ep_out[4];
    uint16_t ep_out_mps[4];
    uint8_t  ep_out_dt[4];
    uint8_t  num_out;
    uint8_t  tx_dt;
    uint8_t  rx_dt;
} rtw_usb_ctx_t;

static rtw_usb_ctx_t g_rtw;
static uint8_t    g_rtw_tx_buf[4224] __attribute__((aligned(4096)));
static uint8_t    g_rtw_rx_buf[4096] __attribute__((aligned(4096)));
static ehci_qh_t  g_rtw_qh;
static ehci_qtd_t g_rtw_qtd;

static bool zt_is_9101_id(uint16_t vid, uint16_t pid) {
    if (vid == 0x350BU && pid == 0x9101U) return true;
    if (vid == 0x2310U && pid == 0x9086U) return true;
    return false;
}

static bool rtw_is_8821cu_id(uint16_t vid, uint16_t pid) {
    if (vid == 0x0BDAU) {
        switch (pid) {
            case 0x2006U: case 0x8731U: case 0x8811U: case 0xB811U:
            case 0xB820U: case 0xB82BU: case 0xC80CU: case 0xC811U:
            case 0xC820U: case 0xC821U: case 0xC82AU: case 0xC82BU:
                return true;
            default:
                return false;
        }
    }
    if (vid == 0x2001U && pid == 0x331DU) return true;
    if (vid == 0x2C4EU && pid == 0x0105U) return true;
    if (vid == 0x7392U && (pid == 0xC811U || pid == 0xD811U)) return true;
    return false;
}

static const char *other_wifi_name(uint16_t vid, uint16_t pid) {
    if (vid == 0x0BDAU) {
        switch (pid) {
            case 0x8179U: case 0x0179U: case 0xF179U: return "Realtek RTL8188EU/FU Wi-Fi";
            case 0xB711U: return "Realtek RTL8188GU Wi-Fi";
            case 0x8176U: case 0x8178U: case 0x818BU: return "Realtek RTL8192CU/EU Wi-Fi";
            default: break;
        }
    }
    if (vid == 0x148FU) {
        if (pid == 0x7601U) return "MediaTek MT7601U Wi-Fi";
        if (pid == 0x5370U || pid == 0x3070U) return "Ralink RT5370/RT3070 Wi-Fi";
    }
    if (vid == 0x0E8DU && (pid == 0x7610U || pid == 0x7612U)) return "MediaTek MT7610U/MT7612U Wi-Fi";
    if (vid == 0x0CF3U && (pid == 0x9271U || pid == 0x7015U)) return "Qualcomm Atheros AR9271 Wi-Fi";
    return NULL;
}

static bool rtw_set_ehci_ctx(void) {
    if (!g_rtw.attached || g_rtw.cidx < 0 || g_rtw.cidx >= g_ehci_count) return false;
    if (!g_ehcis[g_rtw.cidx].active || !g_ehcis[g_rtw.cidx].op) return false;
    g_ehci_op     = g_ehcis[g_rtw.cidx].op;
    g_active_head = &g_ctrl_heads[g_rtw.cidx];
    return true;
}

static void rtw_reg_sec(uint32_t addr, uint8_t *data) {
    if (addr <= 0xFFU || (addr >= 0x1000U && addr <= 0x10FFU)) {
        uint8_t b = data[0];
        ehci_ctrl_xfer_ex(g_rtw.addr, g_rtw.ep0_mps, g_rtw.speed, g_rtw.hub_addr, g_rtw.hub_port,
                          0x40, 0x05, 0x04E0U, 0, &b, 1);
    }
}

static uint32_t rtw_rd(uint32_t addr, uint16_t len) {
    uint8_t d[4] = {0, 0, 0, 0};
    ehci_ctrl_xfer_ex(g_rtw.addr, g_rtw.ep0_mps, g_rtw.speed, g_rtw.hub_addr, g_rtw.hub_port,
                      0xC0, 0x05, (uint16_t)addr, 0, d, len);
    rtw_reg_sec(addr, d);
    return (uint32_t)d[0] | ((uint32_t)d[1] << 8) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 24);
}
static uint8_t  rtw_r8(uint32_t a)  { return (uint8_t)rtw_rd(a, 1); }
static uint16_t rtw_r16(uint32_t a) { return (uint16_t)rtw_rd(a, 2); }
static uint32_t rtw_r32(uint32_t a) { return rtw_rd(a, 4); }

static void rtw_wr(uint32_t addr, uint32_t val, uint16_t len) {
    uint8_t d[4];
    d[0] = (uint8_t)(val & 0xFFU);
    d[1] = (uint8_t)((val >> 8) & 0xFFU);
    d[2] = (uint8_t)((val >> 16) & 0xFFU);
    d[3] = (uint8_t)((val >> 24) & 0xFFU);
    ehci_ctrl_xfer_ex(g_rtw.addr, g_rtw.ep0_mps, g_rtw.speed, g_rtw.hub_addr, g_rtw.hub_port,
                      0x40, 0x05, (uint16_t)addr, 0, d, len);
    rtw_reg_sec(addr, d);
}
static void rtw_w8(uint32_t a, uint8_t v)   { rtw_wr(a, v, 1); }
static void rtw_w16(uint32_t a, uint16_t v) { rtw_wr(a, v, 2); }
static void rtw_w32(uint32_t a, uint32_t v) { rtw_wr(a, v, 4); }

static bool rtw_poll_reg(uint32_t reg, uint32_t mask, uint32_t target, int max_ms) {
    for (int i = 0; i < max_ms; i++) {
        if ((rtw_r32(reg) & mask) == target) return true;
        timer_sleep_ms(1);
    }
    return false;
}

static bool rtw_bulk_xfer(uint8_t ep, uint16_t mps, bool is_in, uint8_t *buf, uint32_t len,
                          uint8_t *dt_io, uint32_t timeout_ms, uint32_t *out_actual) {
    if (!rtw_set_ehci_ctx() || ep == 0 || len == 0) return false;
    if (mps == 0) mps = 512;

    memset(&g_rtw_qtd, 0, sizeof(g_rtw_qtd));
    g_rtw_qtd.next_qtd     = 1U;
    g_rtw_qtd.alt_next_qtd = 1U;
    g_rtw_qtd.token        = (*dt_io ? QTD_TOK_DT : 0U) | QTD_TOK_LEN(len) |
                             QTD_TOK_CERR(3) | (is_in ? QTD_TOK_PID_IN : QTD_TOK_PID_OUT) |
                             QTD_TOK_ACTIVE;
    qtd_set_buf(&g_rtw_qtd, buf, len);

    memset(&g_rtw_qh, 0, sizeof(g_rtw_qh));
    g_rtw_qh.horiz_next   = (uint32_t)(uintptr_t)g_active_head | 0x02U;
    g_rtw_qh.ep_chars     = (uint32_t)g_rtw.addr | ((uint32_t)(ep & 0x0FU) << 8) |
                            ((uint32_t)(g_rtw.speed & 3U) << 12) | (1U << 14) |
                            ((uint32_t)mps << 16);
    g_rtw_qh.ep_caps      = (1U << 30);
    if (g_rtw.speed != 2U && g_rtw.hub_addr != 0U) {
        g_rtw_qh.ep_caps |= ((uint32_t)(g_rtw.hub_port & 0x7FU) << 23) |
                            ((uint32_t)(g_rtw.hub_addr & 0x7FU) << 16);
    }
    g_rtw_qh.next_qtd     = (uint32_t)(uintptr_t)&g_rtw_qtd;
    g_rtw_qh.alt_next_qtd = 1U;

    cpu_barrier();
    g_active_head->horiz_next = (uint32_t)(uintptr_t)&g_rtw_qh | 0x02U;
    cpu_barrier();

    bool ok = false;
    uint32_t actual = 0;
    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < timeout_ms) {
        uint32_t tok = g_rtw_qtd.token;
        if ((tok & QTD_TOK_ACTIVE) == 0) {
            if ((tok & (QTD_TOK_HALTED | QTD_TOK_ERR_MASK)) == 0) {
                *dt_io = (uint8_t)((tok & QTD_TOK_DT) ? 1U : 0U);
                uint32_t rem = (tok >> 16) & 0x7FFFU;
                actual = (len >= rem) ? (len - rem) : 0U;
                ok = true;
            } else if (tok & QTD_TOK_HALTED) {
                *dt_io = 0U;
            }
            break;
        }
        cpu_pause();
    }

    ehci_unlink_to_head(g_ehci_op, g_active_head);
    if (out_actual) *out_actual = actual;
    return ok;
}

static bool rtw_pwr_seq_usb(void) {
    /* trans_carddis_to_cardemu_8821c (USB mask) */
    rtw_w8(0x004AU, (uint8_t)(rtw_r8(0x004AU) & ~0x01U));
    rtw_w8(0x0005U, (uint8_t)(rtw_r8(0x0005U) & ~0x98U));
    /* trans_cardemu_to_act_8821c (USB mask) */
    rtw_w8(0x0020U, (uint8_t)(rtw_r8(0x0020U) | 0x01U));
    timer_sleep_ms(2);
    rtw_w8(0x0000U, (uint8_t)(rtw_r8(0x0000U) & ~0x20U));
    rtw_w8(0x0005U, (uint8_t)(rtw_r8(0x0005U) & ~0x1CU));
    if (!rtw_poll_reg(0x0006U, 0x02U, 0x02U, 100)) return false;
    rtw_w8(0x0006U, (uint8_t)(rtw_r8(0x0006U) | 0x01U));
    rtw_w8(0x0005U, (uint8_t)(rtw_r8(0x0005U) & ~0x80U));
    rtw_w8(0x0005U, (uint8_t)(rtw_r8(0x0005U) & ~0x18U));
    rtw_w8(0x10C3U, (uint8_t)(rtw_r8(0x10C3U) | 0x01U));
    rtw_w8(0x0005U, (uint8_t)(rtw_r8(0x0005U) | 0x01U));
    if (!rtw_poll_reg(0x0005U, 0x01U, 0x00U, 100)) return false;
    rtw_w8(0x0020U, (uint8_t)(rtw_r8(0x0020U) | 0x08U));
    rtw_w8(0x007CU, (uint8_t)(rtw_r8(0x007CU) & ~0x02U));
    rtw_w8(0x00F5U, (uint8_t)(rtw_r8(0x00F5U) & ~0x01U));
    return true;
}

static bool rtw_power_on(void) {
    /* pre_system_cfg */
    rtw_w8(0x001CU, 0);
    rtw_w32(0x0064U, rtw_r32(0x0064U) | (1U << 29) | (1U << 28));
    rtw_w32(0x004CU, rtw_r32(0x004CU) & ~((1U << 25) | (1U << 26)));
    rtw_w32(0x0040U, rtw_r32(0x0040U) | (1U << 2));
    rtw_w8(0x0002U, (uint8_t)(rtw_r8(0x0002U) & ~0x03U));

    if (!rtw_pwr_seq_usb()) return false;

    /* __rtw_mac_init_system_cfg (sys_func_en = 0xD8) */
    rtw_w32(0x1080U, rtw_r32(0x1080U) | (1U << 16) | (1U << 8));
    rtw_w8(0x0003U, (uint8_t)(rtw_r8(0x0003U) | 0xD8U));
    rtw_w8(0x1103U, (uint8_t)((rtw_r8(0x1103U) & 0xF0U) | 0x0CU));
    uint32_t mcufw = rtw_r32(0x0080U);
    if (mcufw & (1U << 20)) {
        rtw_w32(0x0080U, mcufw & ~(1U << 20));
        rtw_w32(0x0040U, rtw_r32(0x0040U) & ~(1U << 19));
    }
    return true;
}

static void rtw_cpu_enable(bool en) {
    if (en) {
        rtw_w8(0x001DU, (uint8_t)(rtw_r8(0x001DU) | 0x80U)); /* BIT_WLMCU_IOIF */
        rtw_w8(0x0003U, (uint8_t)(rtw_r8(0x0003U) | 0x04U)); /* BIT_FEN_CPUEN */
    } else {
        rtw_w8(0x0003U, (uint8_t)(rtw_r8(0x0003U) & ~0x04U));
        rtw_w8(0x001DU, (uint8_t)(rtw_r8(0x001DU) & ~0x80U));
    }
}

static bool rtw_iddma_dl(uint32_t src, uint32_t dst, uint32_t len, bool first) {
    if (!rtw_poll_reg(0x1208U, (1U << 31), 0, 100)) return false;
    uint32_t ctrl = (1U << 29) | (1U << 31) | (len & 0x3FFFFU);
    if (!first) ctrl |= (1U << 24);
    rtw_w32(0x1200U, src);
    rtw_w32(0x1204U, dst);
    rtw_w32(0x1208U, ctrl);
    return rtw_poll_reg(0x1208U, (1U << 31), 0, 100);
}

static bool rtw_dl_mem(const uint8_t *data, uint32_t dst, uint32_t size) {
    uint8_t ep_out = g_rtw.ep_out[0];
    uint16_t mps = g_rtw.ep_out_mps[0];
    if (!ep_out) return false;

    rtw_w32(0x1208U, rtw_r32(0x1208U) | (1U << 25)); /* RESET_CHKSUM_STS */
    uint32_t off = 0;
    bool first = true;
    while (off < size) {
        uint32_t chunk = size - off;
        if (chunk > 0x1000U) chunk = 0x1000U;
        uint32_t send_sz = chunk;
        if (((send_sz + 48U) & 511U) == 0U) send_sz++;

        memset(g_rtw_tx_buf, 0, 48);
        uint32_t *desc = (uint32_t *)g_rtw_tx_buf;
        desc[0] = (send_sz & 0xFFFFU) | (48U << 16) | (1U << 26); /* size, offset=48, LS=1 */
        desc[1] = (16U << 8);                                     /* QSEL_BEACON=16 */
        uint16_t csum = 0;
        uint16_t *w = (uint16_t *)g_rtw_tx_buf;
        for (int i = 0; i < 16; i++) csum ^= w[i];
        desc[7] = csum;
        memcpy(g_rtw_tx_buf + 48, data + off, chunk);
        if (send_sz > chunk) g_rtw_tx_buf[48 + chunk] = 0;

        if (!rtw_bulk_xfer(ep_out, mps, false, g_rtw_tx_buf, 48U + send_sz, &g_rtw.tx_dt, 250, NULL)) {
            return false;
        }
        if (!rtw_iddma_dl(0x18780000U + 48U, dst + off, chunk, first)) {
            return false;
        }
        first = false;
        off += chunk;
    }

    uint8_t fw_ctrl = rtw_r8(0x0080U);
    if (rtw_r32(0x1208U) & (1U << 27)) {
        if (dst < 0x00200000U) fw_ctrl = (uint8_t)((fw_ctrl | 0x08U) & ~0x10U);
        else                   fw_ctrl = (uint8_t)((fw_ctrl | 0x20U) & ~0x40U);
        rtw_w8(0x0080U, fw_ctrl);
        return false;
    }
    if (dst < 0x00200000U) fw_ctrl |= (uint8_t)(0x08U | 0x10U);
    else                   fw_ctrl |= (uint8_t)(0x20U | 0x40U);
    rtw_w8(0x0080U, fw_ctrl);
    return true;
}

static int32_t rtw_download_fw(void) {
    if (!fat32_is_mounted()) return -10;
    fat32_entry_t st;
    if (!fat32_stat("/FW/RTW8821C.BIN", &st) || st.is_dir || st.size < 128 || st.size > 262144) {
        return -11;
    }
    uint8_t *fw = (uint8_t *)kmalloc(st.size);
    if (!fw) return -12;
    uint32_t got = 0;
    if (!fat32_read_file("/FW/RTW8821C.BIN", fw, st.size, &got) || got != st.size) {
        kfree(fw);
        return -13;
    }

    uint16_t sig = (uint16_t)(fw[0] | ((uint16_t)fw[1] << 8));
    uint16_t ver = (uint16_t)(fw[4] | ((uint16_t)fw[5] << 8));
    uint8_t  mem_usage = fw[0x18];
    uint32_t dmem_addr, dmem_sz, imem_addr, imem_sz, emem_addr, emem_sz;
    memcpy(&dmem_addr, fw + 0x20, 4); memcpy(&dmem_sz, fw + 0x24, 4);
    memcpy(&imem_sz,   fw + 0x30, 4); memcpy(&emem_sz, fw + 0x34, 4);
    memcpy(&emem_addr, fw + 0x38, 4); memcpy(&imem_addr, fw + 0x3C, 4);
    dmem_sz += 8U;
    imem_sz += 8U;
    emem_sz = (mem_usage & 0x10U) ? (emem_sz + 8U) : 0U;
    if (sig != 0x8821U || (64U + dmem_sz + imem_sz + emem_sz) != got) {
        kfree(fw);
        return -14;
    }
    g_usb_wifi.fw_ver   = ver;
    g_usb_wifi.fw_bytes = got;

    rtw_cpu_enable(false);

    /* Backup registers per mac.c download_firmware_reg_backup */
    uint8_t  b_pq   = rtw_r8(0x010DU);
    uint8_t  b_cr   = rtw_r8(0x0100U);
    uint16_t b_fp1  = rtw_r16(0x0230U);
    uint32_t b_rqpn = rtw_r32(0x022CU) | (1U << 31);
    uint8_t  b_bcn  = rtw_r8(0x0550U);

    rtw_w8(0x010DU, 0);
    rtw_w8(0x0100U, 0x05U); /* HCI_TXDMA_EN | TXDMA_EN */
    rtw_w32(0x1330U, (1U << 31));
    rtw_w16(0x0230U, 0x0200U);
    rtw_w32(0x022CU, b_rqpn);
    rtw_w8(0x0550U, (uint8_t)((b_bcn & ~0x08U) | 0x10U));

    /* Reset platform */
    rtw_w8(0x1082U, (uint8_t)(rtw_r8(0x1082U) & ~0x01U));
    rtw_w8(0x0009U, (uint8_t)(rtw_r8(0x0009U) & ~0x40U));
    rtw_w8(0x1082U, (uint8_t)(rtw_r8(0x1082U) | 0x01U));
    rtw_w8(0x0009U, (uint8_t)(rtw_r8(0x0009U) | 0x40U));

    uint16_t val = (uint16_t)((rtw_r16(0x0080U) & 0x3800U) | 0x0001U);
    rtw_w16(0x0080U, val);

    int32_t rc = 0;
    const uint8_t *p = fw + 64U;
    if (!rtw_dl_mem(p, dmem_addr & ~0x80000000U, dmem_sz)) { rc = -15; goto out; }
    p += dmem_sz;
    if (!rtw_dl_mem(p, imem_addr & ~0x80000000U, imem_sz)) { rc = -16; goto out; }
    p += imem_sz;
    if (emem_sz && !rtw_dl_mem(p, emem_addr & ~0x80000000U, emem_sz)) { rc = -17; goto out; }

    /* Restore backed-up regs */
    rtw_w8(0x010DU, b_pq);
    rtw_w8(0x0100U, b_cr);
    rtw_w32(0x1330U, (1U << 31));
    rtw_w16(0x0230U, b_fp1);
    rtw_w32(0x022CU, b_rqpn);
    rtw_w8(0x0550U, b_bcn);

    /* End flow */
    rtw_w32(0x0210U, (1U << 2));
    uint16_t fc = rtw_r16(0x0080U);
    if ((fc & 0x0050U) == 0x0050U) {
        fc = (uint16_t)((fc | (1U << 14)) & ~1U);
        rtw_w16(0x0080U, fc);
    }
    rtw_cpu_enable(true);

    g_usb_wifi.fw_loaded = true;
    /* Wait for FW_READY: (BIT15|BIT14|BIT6|BIT5|BIT4|BIT3|BIT2) on masked 0x0080 */
    uint32_t mask = 0xCFFFU;
    uint32_t want = (1U << 15) | (1U << 14) | (1U << 6) | (1U << 5) | (1U << 4) | (1U << 3) | (1U << 2);
    if (rtw_poll_reg(0x0080U, mask, want, 250)) {
        g_usb_wifi.fw_ready = true;
    } else {
        g_usb_wifi.fw_dbg7 = rtw_r32(0x10FCU);
        rc = -18;
    }

out:
    g_usb_wifi.mcufw_ctrl = rtw_r16(0x0080U);
    if (rc < 0 && rc != -18) {
        rtw_w8(0x0080U, (uint8_t)(rtw_r8(0x0080U) & ~1U));
        rtw_w8(0x0003U, (uint8_t)(rtw_r8(0x0003U) | 0x04U));
    }
    kfree(fw);
    return rc;
}

static bool rtw_read_efuse_mac(uint8_t out_mac[6]) {
    uint8_t phy[512];
    uint8_t log[512];
    memset(phy, 0xFF, sizeof(phy));
    memset(log, 0xFF, sizeof(log));

    /* Switch EFUSE bank 1 & disable LDO25 */
    uint32_t ldo = rtw_r32(0x0034U);
    ldo = (ldo & ~(3U << 8)) | (1U << 8);
    rtw_w32(0x0034U, ldo);
    rtw_w8(0x0037U, (uint8_t)(rtw_r8(0x0037U) & ~0x80U));

    uint32_t ctl = rtw_r32(0x0030U);
    for (uint32_t addr = 0; addr < 416U; addr++) {
        ctl &= ~(0xFFU | 0xFF00U);
        ctl |= (addr << 8);
        rtw_w32(0x0030U, ctl & ~(1U << 31));
        bool ready = false;
        for (int tries = 0; tries < 20; tries++) {
            ctl = rtw_r32(0x0030U);
            if (ctl & (1U << 31)) { ready = true; break; }
            timer_sleep_ms(1);
        }
        if (!ready) return false;
        phy[addr] = (uint8_t)(ctl & 0xFFU);
        if (addr >= 2 && phy[addr] == 0xFFU && phy[addr - 1] == 0xFFU) break;
    }

    /* Decode logical efuse map (efuse.c) */
    uint32_t pi = 0;
    while (pi + 1 < 416U) {
        uint8_t h1 = phy[pi], h2 = phy[pi + 1];
        if (h1 == 0xFFU || ((h1 & 0x1FU) == 0x0FU && h2 == 0xFFU)) break;
        uint8_t blk, wen;
        if ((h1 & 0x1FU) == 0x0FU) {
            blk = (uint8_t)(((h2 & 0xF0U) >> 1) | ((h1 >> 5) & 0x07U));
            wen = h2 & 0x0FU;
            pi += 2;
        } else {
            blk = (uint8_t)((h1 & 0xF0U) >> 4);
            wen = h1 & 0x0FU;
            pi += 1;
        }
        for (int i = 0; i < 4; i++) {
            if (wen & (1U << i)) continue;
            uint32_t li = ((uint32_t)blk << 3) + ((uint32_t)i << 1);
            if (pi + 1 >= 416U || li + 1 >= 512U) break;
            log[li] = phy[pi];
            log[li + 1] = phy[pi + 1];
            pi += 2;
        }
    }

    memcpy(out_mac, log + 0x11AU, 6);
    bool nonzero = false, nonff = false;
    for (int i = 0; i < 6; i++) {
        if (out_mac[i] != 0x00U) nonzero = true;
        if (out_mac[i] != 0xFFU) nonff = true;
    }
    return nonzero && nonff;
}

static void rtw_add_ap(const wifi_ap_info_t *ap) {
    if (!ap->ssid[0]) return;
    for (int i = 0; i < g_usb_wifi.ap_count; i++) {
        if (memcmp(g_usb_wifi.aps[i].bssid, ap->bssid, 6) == 0) {
            g_usb_wifi.aps[i] = *ap;
            return;
        }
    }
    if (g_usb_wifi.ap_count < USB_WIFI_MAX_APS) {
        g_usb_wifi.aps[g_usb_wifi.ap_count++] = *ap;
    }
}

static wpa2_ptk_t g_wifi_ptk;
static bool       g_wifi_has_tk = false;
static uint64_t   g_wifi_tx_pn  = 1U;
static uint16_t   g_wifi_tx_seq = 1U;

static void wifi_ensure_probe_mac(void) {
    bool nz = false;
    for (int i = 0; i < 6; i++) {
        if (g_usb_wifi.mac[i] != 0) nz = true;
    }
    if (!nz) {
        g_usb_wifi.mac[0] = 0x02U;
        g_usb_wifi.mac[1] = 0xAEU;
        g_usb_wifi.mac[2] = 0x74U;
        g_usb_wifi.mac[3] = 0x80U;
        g_usb_wifi.mac[4] = (uint8_t)(g_usb_wifi.vid & 0xFFU);
        g_usb_wifi.mac[5] = (uint8_t)(g_usb_wifi.pid & 0xFFU);
    }
}

static bool rtw_send_80211_frame(const uint8_t *frm, uint16_t len, bool is_mgmt) {
    if (!g_rtw.attached || g_rtw.num_out == 0 || !frm || len == 0 || len > 1800U) return false;
    uint8_t ep_out = g_rtw.ep_out[0];
    uint16_t mps   = g_rtw.ep_out_mps[0];
    if (!ep_out) return false;
    uint32_t send_sz = len;
    if (((send_sz + 48U) & 511U) == 0U) send_sz++;

    memset(g_rtw_tx_buf, 0, 48U);
    uint32_t *desc = (uint32_t *)g_rtw_tx_buf;
    desc[0] = (send_sz & 0xFFFFU) | (48U << 16) | (1U << 26) | (1U << 27);
    desc[1] = ((is_mgmt ? 18U : 12U) << 8); /* QSEL_MGNT=18 / QSEL_BE=12 */
    uint16_t csum = 0;
    uint16_t *w = (uint16_t *)g_rtw_tx_buf;
    for (int i = 0; i < 16; i++) csum ^= w[i];
    desc[7] = csum;
    memcpy(g_rtw_tx_buf + 48U, frm, len);
    if (send_sz > len) g_rtw_tx_buf[48U + len] = 0;
    return rtw_bulk_xfer(ep_out, mps, false, g_rtw_tx_buf, 48U + send_sz, &g_rtw.ep_out_dt[0], 120, NULL);
}

static void rtw_passive_rx_scan(void) {
    if (!g_rtw.ep_in) return;
    /* Basic MAC RX/TX setup (rtw8821c_mac_init subset) */
    rtw_w8(0x0100U, 0xFFU);
    rtw_w8(0x060FU, 0x04U);
    rtw_w16(0x06A0U, 0xFFFFU);
    rtw_w16(0x06A2U, 0x0FFFU);
    rtw_w16(0x06A4U, 0xFFFFU);
    rtw_w32(0x0608U, 0xE400220EU | 0x0000000FU); /* WLAN_RCR_CFG + AB/AM/APM/AAP */
    rtw_w8(0x0283U, (uint8_t)(rtw_r8(0x0283U) & ~0x80U));
    rtw_w16(0x0280U, 0x0000U); /* disable RX aggregation for clean single frames */

    g_usb_wifi.rx_pkts = 0;
    g_usb_wifi.rx_beacons = 0;
    g_usb_wifi.ap_count = 0;
    wifi_ensure_probe_mac();

    uint8_t preq[96];
    size_t plen = wifi_build_probe_req(g_usb_wifi.mac, "", preq, sizeof(preq));
    if (plen > 0) (void)rtw_send_80211_frame(preq, (uint16_t)plen, true);

    uint32_t t0 = timer_get_ms();
    uint32_t next_probe = t0 + 300U;
    while ((timer_get_ms() - t0) < 900U) {
        if (plen > 0 && (int32_t)(timer_get_ms() - next_probe) >= 0) {
            (void)rtw_send_80211_frame(preq, (uint16_t)plen, true);
            next_probe = timer_get_ms() + 300U;
        }
        uint32_t got = 0;
        if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                           sizeof(g_rtw_rx_buf), &g_rtw.rx_dt, 35, &got)) {
            continue;
        }
        if (got < 24U) continue;
        uint32_t off = 0;
        while (off + 24U <= got) {
            uint32_t w0;
            memcpy(&w0, g_rtw_rx_buf + off, 4);
            uint32_t pkt_len = w0 & 0x3FFFU;
            uint32_t drv_sz  = ((w0 >> 16) & 0x0FU) * 8U;
            uint32_t shift   = (w0 >> 24) & 0x03U;
            uint32_t hdr_off = 24U + drv_sz + shift;
            if (pkt_len == 0 || off + hdr_off + pkt_len > got) break;

            g_usb_wifi.rx_pkts++;
            const uint8_t *frm = g_rtw_rx_buf + off + hdr_off;
            if (pkt_len >= 36U && (frm[0] == 0x80U || frm[0] == 0x50U)) {
                g_usb_wifi.rx_beacons++;
                wifi_ap_info_t ap;
                if (wifi_parse_beacon_body(frm + 16, -65, frm + 24, pkt_len - 24U, &ap)) {
                    rtw_add_ap(&ap);
                }
            }
            uint32_t step = (hdr_off + pkt_len + 7U) & ~7U;
            if (step == 0) break;
            off += step;
        }
    }
}

/* -------------------------------------------------------------------------- */
/* Shandong ZTop Microelectronics ZT9101 / S9101 (350B:9101 / 2310:9086)      */
/* Based on ZT9101_linux_V1.2.106.20230830 + ZT9101_fw_r3205 (/FW/ZT9101.BIN) */
/* -------------------------------------------------------------------------- */
#define ZT_TXDESC_LEN        20U
#define ZT_TXDESC_PACK_LEN   4U
#define ZT_RXDESC_LEN        16U
#define ZT_RXDESC_PACK_LEN   4U
#define ZT_RXD_FRAME_LEN     24U
#define ZT_TX_CMD_PARAM_LEN  12U
#define ZT_RX_CMD_PARAM_LEN  8U
#define ZT_FW_BLOCK_SZ       (512U - ZT_TXDESC_LEN - ZT_TXDESC_PACK_LEN) /* 488 */

#define ZT_TYPE_CMD          0U
#define ZT_TYPE_FW           1U
#define ZT_TYPE_FRAME        3U

#define ZT_MAILBOX_INT_FIN   0x03E8U
#define ZT_MAILBOX_REG_INT   0x03F0U

#define ZT_CMD_HAL_ARS_INIT  0x2FU
#define ZT_CMD_CHNLBW_MODE   0x48U
#define ZT_CMD_HAL_FW_INIT   0x4BU
#define ZT_CMD_MLME_SITE     0x5BU
#define ZT_CMD_EFUSE_GET     0xAFU
#define ZT_CMD_ARS_SWITCH    0xF8U

static uint32_t zt_rd(uint32_t addr, uint16_t len) {
    uint8_t d[4] = {0, 0, 0, 0};
    ehci_ctrl_xfer_ex(g_rtw.addr, g_rtw.ep0_mps, g_rtw.speed, g_rtw.hub_addr, g_rtw.hub_port,
                      0xC0, 0x05, (uint16_t)addr, 0, d, len);
    return (uint32_t)d[0] | ((uint32_t)d[1] << 8) | ((uint32_t)d[2] << 16) | ((uint32_t)d[3] << 24);
}
static uint8_t  zt_r8(uint32_t a)  { return (uint8_t)zt_rd(a, 1); }
static uint16_t zt_r16(uint32_t a) { return (uint16_t)zt_rd(a, 2); }
static uint32_t zt_r32(uint32_t a) { return zt_rd(a, 4); }

static void zt_wr(uint32_t addr, uint32_t val, uint16_t len) {
    uint8_t d[4];
    d[0] = (uint8_t)(val & 0xFFU);
    d[1] = (uint8_t)((val >> 8) & 0xFFU);
    d[2] = (uint8_t)((val >> 16) & 0xFFU);
    d[3] = (uint8_t)((val >> 24) & 0xFFU);
    ehci_ctrl_xfer_ex(g_rtw.addr, g_rtw.ep0_mps, g_rtw.speed, g_rtw.hub_addr, g_rtw.hub_port,
                      0x40, 0x05, (uint16_t)addr, 0, d, len);
}
static void zt_w8(uint32_t a, uint8_t v)   { zt_wr(a, v, 1); }
static void zt_w32(uint32_t a, uint32_t v) { zt_wr(a, v, 4); }

static int zt_cmd_out_idx(void) {
    return (g_rtw.num_out >= 2) ? 1 : 0;
}

static uint16_t zt_txdesc_chksum(uint8_t *ptx) {
    uint16_t sum = 0;
    for (int i = 0; i < 9; i++) {
        uint16_t w = (uint16_t)ptx[i * 2] | ((uint16_t)ptx[i * 2 + 1] << 8);
        sum ^= w;
    }
    ptx[18] = (uint8_t)(sum & 0xFFU);
    ptx[19] = (uint8_t)((sum >> 8) & 0xFFU);
    return sum;
}

static uint16_t zt_fw_chksum(const uint8_t *buf, uint32_t len) {
    uint16_t sum = 0;
    uint32_t words = len / 2U;
    for (uint32_t i = 0; i < words; i++) {
        uint16_t w = (uint16_t)buf[i * 2U] | ((uint16_t)buf[i * 2U + 1U] << 8);
        sum ^= w;
    }
    return sum;
}

static bool zt_power_on(void) {
    uint8_t v8 = zt_r8(0x00ACU);
    if (v8 & 0x10U) {
        (void)zt_r16(0x00ECU);
        uint32_t v32 = zt_r32(0x00ACU);
        v32 &= ~(1U << 11);
        zt_w32(0x00ACU, v32);
        v32 &= ~(1U << 10);
        zt_w32(0x00ACU, v32);
        v32 |= (1U << 10);
        zt_w32(0x00ACU, v32);
        timer_sleep_ms(10);
        for (int t = 0; t < 15; t++) {
            if (zt_r32(0x00ACU) & (1U << 11)) break;
            timer_sleep_ms(1);
        }
        zt_w8(0x00ACU, 0x00U);
    }

    v8 = (uint8_t)(zt_r8(0x00ACU) & ~0x10U);
    zt_w8(0x00ACU, v8);
    v8 = (uint8_t)(v8 & ~0x01U);
    zt_w8(0x00ACU, v8);
    v8 |= 0x01U;
    zt_w8(0x00ACU, v8);
    timer_sleep_ms(10);

    for (int t = 0; t < 120; t++) {
        if (zt_r8(0x00ACU) & 0x10U) return true;
        timer_sleep_ms(1);
    }
    return false;
}

static int32_t zt_write_firmware(uint8_t which, const uint8_t *fw, uint32_t len) {
    int out_idx = zt_cmd_out_idx();
    uint8_t  ep_out = g_rtw.ep_out[out_idx];
    uint16_t mps    = g_rtw.ep_out_mps[out_idx];
    if (!ep_out || !g_rtw.ep_in || len == 0) return -15;

    uint32_t align_len = ((len + 3U) / 4U) * 4U;
    if ((align_len % ZT_FW_BLOCK_SZ) == 0U) align_len += 4U;

    uint8_t *padded = (uint8_t *)kzalloc(align_len);
    if (!padded) return -12;
    memcpy(padded, fw, len);

    uint32_t block_num = (align_len + ZT_FW_BLOCK_SZ - 1U) / ZT_FW_BLOCK_SZ;
    uint16_t fw_sum    = zt_fw_chksum(padded, align_len);
    uint32_t send_size = 0;
    uint32_t remain    = align_len;

    for (uint32_t i = 0; i < block_num; i++) {
        memset(g_rtw_tx_buf, 0, ZT_TXDESC_LEN + ZT_FW_BLOCK_SZ + ZT_TXDESC_PACK_LEN);
        uint32_t dw0 = ZT_TYPE_FW | (1U << 18); /* TYPE_FW | HWSEQ_EN */
        if (i == 0U)              dw0 |= (1U << 11);
        if (i == block_num - 1U)  dw0 |= (1U << 10);
        if (which & 1U)           dw0 |= (1U << 12);
        memcpy(g_rtw_tx_buf, &dw0, 4);

        uint32_t send_once = (remain > ZT_FW_BLOCK_SZ) ? ZT_FW_BLOCK_SZ : remain;
        memcpy(g_rtw_tx_buf + ZT_TXDESC_LEN, padded + send_size, send_once);
        uint32_t send_len = ZT_TXDESC_LEN + send_once;

        if (i == block_num - 1U) {
            uint32_t sum32 = fw_sum;
            memcpy(g_rtw_tx_buf + send_len, &sum32, 4);
            send_len  += ZT_TXDESC_PACK_LEN;
            send_once += ZT_TXDESC_PACK_LEN;
        }
        g_rtw_tx_buf[8] = (uint8_t)(send_once & 0xFFU);
        g_rtw_tx_buf[9] = (uint8_t)((send_once >> 8) & 0xFFU);
        zt_txdesc_chksum(g_rtw_tx_buf);

        if (!rtw_bulk_xfer(ep_out, mps, false, g_rtw_tx_buf, send_len,
                           &g_rtw.ep_out_dt[out_idx], 250, NULL)) {
            kfree(padded);
            return which ? -17 : -15;
        }
        send_size += send_once;
        remain    = (remain > send_once) ? (remain - send_once) : 0U;
        timer_sleep_ms(1);
    }
    kfree(padded);

    uint32_t ack_got = 0;
    for (int t = 0; t < 20; t++) {
        if (rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                          512U, &g_rtw.rx_dt, 60, &ack_got) && ack_got >= ZT_RXDESC_LEN + 4U) {
            if ((g_rtw_rx_buf[0] & 0x03U) == ZT_TYPE_FW) {
                uint8_t st = g_rtw_rx_buf[16];
                if (st != 0x00U) return -(20 + (int32_t)st);
                return 0;
            }
        }
        timer_sleep_ms(5);
    }
    return -19;
}

static int32_t zt_download_fw(void) {
    if (!fat32_is_mounted()) return -10;
    fat32_entry_t st;
    if (!fat32_stat("/FW/ZT9101.BIN", &st) || st.is_dir || st.size < 64 || st.size > 262144) {
        return -11;
    }
    uint8_t *fw = (uint8_t *)kmalloc(st.size);
    if (!fw) return -12;
    uint32_t got = 0;
    if (!fat32_read_file("/FW/ZT9101.BIN", fw, st.size, &got) || got != st.size) {
        kfree(fw);
        return -13;
    }

    uint16_t magic = (uint16_t)(fw[0] | ((uint16_t)fw[1] << 8));
    uint16_t iface = (uint16_t)(fw[2] | ((uint16_t)fw[3] << 8));
    uint8_t  fwnum = fw[5];
    if (magic != 0xAFFAU || iface != 0x9188U || fwnum < 2U || got < (uint32_t)(6U + fwnum * 14U)) {
        kfree(fw);
        return -14;
    }

    uint32_t fw0_off = 0, fw0_len = 0, fw1_off = 0, fw1_len = 0;
    uint32_t pos = 6U;
    for (uint8_t k = 0; k < fwnum; k++) {
        uint16_t ftype = (uint16_t)(fw[pos] | ((uint16_t)fw[pos + 1U] << 8));
        uint32_t fver  = 0, flen = 0, foff = 0;
        memcpy(&fver, fw + pos + 2U, 4);
        memcpy(&flen, fw + pos + 6U, 4);
        memcpy(&foff, fw + pos + 10U, 4);
        if (foff + flen > got) { kfree(fw); return -14; }
        if (ftype == 0U) {
            fw0_off = foff;
            fw0_len = flen;
            g_usb_wifi.fw_ver = (uint16_t)(fver & 0xFFFFU);
        } else if (flen > 32U) {
            fw1_off = foff + 32U;
            fw1_len = flen - 32U;
        }
        pos += 14U;
    }
    if (fw0_len == 0 || fw1_len == 0) {
        kfree(fw);
        return -14;
    }
    g_usb_wifi.fw_bytes = got;

    /* Disable MCU -> Enable MCU -> check eFuse error reg 0xF4 bit 0 */
    zt_w8(0x0094U, (uint8_t)(zt_r8(0x0094U) & 0x18U));
    zt_w8(0x0094U, (uint8_t)(zt_r8(0x0094U) | 0x06U));
    if (zt_r8(0x00F4U) & 0x01U) {
        kfree(fw);
        return -24;
    }

    int32_t rc = zt_write_firmware(0U, fw + fw0_off, fw0_len);
    if (rc == 0) rc = zt_write_firmware(1U, fw + fw1_off, fw1_len);
    kfree(fw);
    if (rc < 0) return rc;

    g_usb_wifi.fw_loaded = true;
    /* MCU startup: 0x94 |= 0x01, then Mailbox 0x03E8 == 0x55 check */
    zt_w8(0x0094U, (uint8_t)(zt_r8(0x0094U) | 0x01U));
    zt_w32(ZT_MAILBOX_INT_FIN, 0x12345678U);
    zt_w8(ZT_MAILBOX_REG_INT, 0x01U);

    for (int t = 0; t < 250; t++) {
        uint32_t stv = zt_r32(ZT_MAILBOX_INT_FIN);
        g_usb_wifi.mcufw_ctrl = (uint16_t)(stv & 0xFFFFU);
        if (stv == 0x55U) {
            g_usb_wifi.fw_ready = true;
            return 0;
        }
        timer_sleep_ms(3);
    }
    return -18;
}

static bool zt_mcu_cmd(uint32_t cmd, const uint32_t *send_buf, uint32_t send_words,
                       uint32_t *recv_buf, uint32_t recv_words) {
    if (send_words > 64U || recv_words > 64U) return false;
    int out_idx = zt_cmd_out_idx();
    uint8_t  ep_out = g_rtw.ep_out[out_idx];
    uint16_t mps    = g_rtw.ep_out_mps[out_idx];
    if (!ep_out || !g_rtw.ep_in) return false;

    uint32_t snd_len = ZT_TXDESC_LEN + ZT_TX_CMD_PARAM_LEN + send_words * 4U;
    memset(g_rtw_tx_buf, 0, snd_len);
    uint32_t dw0 = ZT_TYPE_CMD | (1U << 18);
    memcpy(g_rtw_tx_buf, &dw0, 4);
    uint16_t plen = (uint16_t)(ZT_TX_CMD_PARAM_LEN + send_words * 4U);
    g_rtw_tx_buf[8] = (uint8_t)(plen & 0xFFU);
    g_rtw_tx_buf[9] = (uint8_t)((plen >> 8) & 0xFFU);
    zt_txdesc_chksum(g_rtw_tx_buf);

    uint32_t hdr[3] = { cmd, send_words, recv_words };
    memcpy(g_rtw_tx_buf + ZT_TXDESC_LEN, hdr, 12);
    if (send_words && send_buf) {
        memcpy(g_rtw_tx_buf + ZT_TXDESC_LEN + ZT_TX_CMD_PARAM_LEN, send_buf, send_words * 4U);
    }

    if (!rtw_bulk_xfer(ep_out, mps, false, g_rtw_tx_buf, snd_len,
                       &g_rtw.ep_out_dt[out_idx], 200, NULL)) {
        return false;
    }

    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 400U) {
        uint32_t got = 0;
        if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                           512U, &g_rtw.rx_dt, 60, &got)) {
            continue;
        }
        if (got >= ZT_RXDESC_LEN + ZT_RX_CMD_PARAM_LEN && (g_rtw_rx_buf[0] & 0x03U) == ZT_TYPE_CMD) {
            if (recv_words && recv_buf) {
                uint32_t avail = got - (ZT_RXDESC_LEN + ZT_RX_CMD_PARAM_LEN);
                uint32_t want  = recv_words * 4U;
                if (want > avail) want = avail;
                memcpy(recv_buf, g_rtw_rx_buf + ZT_RXDESC_LEN + ZT_RX_CMD_PARAM_LEN, want);
            }
            return true;
        }
    }
    return false;
}

static bool zt_read_efuse_mac(uint8_t out_mac[6]) {
    uint32_t code = 1U; /* WLAN_EEPORM_MAC */
    uint32_t out_words[16];
    memset(out_words, 0, sizeof(out_words));
    if (!zt_mcu_cmd(ZT_CMD_EFUSE_GET, &code, 1U, out_words, 16U)) return false;

    const uint8_t *raw = (const uint8_t *)out_words;
    memcpy(out_mac, raw + 1, 6);
    bool nonzero = false, nonff = false;
    for (int i = 0; i < 6; i++) {
        if (out_mac[i] != 0x00U) nonzero = true;
        if (out_mac[i] != 0xFFU) nonff = true;
    }
    return nonzero && nonff;
}

static bool zt_send_80211_frame(const uint8_t *frm, uint16_t len) {
    if (!g_rtw.attached || g_rtw.num_out == 0 || !frm || len == 0 || len > 1800U) return false;
    uint8_t ep_out = g_rtw.ep_out[0];
    uint16_t mps   = g_rtw.ep_out_mps[0];
    if (!ep_out) return false;

    uint32_t tot = ZT_TXDESC_LEN + (uint32_t)len;
    if ((tot & 511U) == 0U) tot += 4U;
    memset(g_rtw_tx_buf, 0, ZT_TXDESC_LEN);
    uint32_t dw0 = ZT_TYPE_FRAME | (1U << 18); /* TYPE_FRAME | HWSEQ_EN */
    memcpy(g_rtw_tx_buf, &dw0, 4);
    g_rtw_tx_buf[8] = (uint8_t)(len & 0xFFU);
    g_rtw_tx_buf[9] = (uint8_t)((len >> 8) & 0xFFU);
    zt_txdesc_chksum(g_rtw_tx_buf);
    memcpy(g_rtw_tx_buf + ZT_TXDESC_LEN, frm, len);
    if (tot > ZT_TXDESC_LEN + len) memset(g_rtw_tx_buf + ZT_TXDESC_LEN + len, 0, tot - (ZT_TXDESC_LEN + len));
    return rtw_bulk_xfer(ep_out, mps, false, g_rtw_tx_buf, tot, &g_rtw.ep_out_dt[0], 120, NULL);
}

static bool wifi_tx_80211(const uint8_t *frm, uint16_t len, bool is_mgmt) {
    if (g_rtw.chip_type == USB_WIFI_CHIP_ZT9101) return zt_send_80211_frame(frm, len);
    if (g_rtw.chip_type == USB_WIFI_CHIP_RTW88)  return rtw_send_80211_frame(frm, len, is_mgmt);
    return false;
}

static bool wifi_rx_extract_80211(const uint8_t *buf, uint32_t got, uint32_t *off_io,
                                  const uint8_t **out_frm, uint32_t *out_len) {
    uint32_t off = *off_io;
    if (g_rtw.chip_type == USB_WIFI_CHIP_ZT9101) {
        if (off + ZT_RXD_FRAME_LEN > got) return false;
        uint32_t dw0 = 0, dw1 = 0;
        memcpy(&dw0, buf + off, 4);
        memcpy(&dw1, buf + off + 4, 4);
        if ((dw0 & 0x03U) != ZT_TYPE_FRAME) return false;
        uint32_t drv_sz  = ((dw0 >> 14) & 0x0FU) * 8U;
        uint32_t hdr_off = ZT_RXD_FRAME_LEN + drv_sz;
        uint32_t pkt_len = dw1 & 0x3FFFU;
        if (pkt_len == 0 || off + hdr_off + pkt_len > got) return false;
        *out_frm = buf + off + hdr_off;
        *out_len = pkt_len;
        uint32_t step = (hdr_off + pkt_len + 7U) & ~7U;
        *off_io = (step > 0) ? (off + step) : got;
        return true;
    } else if (g_rtw.chip_type == USB_WIFI_CHIP_RTW88) {
        if (off + 24U > got) return false;
        uint32_t w0 = 0;
        memcpy(&w0, buf + off, 4);
        uint32_t pkt_len = w0 & 0x3FFFU;
        uint32_t drv_sz  = ((w0 >> 16) & 0x0FU) * 8U;
        uint32_t shift   = (w0 >> 24) & 0x03U;
        uint32_t hdr_off = 24U + drv_sz + shift;
        if (pkt_len == 0 || off + hdr_off + pkt_len > got) return false;
        *out_frm = buf + off + hdr_off;
        *out_len = pkt_len;
        uint32_t step = (hdr_off + pkt_len + 7U) & ~7U;
        *off_io = (step > 0) ? (off + step) : got;
        return true;
    }
    return false;
}

static void zt_passive_rx_scan(void) {
    if (!g_rtw.ep_in) return;
    wifi_ensure_probe_mac();

    uint32_t fw_init_arg[9];
    fw_init_arg[0] = 0x00000008U; /* WIFI_STATION_STATE */
    for (int i = 0; i < 6; i++) fw_init_arg[1 + i] = g_usb_wifi.mac[i];
    fw_init_arg[7] = 0U;
    fw_init_arg[8] = 0U;
    (void)zt_mcu_cmd(ZT_CMD_HAL_FW_INIT, fw_init_arg, 9U, NULL, 0U);

    uint32_t reg24 = 0U, one = 1U;
    (void)zt_mcu_cmd(ZT_CMD_HAL_ARS_INIT, &reg24, 1U, NULL, 0U);
    (void)zt_mcu_cmd(ZT_CMD_ARS_SWITCH, &one, 1U, NULL, 0U);

    /* Enable site monitor RX mode */
    uint32_t site_on[7] = { 1U, 0U, 0U, 0x00000808U, 0U, 0x0000FFFFU, 0U };
    (void)zt_mcu_cmd(ZT_CMD_MLME_SITE, site_on, 7U, NULL, 0U);

    g_usb_wifi.rx_pkts    = 0;
    g_usb_wifi.rx_beacons = 0;
    g_usb_wifi.ap_count   = 0;

    uint8_t preq[96];
    size_t plen = wifi_build_probe_req(g_usb_wifi.mac, "", preq, sizeof(preq));

    /* Sweep all 13 2.4GHz channels with active Probe Request + Beacon listen */
    for (uint32_t ch = 1U; ch <= 13U; ch++) {
        uint32_t chbw[7] = { 0U, ch, 0U, 0U, 1U, 1U, 1U };
        (void)zt_mcu_cmd(ZT_CMD_CHNLBW_MODE, chbw, 7U, NULL, 0U);
        if (plen > 0) (void)zt_send_80211_frame(preq, (uint16_t)plen);

        uint32_t t0 = timer_get_ms();
        while ((timer_get_ms() - t0) < 110U) {
            uint32_t got = 0;
            if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                               sizeof(g_rtw_rx_buf), &g_rtw.rx_dt, 30, &got)) {
                continue;
            }
            uint32_t off = 0;
            const uint8_t *frm = NULL;
            uint32_t pkt_len = 0;
            while (wifi_rx_extract_80211(g_rtw_rx_buf, got, &off, &frm, &pkt_len)) {
                g_usb_wifi.rx_pkts++;
                if (pkt_len >= 36U && (frm[0] == 0x80U || frm[0] == 0x50U)) {
                    g_usb_wifi.rx_beacons++;
                    wifi_ap_info_t ap;
                    if (wifi_parse_beacon_body(frm + 16, -62, frm + 24, pkt_len - 24U, &ap)) {
                        if (ap.channel == 0) ap.channel = (uint8_t)ch;
                        rtw_add_ap(&ap);
                    }
                }
            }
        }
    }

    uint32_t site_off[7] = { 0U, 0U, 0U, 0x00000008U, 0U, 0x0000FFFFU, 0U };
    (void)zt_mcu_cmd(ZT_CMD_MLME_SITE, site_off, 7U, NULL, 0U);
}

static bool wifi_radio_link_up(void) {
    return g_rtw.attached && g_usb_wifi.present && g_usb_wifi.connected;
}

static void wifi_radio_get_mac(uint8_t out[6]) {
    wifi_ensure_probe_mac();
    memcpy(out, g_usb_wifi.mac, 6);
}

static bool wifi_radio_send_eth(const uint8_t *frame, uint16_t len) {
    if (!wifi_radio_link_up() || !frame || len < 14U || len > 1518U) return false;
    uint8_t frm[1800];
    size_t flen = wifi_eth_to_80211(g_usb_wifi.mac, g_usb_wifi.conn_bssid, frame, len,
                                    g_wifi_has_tk ? g_wifi_ptk.tk : NULL,
                                    g_wifi_tx_pn, g_wifi_tx_seq, frm, sizeof(frm));
    if (flen == 0) return false;
    g_wifi_tx_pn++;
    g_wifi_tx_seq = (uint16_t)((g_wifi_tx_seq + 1U) & 0x0FFFU);
    if (!wifi_tx_80211(frm, (uint16_t)flen, false)) return false;
    g_tx_pkts++;
    g_tx_bytes += len;
    return true;
}

static void wifi_radio_poll(void) {
    if (!wifi_radio_link_up() || !g_rtw.ep_in) return;
    uint32_t got = 0;
    if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                       sizeof(g_rtw_rx_buf), &g_rtw.rx_dt, 2, &got)) {
        return;
    }
    uint32_t off = 0;
    const uint8_t *frm = NULL;
    uint32_t flen = 0;
    while (wifi_rx_extract_80211(g_rtw_rx_buf, got, &off, &frm, &flen)) {
        g_usb_wifi.rx_pkts++;
        if ((frm[0] & 0x0CU) != 0x08U) continue;
        uint8_t eth[1600];
        size_t elen = wifi_80211_to_eth(frm, flen, g_wifi_has_tk ? g_wifi_ptk.tk : NULL, eth, sizeof(eth));
        if (elen >= 14U && elen <= 1518U) {
            g_rx_pkts++;
            g_rx_bytes += (uint32_t)elen;
            net_wifi_rx_eth(eth, (uint16_t)elen);
        }
    }
}

static void wifi_radio_stop(void) {
    g_usb_wifi.connected = false;
    g_wifi_has_tk = false;
}

static const wifi_radio_ops_t g_usb_wifi_ops = {
    .name     = "USB Wi-Fi 802.11",
    .link_up  = wifi_radio_link_up,
    .get_mac  = wifi_radio_get_mac,
    .send_eth = wifi_radio_send_eth,
    .poll     = wifi_radio_poll,
    .stop     = wifi_radio_stop,
};

bool usb_wifi_connect(int ap_idx, const char *passphrase) {
    if (!g_rtw.attached || !g_usb_wifi.present || !rtw_set_ehci_ctx()) {
        k_strcpy(g_usb_wifi.status_msg, "Adaptador Wi-Fi USB nao esta pronto.");
        return false;
    }
    if (g_usb_wifi.chip_type == USB_WIFI_CHIP_OTHER) {
        k_strcpy(g_usb_wifi.status_msg, "Este dongle precisa de driver/firmware especifico.");
        return false;
    }
    if (!g_usb_wifi.fw_ready) {
        if (!usb_wifi_bringup_and_scan()) return false;
    }
    if (ap_idx < 0 || ap_idx >= g_usb_wifi.ap_count) {
        k_strcpy(g_usb_wifi.status_msg, "Selecione uma rede Wi-Fi escaneada.");
        return false;
    }

    const wifi_ap_info_t *ap = &g_usb_wifi.aps[ap_idx];
    uint8_t pmk[32];
    if (ap->has_rsn_wpa2) {
        if (!passphrase || !passphrase[0]) {
            k_strcpy(g_usb_wifi.status_msg, "Digite a senha WPA2 antes de conectar.");
            return false;
        }
        wpa2_derive_pmk(passphrase, ap->ssid, pmk);
    }

    wifi_ensure_probe_mac();
    g_wifi_has_tk = false;
    g_usb_wifi.connected = false;
    g_usb_wifi.stage = 7;
    g_usb_wifi.err_code = 0;

    if (g_rtw.chip_type == USB_WIFI_CHIP_ZT9101 && ap->channel >= 1U && ap->channel <= 14U) {
        uint32_t chbw[7] = { 0U, ap->channel, 0U, 0U, 1U, 1U, 1U };
        (void)zt_mcu_cmd(ZT_CMD_CHNLBW_MODE, chbw, 7U, NULL, 0U);
    }

    /* 1. IEEE 802.11 Open-System Authentication */
    uint8_t mgmt[192];
    size_t mlen = wifi_build_auth_req(g_usb_wifi.mac, ap->bssid, g_wifi_tx_seq++, mgmt, sizeof(mgmt));
    if (mlen == 0 || !wifi_tx_80211(mgmt, (uint16_t)mlen, true)) {
        g_usb_wifi.err_code = -30;
        k_strcpy(g_usb_wifi.status_msg, "Falha ao transmitir Auth 802.11.");
        return false;
    }

    bool auth_ok = false;
    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 600U && !auth_ok) {
        uint32_t got = 0;
        if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                           sizeof(g_rtw_rx_buf), &g_rtw.rx_dt, 30, &got)) continue;
        uint32_t off = 0, flen = 0;
        const uint8_t *frm = NULL;
        while (wifi_rx_extract_80211(g_rtw_rx_buf, got, &off, &frm, &flen)) {
            if (flen >= 30U && (frm[0] & 0xFCU) == 0xB0U && memcmp(frm + 16, ap->bssid, 6) == 0) {
                uint16_t st = (uint16_t)frm[28] | ((uint16_t)frm[29] << 8);
                if (st == 0U) auth_ok = true;
            }
        }
    }
    if (!auth_ok) {
        g_usb_wifi.err_code = -31;
        k_strcpy(g_usb_wifi.status_msg, "Roteador nao respondeu Auth 802.11 (sem TX RF).");
        return false;
    }

    /* 2. IEEE 802.11 Association Request */
    mlen = wifi_build_assoc_req(g_usb_wifi.mac, ap->bssid, ap->ssid, ap->has_rsn_wpa2,
                                g_wifi_tx_seq++, mgmt, sizeof(mgmt));
    if (mlen == 0 || !wifi_tx_80211(mgmt, (uint16_t)mlen, true)) {
        g_usb_wifi.err_code = -32;
        k_strcpy(g_usb_wifi.status_msg, "Falha ao transmitir AssocReq 802.11.");
        return false;
    }

    bool assoc_ok = false;
    t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 600U && !assoc_ok) {
        uint32_t got = 0;
        if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                           sizeof(g_rtw_rx_buf), &g_rtw.rx_dt, 30, &got)) continue;
        uint32_t off = 0, flen = 0;
        const uint8_t *frm = NULL;
        while (wifi_rx_extract_80211(g_rtw_rx_buf, got, &off, &frm, &flen)) {
            if (flen >= 28U && ((frm[0] & 0xFCU) == 0x10U || (frm[0] & 0xFCU) == 0x30U) &&
                memcmp(frm + 16, ap->bssid, 6) == 0) {
                uint16_t st = (uint16_t)frm[26] | ((uint16_t)frm[27] << 8);
                if (st == 0U) assoc_ok = true;
            }
        }
    }
    if (!assoc_ok) {
        g_usb_wifi.err_code = -33;
        k_strcpy(g_usb_wifi.status_msg, "Associacao 802.11 rejeitada ou sem resposta.");
        return false;
    }

    /* 3. WPA2-PSK 4-Way Handshake if RSN */
    if (ap->has_rsn_wpa2) {
        bool m1_ok = false, m3_ok = false;
        uint8_t anonce[32], snonce[32];
        uint64_t replay = 0;
        uint32_t seed = timer_get_ms() ^ (timer_get_ticks() << 8) ^ 0xA3742026U;
        for (int i = 0; i < 32; i++) {
            seed = seed * 1664525U + 1013904223U;
            snonce[i] = (uint8_t)(seed >> 24);
        }

        t0 = timer_get_ms();
        while ((timer_get_ms() - t0) < 1500U && !m1_ok) {
            uint32_t got = 0;
            if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                               sizeof(g_rtw_rx_buf), &g_rtw.rx_dt, 30, &got)) continue;
            uint32_t off = 0, flen = 0;
            const uint8_t *frm = NULL;
            while (wifi_rx_extract_80211(g_rtw_rx_buf, got, &off, &frm, &flen)) {
                uint8_t eth[1600];
                size_t elen = wifi_80211_to_eth(frm, flen, NULL, eth, sizeof(eth));
                if (elen >= 14U + 99U && eth[12] == 0x88U && eth[13] == 0x8EU) {
                    const uint8_t *eap = eth + 14;
                    replay = 0;
                    for (int i = 0; i < 8; i++) replay = (replay << 8) | eap[9 + i];
                    memcpy(anonce, eap + 17, 32);
                    m1_ok = true;
                    break;
                }
            }
        }
        if (!m1_ok) {
            g_usb_wifi.err_code = -34;
            k_strcpy(g_usb_wifi.status_msg, "Sem EAPOL-Key M1 WPA2 do roteador.");
            return false;
        }

        wpa2_derive_ptk(pmk, ap->bssid, g_usb_wifi.mac, anonce, snonce, &g_wifi_ptk);
        static const uint8_t std_rsn[22] = {
            0x30, 0x14, 0x01, 0x00, 0x00, 0x0F, 0xAC, 0x04,
            0x01, 0x00, 0x00, 0x0F, 0xAC, 0x04,
            0x01, 0x00, 0x00, 0x0F, 0xAC, 0x02, 0x00, 0x00
        };
        uint8_t eth_tx[256], wfrm[384];
        memcpy(eth_tx, ap->bssid, 6);
        memcpy(eth_tx + 6, g_usb_wifi.mac, 6);
        eth_tx[12] = 0x88U; eth_tx[13] = 0x8EU;
        size_t e2len = wpa2_build_eapol_m2(&g_wifi_ptk, replay, snonce, std_rsn, 22, eth_tx + 14, 240);
        size_t wlen = (e2len > 0) ? wifi_eth_to_80211(g_usb_wifi.mac, ap->bssid, eth_tx, 14U + e2len,
                                                      NULL, 0, g_wifi_tx_seq++, wfrm, sizeof(wfrm)) : 0;
        if (wlen == 0 || !wifi_tx_80211(wfrm, (uint16_t)wlen, false)) {
            g_usb_wifi.err_code = -35;
            k_strcpy(g_usb_wifi.status_msg, "Falha ao enviar EAPOL-Key M2.");
            return false;
        }

        t0 = timer_get_ms();
        while ((timer_get_ms() - t0) < 1500U && !m3_ok) {
            uint32_t got = 0;
            if (!rtw_bulk_xfer(g_rtw.ep_in, g_rtw.ep_in_mps, true, g_rtw_rx_buf,
                               sizeof(g_rtw_rx_buf), &g_rtw.rx_dt, 30, &got)) continue;
            uint32_t off = 0, flen = 0;
            const uint8_t *frm = NULL;
            while (wifi_rx_extract_80211(g_rtw_rx_buf, got, &off, &frm, &flen)) {
                uint8_t eth[1600];
                size_t elen = wifi_80211_to_eth(frm, flen, NULL, eth, sizeof(eth));
                if (elen >= 14U + 99U && eth[12] == 0x88U && eth[13] == 0x8EU) {
                    const uint8_t *eap = eth + 14;
                    if (eap[6] & 0x01U) { /* Key Info MIC bit set = M3 */
                        replay = 0;
                        for (int i = 0; i < 8; i++) replay = (replay << 8) | eap[9 + i];
                        m3_ok = true;
                        break;
                    }
                }
            }
        }
        if (!m3_ok) {
            g_usb_wifi.err_code = -36;
            k_strcpy(g_usb_wifi.status_msg, "Senha WPA2 incorreta ou timeout no M3.");
            return false;
        }

        size_t e4len = wpa2_build_eapol_m4(&g_wifi_ptk, replay, eth_tx + 14, 240);
        wlen = (e4len > 0) ? wifi_eth_to_80211(g_usb_wifi.mac, ap->bssid, eth_tx, 14U + e4len,
                                               NULL, 0, g_wifi_tx_seq++, wfrm, sizeof(wfrm)) : 0;
        if (wlen > 0) (void)wifi_tx_80211(wfrm, (uint16_t)wlen, false);
        g_wifi_has_tk = true;
    }

    memcpy(g_usb_wifi.conn_bssid, ap->bssid, 6);
    k_strncpy(g_usb_wifi.conn_ssid, ap->ssid, 32);
    g_usb_wifi.conn_ssid[32] = '\0';
    g_usb_wifi.conn_ch   = ap->channel;
    g_usb_wifi.connected = true;
    g_wifi_tx_pn = 1U;

    net_register_wifi_radio(&g_usb_wifi_ops);
    if (net_dhcp_discover(false)) {
        k_strcpy(g_usb_wifi.status_msg, "Wi-Fi conectado com IP DHCP pronto!");
    } else {
        k_strcpy(g_usb_wifi.status_msg, "Associado no Wi-Fi, aguardando DHCP.");
    }
    return true;
}

bool usb_wifi_bringup_and_scan(void) {
    if (!g_rtw.attached || !rtw_set_ehci_ctx()) {
        k_strcpy(g_usb_wifi.status_msg, "Adaptador Wi-Fi USB nao esta anexado.");
        return false;
    }
    if (g_usb_wifi.chip_type == USB_WIFI_CHIP_OTHER) {
        k_strcpy(g_usb_wifi.status_msg, "Dongle Wi-Fi visto; falta firmware nativo deste chip.");
        return false;
    }

    if (g_rtw.chip_type == USB_WIFI_CHIP_ZT9101) {
        g_usb_wifi.err_code = 0;
        g_usb_wifi.chip_cfg = zt_r32(0x00ACU);
        g_usb_wifi.sys_func = zt_r16(0x0094U);

        if (!g_usb_wifi.fw_ready) {
            if (!zt_power_on()) {
                g_usb_wifi.stage    = 3;
                g_usb_wifi.err_code = -3;
                k_strcpy(g_usb_wifi.status_msg, "Falha no power-on ZT9101 (reg 0x00AC).");
                return false;
            }
            g_usb_wifi.stage = 3;

            int32_t fw_rc = zt_download_fw();
            g_usb_wifi.stage = 4;
            if (fw_rc < 0) {
                g_usb_wifi.err_code = fw_rc;
                if (fw_rc == -10 || fw_rc == -11) {
                    k_strcpy(g_usb_wifi.status_msg, "Arquivo /FW/ZT9101.BIN ausente ou FAT32 off.");
                } else if (fw_rc == -18) {
                    k_strcpy(g_usb_wifi.status_msg, "ZT9101 FW enviado, aguardando mailbox 0x55.");
                } else {
                    k_strcpy(g_usb_wifi.status_msg, "Erro ao enviar firmware /FW/ZT9101.BIN.");
                }
                return false;
            }
        }

        if (!g_usb_wifi.mac_valid) {
            if (zt_read_efuse_mac(g_usb_wifi.mac)) {
                g_usb_wifi.mac_valid = true;
            }
            g_usb_wifi.stage = 5;
        }

        zt_passive_rx_scan();
        g_usb_wifi.stage = 6;
        if (g_usb_wifi.ap_count > 0) {
            k_strcpy(g_usb_wifi.status_msg, "Redes 802.11 recebidas! Escolha e conecte.");
        } else {
            k_strcpy(g_usb_wifi.status_msg, "ZT9101 ativo (CH 1-13 Probe TX); 0 beacons.");
        }
        return g_usb_wifi.fw_ready;
    }

    g_usb_wifi.err_code = 0;
    g_usb_wifi.chip_cfg = rtw_r32(0x00F0U);
    g_usb_wifi.sys_func = rtw_r16(0x0002U);

    if (!g_usb_wifi.fw_ready) {
        if (!rtw_power_on()) {
            g_usb_wifi.stage = 3;
            g_usb_wifi.err_code = -3;
            k_strcpy(g_usb_wifi.status_msg, "Falha no power-on 8821CU (poll 0x0006/0x0005).");
            return false;
        }
        g_usb_wifi.stage = 3;

        int32_t fw_rc = rtw_download_fw();
        g_usb_wifi.stage = 4;
        if (fw_rc < 0) {
            g_usb_wifi.err_code = fw_rc;
            if (fw_rc == -10 || fw_rc == -11) {
                k_strcpy(g_usb_wifi.status_msg, "Arquivo /FW/RTW8821C.BIN ausente ou FAT32 off.");
            } else if (fw_rc == -18) {
                k_strcpy(g_usb_wifi.status_msg, "FW enviado, aguardando FW_READY (ver MCUFW).");
            } else {
                k_strcpy(g_usb_wifi.status_msg, "Erro ao enviar firmware RTW8821C.BIN.");
            }
            return false;
        }
    }

    if (!g_usb_wifi.mac_valid) {
        if (rtw_read_efuse_mac(g_usb_wifi.mac)) {
            g_usb_wifi.mac_valid = true;
        }
        g_usb_wifi.stage = 5;
    }

    rtw_passive_rx_scan();
    g_usb_wifi.stage = 6;
    if (g_usb_wifi.ap_count > 0) {
        k_strcpy(g_usb_wifi.status_msg, "Redes 802.11 recebidas pelo 8811CU!");
    } else {
        k_strcpy(g_usb_wifi.status_msg, "FW ativo; 0 beacons (calib. RF/PHY pendente).");
    }
    return g_usb_wifi.fw_ready;
}

static bool probe_usb_device(int cidx, int root_port, uint8_t hub_addr, uint8_t hub_port,
                             uint8_t speed, uint8_t depth, bool verbose);

static void enumerate_usb_hub(int cidx, int root_port, uint8_t hub_addr, uint8_t cfg_val,
                              uint8_t ep0_mps, uint8_t depth, bool verbose) {
    if (depth >= 2U) return;
    if (ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0x00, 0x09, cfg_val, 0, NULL, 0) < 0) return;
    timer_sleep_ms(20);

    uint8_t hdesc[9];
    memset(hdesc, 0, sizeof(hdesc));
    if (ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0xA0, 0x06, 0x2900, 0, hdesc, 9) < 7) return;
    uint8_t nports = hdesc[2];
    if (nports == 0) return;
    if (nports > MAX_HUB_PORTS) nports = MAX_HUB_PORTS;
    uint32_t pwr_ms = (uint32_t)hdesc[5] * 2U;
    if (pwr_ms < 80U) pwr_ms = 80U;

    /* Power on all downstream hub ports */
    for (uint8_t hp = 1; hp <= nports; hp++) {
        ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0x23, 0x03, 8U, hp, NULL, 0);
    }
    timer_sleep_ms(pwr_ms);

    /* Record hub for hot-plug polling */
    int hslot = -1;
    for (int i = 0; i < MAX_USB_HUBS; i++) {
        if (g_hubs[i].active && g_hubs[i].cidx == (uint8_t)cidx && g_hubs[i].addr == hub_addr) {
            hslot = i; break;
        }
        if (!g_hubs[i].active && hslot < 0) hslot = i;
    }
    if (hslot >= 0) {
        memset(&g_hubs[hslot], 0, sizeof(g_hubs[hslot]));
        g_hubs[hslot].active    = true;
        g_hubs[hslot].cidx      = (uint8_t)cidx;
        g_hubs[hslot].root_port = (uint8_t)root_port;
        g_hubs[hslot].addr      = hub_addr;
        g_hubs[hslot].nports    = nports;
        g_hubs[hslot].depth     = depth;
    }

    for (uint8_t hp = 1; hp <= nports; hp++) {
        g_ehci_op     = g_ehcis[cidx].op;
        g_active_head = &g_ctrl_heads[cidx];
        uint8_t pst[4];
        memset(pst, 0, sizeof(pst));
        if (ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0xA3, 0x00, 0, hp, pst, 4) < 4) continue;
        uint16_t status = (uint16_t)(pst[0] | ((uint16_t)pst[1] << 8));
        if ((status & 0x0001U) == 0U) continue; /* Empty */

        /* Reset downstream port */
        ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0x23, 0x03, 4U, hp, NULL, 0);
        timer_sleep_ms(60);
        for (int w = 0; w < 20; w++) {
            memset(pst, 0, sizeof(pst));
            if (ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0xA3, 0x00, 0, hp, pst, 4) < 4) break;
            status = (uint16_t)(pst[0] | ((uint16_t)pst[1] << 8));
            if ((status & 0x0010U) == 0U) break;
            timer_sleep_ms(5);
        }
        /* Clear C_PORT_RESET (20) & C_PORT_CONNECTION (16) */
        ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0x23, 0x01, 20U, hp, NULL, 0);
        ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0x23, 0x01, 16U, hp, NULL, 0);
        timer_sleep_ms(25);

        memset(pst, 0, sizeof(pst));
        if (ehci_ctrl_xfer_ex(hub_addr, ep0_mps, 2U, 0U, 0U, 0xA3, 0x00, 0, hp, pst, 4) < 4) continue;
        status = (uint16_t)(pst[0] | ((uint16_t)pst[1] << 8));
        if ((status & 0x0001U) == 0U) continue;

        uint8_t dspeed = (status & 0x0200U) ? 1U : ((status & 0x0400U) ? 2U : 0U);
        if (hslot >= 0) g_hubs[hslot].port_state[hp] = PORT_ST_OTHER;
        probe_usb_device(cidx, root_port, hub_addr, hp, dspeed, (uint8_t)(depth + 1U), verbose);
    }
}

typedef struct {
    uint8_t if_num;
    uint8_t sub;
    uint8_t proto;
    uint8_t ep_in;
    uint8_t ep_mps;
    bool    is_kbd;
} hid_if_info_t;

static bool setup_hid_interfaces(int cidx, int root_port, uint8_t addr, uint16_t ep0_mps,
                                 uint8_t speed, uint8_t hub_addr, uint8_t hub_port,
                                 const uint8_t *cfg, int got, uint8_t cfg_val,
                                 uint16_t vid, uint16_t pid, bool verbose) {
    hid_if_info_t found[MAX_HID_DEVS];
    int n_found = 0;

    uint8_t cur_if = 0, cur_cls = 0, cur_sub = 0, cur_pro = 0;
    bool have_if = false;
    bool cur_added = false;
    int pos = 0;
    while (pos + 2 <= got) {
        uint8_t dlen  = cfg[pos];
        uint8_t dtype = cfg[pos + 1];
        if (dlen < 2 || pos + dlen > got) break;
        if (dtype == 0x04 && dlen >= 9) {
            cur_if  = cfg[pos + 2];
            cur_cls = cfg[pos + 5];
            cur_sub = cfg[pos + 6];
            cur_pro = cfg[pos + 7];
            have_if = (cur_cls == 0x03U);
            cur_added = false;
        } else if (dtype == 0x05 && dlen >= 7 && have_if && !cur_added) {
            uint8_t ep_addr = cfg[pos + 2];
            uint8_t attrs   = cfg[pos + 3] & 0x03U;
            uint16_t mps    = (uint16_t)(cfg[pos + 4] | ((uint16_t)(cfg[pos + 5] & 0x07U) << 8));
            if (attrs == 0x03U && (ep_addr & 0x80U) && n_found < MAX_HID_DEVS) {
                if (mps == 0 || mps > 64) mps = 8;
                bool is_kbd   = (cur_sub == 0x01U && cur_pro == 0x01U);
                bool is_mouse = (cur_pro == 0x02U || cur_pro == 0x00U);
                if (is_kbd || is_mouse) {
                    found[n_found].if_num = cur_if;
                    found[n_found].sub    = cur_sub;
                    found[n_found].proto  = cur_pro;
                    found[n_found].ep_in  = ep_addr & 0x0FU;
                    found[n_found].ep_mps = (uint8_t)mps;
                    found[n_found].is_kbd = is_kbd;
                    n_found++;
                    cur_added = true;
                }
            }
        }
        pos += dlen;
    }

    if (n_found == 0) return false;
    if (ehci_ctrl_xfer_ex(addr, ep0_mps, speed, hub_addr, hub_port, 0x00, 0x09, cfg_val, 0, NULL, 0) < 0) {
        return false;
    }
    timer_sleep_ms(12);

    bool any_mouse = false, any_kbd = false;
    for (int i = 0; i < n_found; i++) {
        hid_if_info_t *fi = &found[i];
        bool ok_bind = false;
        hid_dev_t tmp;
        memset(&tmp, 0, sizeof(tmp));

        /* Silence idle reports (ignore STALL) */
        ehci_ctrl_xfer_ex(addr, ep0_mps, speed, hub_addr, hub_port, 0x21, 0x0A, 0, fi->if_num, NULL, 0);

        if (fi->is_kbd) {
            if (ehci_ctrl_xfer_ex(addr, ep0_mps, speed, hub_addr, hub_port, 0x21, 0x0B, 0, fi->if_num, NULL, 0) >= 0) {
                tmp.is_kbd   = true;
                tmp.use_boot = true;
                ok_bind      = true;
            }
        } else {
            bool boot_ok = false;
            if (fi->sub == 0x01U && fi->proto == 0x02U) {
                boot_ok = (ehci_ctrl_xfer_ex(addr, ep0_mps, speed, hub_addr, hub_port, 0x21, 0x0B, 0, fi->if_num, NULL, 0) >= 0);
            }
            if (boot_ok) {
                tmp.use_boot = true;
                ok_bind = true;
            } else {
                uint8_t rdesc[512];
                memset(rdesc, 0, sizeof(rdesc));
                int rn = ehci_ctrl_xfer_ex(addr, ep0_mps, speed, hub_addr, hub_port,
                                           0x81, 0x06, 0x2200, fi->if_num, rdesc, sizeof(rdesc));
                if (rn > 10 && hid_parse_mouse_rdesc(rdesc, rn, &tmp)) {
                    tmp.use_boot = false;
                    ok_bind = true;
                } else if (fi->proto == 0x02U) {
                    /* Safe fallback for boot-like mice that ignore SET_PROTOCOL */
                    tmp.use_boot = true;
                    ok_bind = true;
                }
            }
        }

        if (!ok_bind) continue;
        int slot = hid_alloc_slot(cidx, addr, fi->ep_in);
        if (slot < 0) continue;

        hid_dev_t *h = &g_hid_devs[slot];
        memset(h, 0, sizeof(*h));
        h->active    = true;
        h->is_kbd    = tmp.is_kbd;
        h->use_boot  = tmp.use_boot;
        h->cidx      = (uint8_t)cidx;
        h->addr      = addr;
        h->speed     = speed;
        h->hub_addr  = hub_addr;
        h->hub_port  = hub_port;
        h->ep_in     = fi->ep_in;
        h->ep_mps    = fi->ep_mps;
        h->report_id = tmp.report_id;
        h->btn_off   = tmp.btn_off;
        h->x_off     = tmp.x_off;
        h->x_bits    = tmp.x_bits;
        h->y_off     = tmp.y_off;
        h->y_bits    = tmp.y_bits;
        h->w_off     = tmp.w_off;
        h->w_bits    = tmp.w_bits;
        h->qh        = &g_hid_qhs[slot];
        h->qtd       = &g_hid_qtds[slot];
        h->buf       = g_hid_bufs[slot];

        hid_register_periodic(h);
        if (h->is_kbd) any_kbd = true;
        else any_mouse = true;
    }

    if (any_mouse || any_kbd) {
        const char *label = (any_mouse && any_kbd) ? "Combo Mouse+Teclado USB (HID)"
                          : any_mouse              ? "Mouse USB Sem Fio (HID)"
                                                   : "Teclado USB (HID)";
        record_scan_dev(cidx, hub_addr ? hub_port : root_port, vid, pid, USB_NET_NONE, label);
        if (verbose) {
            vga_puts_color("[USB] HID ativo: ", VGA_LIGHT_GREEN);
            vga_puts(label);
            vga_puts(" ("); vga_print_hex(vid, 4); vga_putc(':'); vga_print_hex(pid, 4); vga_puts(")\n");
        }
        return true;
    }
    return false;
}

/* -------------------------------------------------------------------------- */
/* USB 2.0 Mass Storage Class (Bulk-Only Transport / SCSI) Driver             */
/* Supports pendrives on real EHCI hardware (root ports & Intel RMH hubs)     */
/* -------------------------------------------------------------------------- */
static bool msc_bulk_xfer(msc_state_t *m, uint8_t ep, uint16_t mps, bool dir_in,
                          uint8_t *buf, uint32_t len, uint8_t *dt_io,
                          uint32_t timeout_ms, uint32_t *out_actual, bool *out_stall) {
    if (out_actual) *out_actual = 0;
    if (out_stall)  *out_stall  = false;
    if (!m || !m->active || m->cidx >= g_ehci_count || !g_ehcis[m->cidx].active) return false;
    if (ep == 0 || len > sizeof(g_msc_buf)) return false;
    if (mps == 0) mps = 512;

    volatile uint8_t *op = g_ehcis[m->cidx].op;
    ehci_qh_t *head      = &g_ctrl_heads[m->cidx];
    g_ehci_op     = op;
    g_active_head = head;

    if (!dir_in && len > 0 && buf) {
        memcpy(g_msc_buf, buf, len);
    }

    uint32_t dt_bit = (*dt_io & 1U) ? QTD_TOK_DT : 0U;
    memset(&g_msc_qtd, 0, sizeof(g_msc_qtd));
    g_msc_qtd.next_qtd     = 1U;
    g_msc_qtd.alt_next_qtd = 1U;
    g_msc_qtd.token        = dt_bit | QTD_TOK_LEN(len) | QTD_TOK_CERR(3) |
                             (dir_in ? QTD_TOK_PID_IN : QTD_TOK_PID_OUT) | QTD_TOK_ACTIVE;
    qtd_set_buf(&g_msc_qtd, g_msc_buf, len);

    memset(&g_msc_qh, 0, sizeof(g_msc_qh));
    g_msc_qh.horiz_next   = (uint32_t)(uintptr_t)head | 0x02U;
    g_msc_qh.ep_chars     = (uint32_t)m->addr | ((uint32_t)(ep & 0x0FU) << 8) |
                            ((uint32_t)(m->speed & 3U) << 12) | (1U << 14) |
                            ((uint32_t)mps << 16);
    g_msc_qh.ep_caps      = (1U << 30);
    if (m->speed != 2U && m->hub_addr != 0U) {
        g_msc_qh.ep_caps |= ((uint32_t)(m->hub_port & 0x7FU) << 23) |
                            ((uint32_t)(m->hub_addr & 0x7FU) << 16);
    }
    g_msc_qh.next_qtd     = (uint32_t)(uintptr_t)&g_msc_qtd;
    g_msc_qh.alt_next_qtd = 1U;

    bool was_rx = (g_rx_armed && g_active_cidx >= 0 &&
                   g_ehcis[g_active_cidx].op == op &&
                   head == &g_ctrl_heads[g_active_cidx]);
    if (was_rx) {
        head->horiz_next = (uint32_t)(uintptr_t)head | 0x02U;
        cpu_barrier();
        ehci_doorbell_sync(op);
    }

    cpu_barrier();
    head->horiz_next = (uint32_t)(uintptr_t)&g_msc_qh | 0x02U;
    cpu_barrier();

    uint32_t t0 = timer_get_ms();
    uint32_t tok = QTD_TOK_ACTIVE;
    while ((timer_get_ms() - t0) < timeout_ms) {
        tok = g_msc_qtd.token;
        if ((tok & QTD_TOK_ACTIVE) == 0U) break;
        cpu_pause();
    }

    ehci_unlink_to_head(op, head);
    if (was_rx) {
        head->horiz_next = (uint32_t)(uintptr_t)&g_rx_qh | 0x02U;
        cpu_barrier();
    }

    if (tok & QTD_TOK_ACTIVE) return false;
    if (tok & QTD_TOK_HALTED) {
        /* Babble/XactErr/DataBufferErr bits are 0x3C; pure STALL has only HALTED */
        if (out_stall && (tok & 0x3CU) == 0U) *out_stall = true;
        return false;
    }
    if (tok & QTD_TOK_ERR_MASK) return false;

    *dt_io = (uint8_t)((tok & QTD_TOK_DT) ? 1U : 0U);
    uint32_t rem = (tok >> 16) & 0x7FFFU;
    uint32_t actual = (len >= rem) ? (len - rem) : 0U;
    if (dir_in && buf && actual > 0) memcpy(buf, g_msc_buf, actual);
    if (out_actual) *out_actual = actual;
    return true;
}

static void msc_clear_halt(msc_state_t *m, uint8_t ep_addr) {
    g_ehci_op     = g_ehcis[m->cidx].op;
    g_active_head = &g_ctrl_heads[m->cidx];
    ehci_ctrl_xfer_ex(m->addr, m->ep0_mps, m->speed, m->hub_addr, m->hub_port,
                      0x02U, 0x01U, 0U, ep_addr, NULL, 0U);
    if (ep_addr & 0x80U) m->dt_in = 0;
    else                 m->dt_out = 0;
}

static void msc_bot_reset(msc_state_t *m) {
    g_ehci_op     = g_ehcis[m->cidx].op;
    g_active_head = &g_ctrl_heads[m->cidx];
    ehci_ctrl_xfer_ex(m->addr, m->ep0_mps, m->speed, m->hub_addr, m->hub_port,
                      0x21U, 0xFFU, 0U, m->if_num, NULL, 0U);
    timer_sleep_ms(10);
    msc_clear_halt(m, (uint8_t)(0x80U | m->ep_in));
    msc_clear_halt(m, m->ep_out);
}

static bool msc_bot_cmd(msc_state_t *m, const uint8_t *cdb, uint8_t cdb_len,
                        bool dir_in, void *data, uint32_t data_len,
                        uint32_t timeout_ms, uint8_t *out_csw_status) {
    if (out_csw_status) *out_csw_status = 0xFF;
    if (!m || !m->active || cdb_len == 0 || cdb_len > 16) return false;
    if (data_len > sizeof(g_msc_buf)) return false;

    uint32_t tag = ++m->tag;
    uint8_t cbw[31];
    memset(cbw, 0, sizeof(cbw));
    cbw[0] = 'U'; cbw[1] = 'S'; cbw[2] = 'B'; cbw[3] = 'C';
    cbw[4] = (uint8_t)(tag & 0xFFU);
    cbw[5] = (uint8_t)((tag >> 8) & 0xFFU);
    cbw[6] = (uint8_t)((tag >> 16) & 0xFFU);
    cbw[7] = (uint8_t)((tag >> 24) & 0xFFU);
    cbw[8]  = (uint8_t)(data_len & 0xFFU);
    cbw[9]  = (uint8_t)((data_len >> 8) & 0xFFU);
    cbw[10] = (uint8_t)((data_len >> 16) & 0xFFU);
    cbw[11] = (uint8_t)((data_len >> 24) & 0xFFU);
    cbw[12] = dir_in ? 0x80U : 0x00U;
    cbw[13] = m->lun & 0x0FU;
    cbw[14] = cdb_len;
    memcpy(cbw + 15, cdb, cdb_len);

    bool stall = false;
    uint32_t actual = 0;
    if (!msc_bulk_xfer(m, m->ep_out, m->ep_out_mps, false, cbw, 31U, &m->dt_out, 1000U, &actual, &stall)) {
        if (stall) msc_bot_reset(m);
        return false;
    }

    if (data_len > 0) {
        stall = false;
        actual = 0;
        bool ok = msc_bulk_xfer(m,
                                dir_in ? m->ep_in : m->ep_out,
                                dir_in ? m->ep_in_mps : m->ep_out_mps,
                                dir_in,
                                (uint8_t *)data, data_len,
                                dir_in ? &m->dt_in : &m->dt_out,
                                timeout_ms, &actual, &stall);
        if (!ok) {
            if (stall) {
                msc_clear_halt(m, dir_in ? (uint8_t)(0x80U | m->ep_in) : m->ep_out);
            } else {
                msc_bot_reset(m);
                return false;
            }
        }
    }

    uint8_t csw[13];
    memset(csw, 0, sizeof(csw));
    stall = false;
    actual = 0;
    bool csw_ok = msc_bulk_xfer(m, m->ep_in, m->ep_in_mps, true, csw, 13U, &m->dt_in, 1000U, &actual, &stall);
    if (!csw_ok && stall) {
        msc_clear_halt(m, (uint8_t)(0x80U | m->ep_in));
        actual = 0;
        csw_ok = msc_bulk_xfer(m, m->ep_in, m->ep_in_mps, true, csw, 13U, &m->dt_in, 1000U, &actual, NULL);
    }
    if (!csw_ok || actual < 13U ||
        csw[0] != 'U' || csw[1] != 'S' || csw[2] != 'B' || csw[3] != 'S') {
        msc_bot_reset(m);
        return false;
    }
    uint32_t rtag = (uint32_t)csw[4] | ((uint32_t)csw[5] << 8) |
                    ((uint32_t)csw[6] << 16) | ((uint32_t)csw[7] << 24);
    if (rtag != tag) {
        msc_bot_reset(m);
        return false;
    }
    if (out_csw_status) *out_csw_status = csw[12];
    return csw[12] == 0U;
}

static bool msc_request_sense(msc_state_t *m) {
    uint8_t cdb[6] = { 0x03U, 0, 0, 0, 18U, 0 };
    uint8_t sense[18];
    uint8_t st = 0xFF;
    return msc_bot_cmd(m, cdb, 6, true, sense, 18U, 1000U, &st);
}

static bool msc_read_capacity(msc_state_t *m) {
    uint8_t cdb[10] = { 0x25U, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
    uint8_t cap[8];
    memset(cap, 0, sizeof(cap));
    uint8_t st = 0xFF;
    if (!msc_bot_cmd(m, cdb, 10, true, cap, 8U, 1500U, &st)) return false;
    uint32_t last_lba = ((uint32_t)cap[0] << 24) | ((uint32_t)cap[1] << 16) |
                        ((uint32_t)cap[2] << 8)  |  (uint32_t)cap[3];
    uint32_t blk_sz   = ((uint32_t)cap[4] << 24) | ((uint32_t)cap[5] << 16) |
                        ((uint32_t)cap[6] << 8)  |  (uint32_t)cap[7];
    if (blk_sz != 512U || last_lba == 0U || last_lba == 0xFFFFFFFFU) return false;
    m->sectors = last_lba + 1U;
    m->block_size = blk_sz;
    return true;
}

static bool setup_msc_interfaces(int cidx, int root_port, uint8_t addr, uint16_t ep0_mps,
                                 uint8_t speed, uint8_t hub_addr, uint8_t hub_port,
                                 const uint8_t *cfg, int cfg_len, uint8_t cfg_val,
                                 uint16_t vid, uint16_t pid, bool verbose) {
    bool is_msc = false;
    uint8_t if_num = 0, ep_in = 0, ep_out = 0;
    uint16_t in_mps = 512, out_mps = 512;
    bool cur_ok = false;
    uint8_t cur_if = 0, cur_in = 0, cur_out = 0;
    uint16_t cur_in_mps = 512, cur_out_mps = 512;

    int pos = 0;
    while (pos + 2 <= cfg_len) {
        uint8_t dl = cfg[pos], dt = cfg[pos + 1];
        if (dl < 2 || pos + dl > cfg_len) break;
        if (dt == 0x04 && dl >= 9) {
            if (cur_ok && cur_in && cur_out) {
                is_msc = true; if_num = cur_if;
                ep_in = cur_in; ep_out = cur_out;
                in_mps = cur_in_mps; out_mps = cur_out_mps;
                break;
            }
            uint8_t ic = cfg[pos + 5], isc = cfg[pos + 6], ip = cfg[pos + 7];
            cur_ok = (ic == 0x08U && (isc == 0x06U || isc == 0x05U) && ip == 0x50U);
            cur_if = cfg[pos + 2];
            cur_in = 0; cur_out = 0;
            cur_in_mps = 512; cur_out_mps = 512;
        } else if (dt == 0x05 && dl >= 7 && cur_ok) {
            uint8_t ea = cfg[pos + 2];
            uint8_t attr = cfg[pos + 3] & 0x03U;
            uint16_t mps = (uint16_t)(cfg[pos + 4] | ((uint16_t)(cfg[pos + 5] & 0x07U) << 8));
            if (!mps) mps = 512;
            if (attr == 0x02U) {
                if (ea & 0x80U) { cur_in = ea & 0x0FU; cur_in_mps = mps; }
                else            { cur_out = ea & 0x0FU; cur_out_mps = mps; }
            }
        }
        pos += dl;
    }
    if (!is_msc && cur_ok && cur_in && cur_out) {
        is_msc = true; if_num = cur_if;
        ep_in = cur_in; ep_out = cur_out;
        in_mps = cur_in_mps; out_mps = cur_out_mps;
    }
    if (!is_msc) return false;

    int slot = -1;
    for (int i = 0; i < MAX_USB_MSC_DEVS; i++) {
        if (g_msc_devs[i].active && g_msc_devs[i].cidx == (uint8_t)cidx &&
            g_msc_devs[i].root_port == (uint8_t)root_port &&
            g_msc_devs[i].hub_addr == hub_addr && g_msc_devs[i].hub_port == hub_port) {
            slot = i;
            break;
        }
        if (!g_msc_devs[i].active && slot < 0) slot = i;
    }
    if (slot < 0) return true;

    g_ehci_op     = g_ehcis[cidx].op;
    g_active_head = &g_ctrl_heads[cidx];
    if (ehci_ctrl_xfer_ex(addr, ep0_mps, speed, hub_addr, hub_port,
                          0x00U, 0x09U, cfg_val, 0U, NULL, 0U) < 0) {
        return true;
    }
    timer_sleep_ms(20);

    uint8_t max_lun = 0;
    ehci_ctrl_xfer_ex(addr, ep0_mps, speed, hub_addr, hub_port,
                      0xA1U, 0xFEU, 0U, if_num, &max_lun, 1U);

    msc_state_t *m = &g_msc_devs[slot];
    memset(m, 0, sizeof(*m));
    m->active     = true;
    m->cidx       = (uint8_t)cidx;
    m->root_port  = (uint8_t)root_port;
    m->addr       = addr;
    m->speed      = speed;
    m->hub_addr   = hub_addr;
    m->hub_port   = hub_port;
    m->ep0_mps    = ep0_mps;
    m->if_num     = if_num;
    m->lun        = 0;
    m->ep_in      = ep_in;
    m->ep_out     = ep_out;
    m->ep_in_mps  = in_mps;
    m->ep_out_mps = out_mps;
    m->tag        = 0xAE740000U + (uint32_t)(slot << 8);
    m->vid        = vid;
    m->pid        = pid;
    k_strcpy(m->model, "USB Pendrive");

    /* SCSI INQUIRY (36 bytes) */
    uint8_t inq_cdb[6] = { 0x12U, 0, 0, 0, 36U, 0 };
    uint8_t inq[36];
    memset(inq, 0, sizeof(inq));
    uint8_t st = 0xFF;
    if (msc_bot_cmd(m, inq_cdb, 6, true, inq, 36U, 1000U, &st)) {
        char tmp[32];
        int o = 0;
        for (int i = 8; i < 32 && o < 30; i++) {
            char c = (char)inq[i];
            if (c < 32 || c > 126) c = ' ';
            if (c == ' ' && (o == 0 || tmp[o - 1] == ' ')) continue;
            tmp[o++] = c;
        }
        while (o > 0 && tmp[o - 1] == ' ') o--;
        tmp[o] = '\0';
        if (o > 0) k_strncpy(m->model, tmp, sizeof(m->model));
    }

    /* Wait for media ready (up to 6 tries) */
    for (int t = 0; t < 6; t++) {
        uint8_t tur[6] = { 0x00U, 0, 0, 0, 0, 0 };
        if (msc_bot_cmd(m, tur, 6, true, NULL, 0, 1000U, &st)) break;
        msc_request_sense(m);
        timer_sleep_ms(30);
    }

    for (int t = 0; t < 3; t++) {
        if (msc_read_capacity(m)) {
            m->ready = true;
            break;
        }
        msc_request_sense(m);
        timer_sleep_ms(40);
    }

    if (!m->ready) {
        m->active = false;
        record_scan_dev(cidx, hub_addr ? hub_port : root_port, vid, pid, USB_NET_NONE, "USB Storage (sem midia)");
        return true;
    }

    record_scan_dev(cidx, hub_addr ? hub_port : root_port, vid, pid, USB_NET_NONE, m->model);
    if (verbose) {
        vga_puts_color("[USB] Pendrive: ", VGA_LIGHT_GREEN);
        vga_puts(m->model);
        vga_puts(" (");
        vga_print_dec(m->sectors / 2048U);
        vga_puts(" MB)\n");
    }
    return true;
}

static bool probe_port_device(int cidx, int port, bool verbose);

void usb_msc_init_bus(bool verbose) {
    ensure_all_ehci_running();
    uint32_t now_ms = timer_get_ms();
    for (int c = 0; c < g_ehci_count; c++) {
        if (!g_ehcis[c].active) continue;
        for (int p = 0; p < g_ehcis[c].nports; p++) {
            if (g_port_state[c][p] != PORT_ST_EMPTY) continue;
            if (!verbose && g_port_retry_ms[c][p] != 0U &&
                (int32_t)(now_ms - g_port_retry_ms[c][p]) < 0) {
                continue;
            }
            uint32_t sc = ehci_read(g_ehcis[c].op, EHCI_OP_PORTSC(p));
            if ((sc & 1U) == 0U) continue;
            if (probe_port_device(c, p, verbose)) {
                g_port_retry_ms[c][p] = 0U;
            } else {
                g_port_retry_ms[c][p] = timer_get_ms() + 15000U;
            }
        }
    }
}

int usb_msc_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_USB_MSC_DEVS; i++) {
        if (g_msc_devs[i].active && g_msc_devs[i].ready) n++;
    }
    return n;
}

bool usb_msc_get_info(int idx, uint32_t *out_sectors, char *out_model, int model_cap) {
    int seen = 0;
    for (int i = 0; i < MAX_USB_MSC_DEVS; i++) {
        if (!g_msc_devs[i].active || !g_msc_devs[i].ready) continue;
        if (seen == idx) {
            if (out_sectors) *out_sectors = g_msc_devs[i].sectors;
            if (out_model && model_cap > 0) {
                k_strncpy(out_model, g_msc_devs[i].model, (size_t)model_cap);
                out_model[model_cap - 1] = '\0';
            }
            return true;
        }
        seen++;
    }
    return false;
}

static msc_state_t *msc_find_ready(int idx) {
    int seen = 0;
    for (int i = 0; i < MAX_USB_MSC_DEVS; i++) {
        if (!g_msc_devs[i].active || !g_msc_devs[i].ready) continue;
        if (seen == idx) return &g_msc_devs[i];
        seen++;
    }
    return NULL;
}

bool usb_msc_read(int idx, uint32_t lba, uint8_t count, void *buf) {
    if (!buf || count == 0) return false;
    msc_state_t *m = msc_find_ready(idx);
    if (!m || lba >= m->sectors) return false;
    uint8_t *dst = (uint8_t *)buf;
    uint32_t left = count;
    while (left > 0) {
        uint32_t chunk = (left > 8U) ? 8U : left;
        if (lba + chunk > m->sectors) return false;
        uint8_t cdb[10];
        cdb[0] = 0x28U; /* READ(10) */
        cdb[1] = 0;
        cdb[2] = (uint8_t)((lba >> 24) & 0xFFU);
        cdb[3] = (uint8_t)((lba >> 16) & 0xFFU);
        cdb[4] = (uint8_t)((lba >> 8)  & 0xFFU);
        cdb[5] = (uint8_t)(lba & 0xFFU);
        cdb[6] = 0;
        cdb[7] = 0;
        cdb[8] = (uint8_t)chunk;
        cdb[9] = 0;
        bool ok = false;
        uint8_t st = 0xFF;
        for (int tries = 0; tries < 2; tries++) {
            if (msc_bot_cmd(m, cdb, 10, true, dst, chunk * 512U, 2500U, &st)) {
                ok = true;
                break;
            }
            msc_request_sense(m);
        }
        if (!ok) return false;
        lba  += chunk;
        dst  += chunk * 512U;
        left -= chunk;
    }
    return true;
}

bool usb_msc_write(int idx, uint32_t lba, uint8_t count, const void *buf) {
    if (!buf || count == 0) return false;
    msc_state_t *m = msc_find_ready(idx);
    if (!m || lba >= m->sectors) return false;
    const uint8_t *src = (const uint8_t *)buf;
    uint32_t left = count;
    while (left > 0) {
        uint32_t chunk = (left > 8U) ? 8U : left;
        if (lba + chunk > m->sectors) return false;
        uint8_t cdb[10];
        cdb[0] = 0x2AU; /* WRITE(10) */
        cdb[1] = 0;
        cdb[2] = (uint8_t)((lba >> 24) & 0xFFU);
        cdb[3] = (uint8_t)((lba >> 16) & 0xFFU);
        cdb[4] = (uint8_t)((lba >> 8)  & 0xFFU);
        cdb[5] = (uint8_t)(lba & 0xFFU);
        cdb[6] = 0;
        cdb[7] = 0;
        cdb[8] = (uint8_t)chunk;
        cdb[9] = 0;
        bool ok = false;
        uint8_t st = 0xFF;
        for (int tries = 0; tries < 2; tries++) {
            if (msc_bot_cmd(m, cdb, 10, false, (void *)(uintptr_t)src, chunk * 512U, 3000U, &st)) {
                ok = true;
                break;
            }
            msc_request_sense(m);
        }
        if (!ok) return false;
        lba  += chunk;
        src  += chunk * 512U;
        left -= chunk;
    }
    return true;
}

static bool probe_usb_device(int cidx, int root_port, uint8_t hub_addr, uint8_t hub_port,
                             uint8_t speed, uint8_t depth, bool verbose) {
    if (cidx < 0 || cidx >= g_ehci_count || !g_ehcis[cidx].active) return false;
    g_ehci_op     = g_ehcis[cidx].op;
    g_active_head = &g_ctrl_heads[cidx];

    /* Read first 8 bytes with safe ep0_mps=8 first to learn real bMaxPacketSize0 */
    uint8_t dev_desc[18];
    memset(dev_desc, 0, sizeof(dev_desc));
    uint16_t ep0_mps = (speed == 1U) ? 8U : 64U;
    int dgot = -1;
    for (int tries = 0; tries < 3; tries++) {
        dgot = ehci_ctrl_xfer_ex(0, 8U, speed, hub_addr, hub_port, 0x80, 0x06, 0x0100, 0, dev_desc, 8);
        if (dgot >= 8) break;
        timer_sleep_ms(15);
    }
    if (dgot < 8) return false;

    uint8_t bmax = dev_desc[7];
    if (bmax == 8U || bmax == 16U || bmax == 32U || bmax == 64U) ep0_mps = bmax;

    uint8_t new_addr = alloc_usb_addr(cidx);
    if (new_addr == 0) return false;
    if (ehci_ctrl_xfer_ex(0, ep0_mps, speed, hub_addr, hub_port, 0x00, 0x05, new_addr, 0, NULL, 0) < 0) {
        return false;
    }
    timer_sleep_ms(12);

    dgot = -1;
    for (int tries = 0; tries < 3; tries++) {
        dgot = ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port, 0x80, 0x06, 0x0100, 0, dev_desc, 18);
        if (dgot >= 18) break;
        timer_sleep_ms(15);
    }
    if (dgot < 18) return false;

    uint8_t  dev_cls  = dev_desc[4];
    uint16_t vid      = (uint16_t)(dev_desc[8]  | ((uint16_t)dev_desc[9]  << 8));
    uint16_t pid      = (uint16_t)(dev_desc[10] | ((uint16_t)dev_desc[11] << 8));
    uint8_t  num_cfgs = dev_desc[17];
    if (num_cfgs == 0) num_cfgs = 1;
    if (num_cfgs > 4) num_cfgs = 4;

    /* 1. High-Speed USB 2.0 Hub (including Intel 5-Series 8087:0020 RMH!) */
    if (dev_cls == 0x09U && speed == 2U) {
        uint8_t hdr[9];
        uint8_t cfg_val = 1U;
        if (ehci_ctrl_xfer_ex(new_addr, ep0_mps, 2U, 0U, 0U, 0x80, 0x06, 0x0200, 0, hdr, 9) >= 9) {
            if (hdr[5]) cfg_val = hdr[5];
        }
        record_scan_dev(cidx, root_port, vid, pid, USB_NET_NONE, "USB 2.0 Hub (Intel RMH/Ext)");
        enumerate_usb_hub(cidx, root_port, new_addr, cfg_val, ep0_mps, depth, verbose);
        return false;
    }

    /* 1b. Realtek ZeroCD Mode-Switch (0BDA:1A2B -> SCSI Start/Stop Unit Eject for 8811CU/8188GU) */
    if (vid == 0x0BDAU && pid == 0x1A2BU) {
        memset(&g_usb_wifi, 0, sizeof(g_usb_wifi));
        memset(&g_rtw, 0, sizeof(g_rtw));
        g_usb_wifi.present          = true;
        g_usb_wifi.needs_modeswitch = true;
        g_usb_wifi.stage            = 1;
        g_usb_wifi.vid              = vid;
        g_usb_wifi.pid              = pid;
        k_strcpy(g_usb_wifi.name, "Realtek Wi-Fi (Modo CD 1A2B)");

        /* Parse config 0 to find Bulk OUT endpoint for BOT CBW Eject */
        uint8_t hdr[9];
        uint8_t bulk_out = 0;
        uint16_t bulk_mps = 512;
        uint8_t cfg_val = 1;
        if (ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port, 0x80, 0x06, 0x0200, 0, hdr, 9) >= 9) {
            uint16_t tlen = (uint16_t)(hdr[2] | ((uint16_t)hdr[3] << 8));
            if (tlen > 256) tlen = 256;
            uint8_t cbuf[256];
            int got = ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port, 0x80, 0x06, 0x0200, 0, cbuf, tlen);
            if (got >= 9) {
                cfg_val = cbuf[5] ? cbuf[5] : 1;
                int pos = 0;
                while (pos + 2 <= got) {
                    uint8_t dl = cbuf[pos], dt = cbuf[pos + 1];
                    if (dl < 2 || pos + dl > got) break;
                    if (dt == 0x05 && dl >= 7 && (cbuf[pos + 3] & 3U) == 2U && (cbuf[pos + 2] & 0x80U) == 0U) {
                        bulk_out = cbuf[pos + 2] & 0x0FU;
                        bulk_mps = (uint16_t)(cbuf[pos + 4] | ((uint16_t)(cbuf[pos + 5] & 7U) << 8));
                        if (!bulk_mps) bulk_mps = 512;
                        break;
                    }
                    pos += dl;
                }
            }
        }
        if (bulk_out != 0) {
            ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port, 0x00, 0x09, cfg_val, 0, NULL, 0);
            timer_sleep_ms(15);
            memset(g_rtw_tx_buf, 0, 31);
            g_rtw_tx_buf[0] = 'U'; g_rtw_tx_buf[1] = 'S'; g_rtw_tx_buf[2] = 'B'; g_rtw_tx_buf[3] = 'C';
            g_rtw_tx_buf[4] = 0x52; g_rtw_tx_buf[5] = 0x54; g_rtw_tx_buf[6] = 0x57; g_rtw_tx_buf[7] = 0x01;
            g_rtw_tx_buf[14] = 6;
            g_rtw_tx_buf[15] = 0x1B; g_rtw_tx_buf[19] = 0x02;
            g_rtw.attached = true; g_rtw.cidx = cidx; g_rtw.addr = new_addr;
            g_rtw.speed = speed; g_rtw.hub_addr = hub_addr; g_rtw.hub_port = hub_port;
            g_rtw.ep0_mps = ep0_mps;
            uint8_t dt_tmp = 0;
            g_usb_wifi.switched_ok = rtw_bulk_xfer(bulk_out, bulk_mps, false, g_rtw_tx_buf, 31, &dt_tmp, 120, NULL);
            g_rtw.attached = false;
        }
        k_strcpy(g_usb_wifi.status_msg, g_usb_wifi.switched_ok
                 ? "Eject SCSI enviado! Aguardando modo Wi-Fi..."
                 : "Falha ao enviar Eject para 0BDA:1A2B.");
        record_scan_dev(cidx, hub_addr ? hub_port : root_port, vid, pid, USB_NET_NONE,
                        g_usb_wifi.switched_ok ? "Realtek Wi-Fi (Eject enviado)" : "Realtek Wi-Fi (Modo CD 1A2B)");
        return false;
    }

    /* 1c. Realtek 8811CU / 8821CU, ZTop ZT9101, or recognized common USB Wi-Fi NIC */
    const char *other_nm = other_wifi_name(vid, pid);
    if (rtw_is_8821cu_id(vid, pid) || zt_is_9101_id(vid, pid) || other_nm != NULL) {
        bool is_zt = zt_is_9101_id(vid, pid);
        bool is_other = (!is_zt && !rtw_is_8821cu_id(vid, pid));
        memset(&g_usb_wifi, 0, sizeof(g_usb_wifi));
        memset(&g_rtw, 0, sizeof(g_rtw));
        g_usb_wifi.present   = true;
        g_usb_wifi.stage     = 2;
        g_usb_wifi.vid       = vid;
        g_usb_wifi.pid       = pid;
        g_usb_wifi.chip_type = is_zt ? USB_WIFI_CHIP_ZT9101 : (is_other ? USB_WIFI_CHIP_OTHER : USB_WIFI_CHIP_RTW88);
        k_strcpy(g_usb_wifi.name, is_zt ? "ZTop ZT9101 / S9101 Wi-Fi" :
                                  (is_other ? other_nm : "Realtek 8811CU/8821CU Wi-Fi"));

        if (is_other) {
            k_strcpy(g_usb_wifi.status_msg, "Dongle Wi-Fi USB reconhecido; firmware especifico pendente.");
            record_scan_dev(cidx, hub_addr ? hub_port : root_port, vid, pid, USB_NET_NONE, other_nm);
            return false;
        }

        uint8_t cfg_val = 1U;
        uint8_t hdr[9];
        if (ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port, 0x80, 0x06, 0x0200, 0, hdr, 9) >= 9) {
            uint16_t tlen = (uint16_t)(hdr[2] | ((uint16_t)hdr[3] << 8));
            if (tlen > 256) tlen = 256;
            uint8_t cbuf[256];
            int got = ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port, 0x80, 0x06, 0x0200, 0, cbuf, tlen);
            if (got >= 9) {
                cfg_val = cbuf[5] ? cbuf[5] : 1U;
                int pos = 0;
                while (pos + 2 <= got) {
                    uint8_t dl = cbuf[pos], dt = cbuf[pos + 1];
                    if (dl < 2 || pos + dl > got) break;
                    if (dt == 0x05 && dl >= 7) {
                        uint8_t  ea   = cbuf[pos + 2];
                        uint8_t  attr = cbuf[pos + 3] & 0x03U;
                        uint16_t mps  = (uint16_t)(cbuf[pos + 4] | ((uint16_t)(cbuf[pos + 5] & 0x07U) << 8));
                        if (!mps) mps = 512;
                        if (attr == 0x02U && (ea & 0x80U) && !g_rtw.ep_in) {
                            g_rtw.ep_in = ea & 0x0FU;
                            g_rtw.ep_in_mps = mps;
                        } else if (attr == 0x02U && (ea & 0x80U) == 0U && g_rtw.num_out < 4) {
                            g_rtw.ep_out[g_rtw.num_out] = ea & 0x0FU;
                            g_rtw.ep_out_mps[g_rtw.num_out] = mps;
                            g_rtw.num_out++;
                        } else if (attr == 0x03U && (ea & 0x80U) && !g_rtw.ep_int) {
                            g_rtw.ep_int = ea & 0x0FU;
                        }
                    }
                    pos += dl;
                }
            }
        }

        ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port, 0x00, 0x09, cfg_val, 0, NULL, 0);
        timer_sleep_ms(12);

        g_rtw.attached  = true;
        g_rtw.chip_type = g_usb_wifi.chip_type;
        g_rtw.cidx      = cidx;
        g_rtw.root_port = root_port;
        g_rtw.addr      = new_addr;
        g_rtw.speed    = speed;
        g_rtw.hub_addr = hub_addr;
        g_rtw.hub_port = hub_port;
        g_rtw.ep0_mps  = ep0_mps;

        g_usb_wifi.ep_in   = g_rtw.ep_in;
        g_usb_wifi.ep_int  = g_rtw.ep_int;
        g_usb_wifi.num_out = g_rtw.num_out;
        for (int i = 0; i < 4; i++) g_usb_wifi.ep_out[i] = g_rtw.ep_out[i];

        if (is_zt) {
            g_usb_wifi.chip_cfg = zt_r32(0x00ACU);
            g_usb_wifi.sys_func = zt_r16(0x0094U);
            k_strcpy(g_usb_wifi.status_msg, "ZT9101 anexado! Pronto p/ carregar ZT9101.BIN.");
        } else {
            g_usb_wifi.chip_cfg = rtw_r32(0x00F0U);
            g_usb_wifi.sys_func = rtw_r16(0x0002U);
            k_strcpy(g_usb_wifi.status_msg, "8811CU anexado! Pronto p/ carregar RTW8821C.BIN.");
        }

        /* If FAT32 is already mounted (hot-plug after boot), auto bring-up & scan */
        if (fat32_is_mounted()) {
            usb_wifi_bringup_and_scan();
        }

        record_scan_dev(cidx, hub_addr ? hub_port : root_port, vid, pid, USB_NET_NONE,
                        is_zt
                        ? (g_usb_wifi.fw_ready ? "ZTop ZT9101 (FW ativo)" : "ZTop ZT9101 (ZT9101.BIN)")
                        : (g_usb_wifi.fw_ready ? "Realtek 8811CU (FW ativo)" : "Realtek 8811CU (RTW88 pronto)"));
        if (verbose) {
            vga_puts_color(is_zt ? "[USB] Wi-Fi ZTop ZT9101 (" : "[USB] Wi-Fi Realtek 8811CU (", VGA_LIGHT_CYAN);
            vga_print_hex(vid, 4); vga_putc(':'); vga_print_hex(pid, 4);
            vga_puts(" CFG=0x"); vga_print_hex(g_usb_wifi.chip_cfg, 8);
            vga_puts(" EP_IN="); vga_print_dec(g_rtw.ep_in);
            vga_puts(" OUT="); vga_print_dec(g_rtw.num_out);
            vga_puts(g_usb_wifi.fw_ready ? " FW=OK)\n" : " FW=PEND)\n");
        }
        return false;
    }

    char fallback_desc[48];
    k_strcpy(fallback_desc, "Dispositivo USB");
    uint8_t first_cfg_val = 1;
    uint8_t first_if_cls  = 0;
    uint8_t first_num_if  = 1;

    for (uint8_t c = 0; c < num_cfgs; c++) {
        uint8_t cfg_val = 1, ctrl_if = 0, data_if = 0, data_alt = 0;
        uint8_t ep_in = 0, ep_out = 0, i_mac = 0, if_cls = 0, num_if = 1;
        uint16_t in_mps = 512, out_mps = 512;
        usb_net_proto_t proto = USB_NET_NONE;

        /* 2. High-Speed Android USB Tethering (RNDIS / CDC-ECM) */
        if (speed == 2U && !g_present) {
            bool found = probe_config_tethering(new_addr, c, &cfg_val, &proto,
                                                &ctrl_if, &data_if, &data_alt,
                                                &ep_in, &in_mps, &ep_out, &out_mps,
                                                &i_mac, &if_cls, &num_if, fallback_desc);
            if (c == 0) {
                first_cfg_val = cfg_val;
                first_if_cls  = if_cls;
                first_num_if  = num_if;
            }
            if (found) {
                if (ehci_ctrl_xfer(new_addr, ep0_mps, 0x00, 0x09, cfg_val, 0, NULL, 0) < 0) continue;
                timer_sleep_ms(12);
                if (data_alt != 0) {
                    ehci_ctrl_xfer(new_addr, ep0_mps, 0x01, 0x0B, data_alt, data_if, NULL, 0);
                    timer_sleep_ms(5);
                }

                g_active_cidx = cidx;
                g_active_port = root_port;
                g_dev_addr    = new_addr;
                g_proto       = proto;
                g_ctrl_if     = ctrl_if;
                g_data_if     = data_if;
                g_data_alt    = data_alt;
                g_ep_in       = ep_in;
                g_ep_in_mps   = in_mps;
                g_ep_out      = ep_out;
                g_ep_out_mps  = out_mps;
                g_rx_dt       = 0;
                g_tx_dt       = 0;
                g_vid         = vid;
                g_pid         = pid;

                bool ok = false;
                if (proto == USB_NET_RNDIS) {
                    ok = rndis_init_handshake();
                    k_strcpy(g_name, "Android USB RNDIS");
                } else if (proto == USB_NET_CDC_ECM) {
                    read_cdc_ecm_mac(i_mac);
                    ehci_ctrl_xfer(new_addr, ep0_mps, 0x21, 0x43, 0x000F, ctrl_if, NULL, 0);
                    k_strcpy(g_name, "USB CDC-ECM Tether");
                    ok = true;
                }
                if (ok) {
                    g_port_state[cidx][root_port] = PORT_ST_TETHER;
                    g_pending_phone = false;
                    record_scan_dev(cidx, root_port, vid, pid, proto, g_name);
                    if (verbose) {
                        vga_puts_color("[USB] Conectado: ", VGA_LIGHT_GREEN);
                        vga_puts(g_name);
                        vga_puts(" ("); vga_print_hex(vid, 4);
                        vga_putc(':'); vga_print_hex(pid, 4);
                        vga_puts(")\n");
                    }
                    return true;
                }
            }
        }

        /* 3. USB Mass Storage (BOT/SCSI pendrive) & HID (Mouse/Keyboard) */
        uint8_t hdr[9];
        if (ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port,
                              0x80, 0x06, (uint16_t)(0x0200U | c), 0, hdr, 9) >= 9) {
            uint16_t total_len = (uint16_t)(hdr[2] | ((uint16_t)hdr[3] << 8));
            if (total_len >= 9) {
                if (total_len > 768) total_len = 768;
                uint8_t cfg[768];
                int got = ehci_ctrl_xfer_ex(new_addr, ep0_mps, speed, hub_addr, hub_port,
                                            0x80, 0x06, (uint16_t)(0x0200U | c), 0, cfg, total_len);
                if (got >= 9) {
                    if (setup_msc_interfaces(cidx, root_port, new_addr, ep0_mps, speed, hub_addr, hub_port,
                                             cfg, got, cfg[5] ? cfg[5] : 1U, vid, pid, verbose)) {
                        return false;
                    }
                    if (setup_hid_interfaces(cidx, root_port, new_addr, ep0_mps, speed, hub_addr, hub_port,
                                             cfg, got, cfg[5] ? cfg[5] : 1U, vid, pid, verbose)) {
                        return false;
                    }
                }
            }
        }
    }

    if (speed == 2U) {
        bool is_storage_hub_hid = (dev_cls == 0x09 || first_if_cls == 0x08 || first_if_cls == 0x03 || first_if_cls == 0x09);
        if (!is_storage_hub_hid && hub_addr == 0U) {
            ehci_ctrl_xfer(new_addr, ep0_mps, 0x00, 0x09, first_cfg_val ? first_cfg_val : 1, 0, NULL, 0);
            timer_sleep_ms(15);
            if (first_num_if == 0) {
                k_strcpy(fallback_desc, "Celular Android (Modo Carga -> Ative Tether)");
            }
            g_port_state[cidx][root_port] = PORT_ST_PHONE;
            g_pending_phone = true;
        }
        record_scan_dev(cidx, root_port, vid, pid, USB_NET_NONE, fallback_desc);
    }
    return false;
}

static bool probe_port_device(int cidx, int port, bool verbose) {
    if (cidx < 0 || cidx >= g_ehci_count || !g_ehcis[cidx].active) return false;
    volatile uint8_t *op = g_ehcis[cidx].op;

    uint32_t sc = ehci_read(op, EHCI_OP_PORTSC(port));
    if (sc & 0x2AU) {
        ehci_write(op, EHCI_OP_PORTSC(port), sc | (1U << 12));
        sc = ehci_read(op, EHCI_OP_PORTSC(port));
    }
    if ((sc & 1U) == 0) {
        g_port_state[cidx][port] = PORT_ST_EMPTY;
        return false;
    }

    /* Direct Low-Speed root device: hand back to UHCI/OHCI companion */
    if (((sc >> 10) & 3U) == 1U) {
        ehci_write(op, EHCI_OP_PORTSC(port), (sc & ~0x2AU) | (1U << 13) | (1U << 12));
        g_port_state[cidx][port] = PORT_ST_OTHER;
        record_scan_dev(cidx, port, 0, 0, USB_NET_NONE, "USB Low-Speed (UHCI Companion)");
        return false;
    }

    /* Perform USB 2.0 EHCI Port Reset (60ms) + Wait for PR=0 + 20ms recovery */
    sc = (sc & ~(0x2AU | (1U << 2))) | (1U << 8) | (1U << 12);
    ehci_write(op, EHCI_OP_PORTSC(port), sc);
    timer_sleep_ms(60);

    sc = ehci_read(op, EHCI_OP_PORTSC(port));
    ehci_write(op, EHCI_OP_PORTSC(port), (sc & ~(0x2AU | (1U << 8))) | (1U << 12));
    for (int w = 0; w < 30; w++) {
        if ((ehci_read(op, EHCI_OP_PORTSC(port)) & (1U << 8)) == 0) break;
        timer_sleep_ms(1);
    }
    timer_sleep_ms(20);

    sc = ehci_read(op, EHCI_OP_PORTSC(port));
    if ((sc & 1U) == 0) {
        g_port_state[cidx][port] = PORT_ST_EMPTY;
        return false;
    }
    if ((sc & (1U << 2)) == 0) {
        /* Direct Full-Speed root device: hand back to UHCI/OHCI companion */
        ehci_write(op, EHCI_OP_PORTSC(port), (sc & ~0x2AU) | (1U << 13) | (1U << 12));
        g_port_state[cidx][port] = PORT_ST_OTHER;
        record_scan_dev(cidx, port, 0, 0, USB_NET_NONE, "USB 1.1 Full-Speed (UHCI Companion)");
        return false;
    }

    g_port_state[cidx][port] = PORT_ST_OTHER;
    return probe_usb_device(cidx, port, 0U, 0U, 2U, 0U, verbose);
}

/* -------------------------------------------------------------------------- */
/* Public USB Net API                                                         */
/* -------------------------------------------------------------------------- */
bool usbnet_init(net_rx_callback_t rx_cb, bool verbose) {
    if (rx_cb) g_rx_cb = rx_cb;
    if (g_present && g_rx_armed && g_ehci_op && g_active_head) {
        return true;
    }

    bool first_run = !g_ehci_inited;
    if (first_run) {
        g_present       = false;
        g_rx_armed      = false;
        g_proto         = USB_NET_NONE;
        g_active_cidx   = -1;
        g_active_port   = -1;
        g_pending_phone = false;
        g_tx_fails      = 0;
        g_rx_errs       = 0;
        g_scan_count    = 0;
        memset(&g_usb_wifi, 0, sizeof(g_usb_wifi));
        memset(&g_rtw, 0, sizeof(g_rtw));
        memset(g_port_retry_ms, 0, sizeof(g_port_retry_ms));
    }

    ensure_all_ehci_running();

    for (int c = 0; c < g_ehci_count; c++) {
        if (!g_ehcis[c].active) continue;
        for (int p = 0; p < g_ehcis[c].nports; p++) {
            bool has_hub = false;
            for (int hi = 0; hi < MAX_USB_HUBS; hi++) {
                if (g_hubs[hi].active && g_hubs[hi].cidx == (uint8_t)c &&
                    g_hubs[hi].root_port == (uint8_t)p) {
                    has_hub = true;
                    break;
                }
            }
            if (has_hub) continue;
            /* Preserve already-enumerated MSC, HID, and Wi-Fi devices on re-init */
            if (!first_run && g_port_state[c][p] != PORT_ST_EMPTY) continue;
            if (probe_port_device(c, p, verbose)) {
                g_present = true;
                arm_rx_qh();
                return true;
            }
        }
    }

    if (verbose && g_ehci_count == 0) {
        vga_puts_color("[USB] Nenhum controlador EHCI USB 2.0 encontrado.\n", VGA_YELLOW);
    }
    return false;
}

bool usbnet_background_tick(net_rx_callback_t rx_cb) {
    if (g_present) {
        if (!usbnet_link_up()) {
            /* Phone unplugged! Clear active link cleanly */
            if (g_ehci_op && g_active_head && g_rx_armed) {
                ehci_unlink_to_head(g_ehci_op, g_active_head);
            }
            g_present  = false;
            g_rx_armed = false;
            g_proto    = USB_NET_NONE;
            if (g_active_cidx >= 0 && g_active_port >= 0) {
                g_port_state[g_active_cidx][g_active_port] = PORT_ST_EMPTY;
            }
            g_active_cidx = -1;
            g_active_port = -1;
        }
        return false;
    }

    if (!g_ehci_inited) ensure_all_ehci_running();
    if (g_ehci_count == 0) return false;
    if (rx_cb) g_rx_cb = rx_cb;

    uint32_t now_ms = timer_get_ms();
    for (int c = 0; c < g_ehci_count; c++) {
        if (!g_ehcis[c].active || !g_ehcis[c].op) continue;
        volatile uint8_t *op = g_ehcis[c].op;
        for (int p = 0; p < g_ehcis[c].nports; p++) {
            uint32_t sc = ehci_read(op, EHCI_OP_PORTSC(p));
            bool connected = (sc & 1U) != 0;
            bool changed   = (sc & (1U << 1)) != 0;

            if (!connected) {
                if (changed) ehci_write(op, EHCI_OP_PORTSC(p), sc | (1U << 12));
                if ((g_rtw.attached || g_usb_wifi.present) &&
                    g_rtw.cidx == c && g_rtw.root_port == p) {
                    memset(&g_rtw, 0, sizeof(g_rtw));
                    memset(&g_usb_wifi, 0, sizeof(g_usb_wifi));
                }
                for (int mi = 0; mi < MAX_USB_MSC_DEVS; mi++) {
                    if (g_msc_devs[mi].active && g_msc_devs[mi].cidx == (uint8_t)c &&
                        g_msc_devs[mi].root_port == (uint8_t)p && g_msc_devs[mi].hub_addr == 0U) {
                        g_msc_devs[mi].active = false;
                        g_msc_devs[mi].ready  = false;
                    }
                }
                g_port_state[c][p] = PORT_ST_EMPTY;
                g_port_retry_ms[c][p] = 0;
                continue;
            }

            /* Cooldown prevents flapping/unsupported USB devices from resetting & freezing GUI */
            if (g_port_retry_ms[c][p] != 0 && (int32_t)(now_ms - g_port_retry_ms[c][p]) < 0) {
                if (changed) ehci_write(op, EHCI_OP_PORTSC(p), sc | (1U << 12));
                continue;
            }

            /* Probe ONLY on genuine attach change (CSC=1) or newly connected idle port with no recent fail */
            if (changed || g_port_state[c][p] == PORT_ST_EMPTY) {
                ehci_write(op, EHCI_OP_PORTSC(p), sc | (1U << 12));
                if (changed) timer_sleep_ms(12);
                if (probe_port_device(c, p, false)) {
                    g_present = true;
                    g_tx_fails = 0;
                    g_rx_errs = 0;
                    g_port_retry_ms[c][p] = 0;
                    arm_rx_qh();
                    return true;
                }
                g_port_retry_ms[c][p] = timer_get_ms() +
                                        (g_usb_wifi.needs_modeswitch ? 1500U : 15000U);
            }
        }
    }

    /* Staggered hot-plug check: scan at most 1 hub port per tick to keep keyboard/UI crisp */
    for (int step = 0; step < MAX_USB_HUBS; step++) {
        int hi = (g_bg_hub_idx + step) % MAX_USB_HUBS;
        usb_hub_t *hb = &g_hubs[hi];
        if (!hb->active || !g_ehcis[hb->cidx].active || hb->nports == 0) continue;

        uint8_t hp = (hi == g_bg_hub_idx) ? g_bg_hub_port : 1U;
        if (hp < 1U || hp > hb->nports) hp = 1U;

        if (hp >= hb->nports) {
            g_bg_hub_idx  = (hi + 1) % MAX_USB_HUBS;
            g_bg_hub_port = 1U;
        } else {
            g_bg_hub_idx  = hi;
            g_bg_hub_port = (uint8_t)(hp + 1U);
        }

        g_ehci_op     = g_ehcis[hb->cidx].op;
        g_active_head = &g_ctrl_heads[hb->cidx];
        uint8_t pst[4];
        memset(pst, 0, sizeof(pst));
        if (ehci_ctrl_xfer_ex(hb->addr, 64U, 2U, 0U, 0U, 0xA3, 0x00, 0, hp, pst, 4) >= 4) {
            uint16_t status = (uint16_t)(pst[0] | ((uint16_t)pst[1] << 8));
            uint16_t change = (uint16_t)(pst[2] | ((uint16_t)pst[3] << 8));
            if ((status & 0x0001U) == 0U) {
                if (change & 0x0001U) {
                    ehci_ctrl_xfer_ex(hb->addr, 64U, 2U, 0U, 0U, 0x23, 0x01, 16U, hp, NULL, 0);
                }
                if (hb->port_state[hp] != PORT_ST_EMPTY) {
                    if ((g_rtw.attached || g_usb_wifi.present) &&
                        g_rtw.cidx == hb->cidx && g_rtw.hub_addr == hb->addr &&
                        g_rtw.hub_port == hp) {
                        memset(&g_rtw, 0, sizeof(g_rtw));
                        memset(&g_usb_wifi, 0, sizeof(g_usb_wifi));
                    }
                    for (int s = 0; s < MAX_HID_DEVS; s++) {
                        if (g_hid_devs[s].active && g_hid_devs[s].cidx == hb->cidx &&
                            g_hid_devs[s].hub_addr == hb->addr && g_hid_devs[s].hub_port == hp) {
                            g_hid_devs[s].active = false;
                        }
                    }
                    for (int mi = 0; mi < MAX_USB_MSC_DEVS; mi++) {
                        if (g_msc_devs[mi].active && g_msc_devs[mi].cidx == hb->cidx &&
                            g_msc_devs[mi].hub_addr == hb->addr && g_msc_devs[mi].hub_port == hp) {
                            g_msc_devs[mi].active = false;
                            g_msc_devs[mi].ready  = false;
                        }
                    }
                    hb->port_state[hp] = PORT_ST_EMPTY;
                    hb->port_retry_ms[hp] = 0;
                }
            } else if (!(hb->port_retry_ms[hp] != 0 && (int32_t)(now_ms - hb->port_retry_ms[hp]) < 0) &&
                       ((change & 0x0001U) || hb->port_state[hp] == PORT_ST_EMPTY)) {
                hb->port_retry_ms[hp] = now_ms + 10000U;
                ehci_ctrl_xfer_ex(hb->addr, 64U, 2U, 0U, 0U, 0x23, 0x01, 16U, hp, NULL, 0);
                ehci_ctrl_xfer_ex(hb->addr, 64U, 2U, 0U, 0U, 0x23, 0x03, 4U, hp, NULL, 0);
                timer_sleep_ms(50);
                ehci_ctrl_xfer_ex(hb->addr, 64U, 2U, 0U, 0U, 0x23, 0x01, 20U, hp, NULL, 0);
                timer_sleep_ms(16);
                memset(pst, 0, sizeof(pst));
                if (ehci_ctrl_xfer_ex(hb->addr, 64U, 2U, 0U, 0U, 0xA3, 0x00, 0, hp, pst, 4) >= 4) {
                    status = (uint16_t)(pst[0] | ((uint16_t)pst[1] << 8));
                    if (status & 0x0001U) {
                        uint8_t dspeed = (status & 0x0200U) ? 1U : ((status & 0x0400U) ? 2U : 0U);
                        hb->port_state[hp] = PORT_ST_OTHER;
                        probe_usb_device(hb->cidx, hb->root_port, hb->addr, hp, dspeed,
                                         (uint8_t)(hb->depth + 1U), false);
                        hb->port_retry_ms[hp] = timer_get_ms() + 10000U;
                    }
                }
            }
        }
        break;
    }
    return false;
}

bool usbnet_has_pending_phone(void) { return g_pending_phone; }
bool usbnet_is_present(void) { return g_present; }

bool usbnet_link_up(void) {
    if (!g_present || !g_ehci_op || g_active_port < 0) return false;
    uint32_t sc = ehci_read(g_ehci_op, EHCI_OP_PORTSC(g_active_port));
    return (sc & 1U) != 0;
}

void usbnet_get_mac(uint8_t out_mac[6]) { memcpy(out_mac, g_mac, 6); }
const char *usbnet_get_name(void) { return g_name; }

bool usbnet_send(const uint8_t *frame, uint16_t len) {
    if (!g_present || len > 1518) return false;

    if (g_proto == USB_NET_RNDIS) {
        uint8_t pkt[44 + 1520];
        uint32_t msg_len = 44U + (uint32_t)len;
        memset(pkt, 0, 44);
        uint32_t *h = (uint32_t *)pkt;
        h[0] = RNDIS_MSG_PACKET;
        h[1] = msg_len;
        h[2] = 36;
        h[3] = (uint32_t)len;
        memcpy(pkt + 44, frame, len);
        if (!ehci_bulk_out(pkt, (uint16_t)msg_len)) return false;
    } else if (g_proto == USB_NET_CDC_ECM) {
        if (!ehci_bulk_out(frame, len)) return false;
    } else {
        return false;
    }

    g_tx_pkts++;
    g_tx_bytes += len;
    return true;
}

void usbnet_poll(void) {
    if (!g_present || !g_rx_armed || !g_ehci_op || !g_active_head) return;

    uint32_t tok = g_rx_qtd.token;
    if (tok & QTD_TOK_ACTIVE) return;

    ehci_unlink_to_head(g_ehci_op, g_active_head);
    g_rx_armed = false;

    uint32_t rem = (tok >> 16) & 0x7FFFU;
    uint32_t actual = (sizeof(g_rx_buf) >= rem) ? (uint32_t)(sizeof(g_rx_buf) - rem) : 0U;

    if ((tok & (QTD_TOK_HALTED | QTD_TOK_ERR_MASK)) == 0 && actual > 0) {
        g_rx_errs = 0;
        g_rx_dt = (uint8_t)((tok & QTD_TOK_DT) ? 1 : 0);

        if (g_proto == USB_NET_RNDIS) {
            uint32_t off = 0;
            while (off + 44 <= actual) {
                uint32_t *h = (uint32_t *)(g_rx_buf + off);
                uint32_t mtype = h[0];
                uint32_t mlen  = h[1];
                uint32_t doff  = h[2];
                uint32_t dlen  = h[3];
                if (mlen < 44 || off + mlen > actual) break;
                if (mtype == RNDIS_MSG_PACKET && dlen >= 14 && dlen <= 1518) {
                    uint32_t pstart = off + 8U + doff;
                    if (pstart + dlen <= off + mlen && g_rx_cb) {
                        g_rx_pkts++;
                        g_rx_bytes += dlen;
                        g_rx_cb(g_rx_buf + pstart, (uint16_t)dlen);
                    }
                }
                off += mlen;
            }
        } else if (g_proto == USB_NET_CDC_ECM) {
            if (actual >= 14 && actual <= 1518 && g_rx_cb) {
                g_rx_pkts++;
                g_rx_bytes += actual;
                g_rx_cb(g_rx_buf, (uint16_t)actual);
            }
        }
    } else if (tok & (QTD_TOK_HALTED | QTD_TOK_ERR_MASK)) {
        if (!usbnet_link_up() || ++g_rx_errs >= 5) {
            g_present = false;
            g_rx_armed = false;
            if (g_active_cidx >= 0 && g_active_port >= 0) {
                g_port_retry_ms[g_active_cidx][g_active_port] = timer_get_ms() + 5000U;
            }
            return;
        }
        g_rx_dt = 0;
    }

    arm_rx_qh();
}

void usbnet_stop(void) {
    if (g_ehci_op && g_active_head && g_rx_armed) {
        ehci_unlink_to_head(g_ehci_op, g_active_head);
    }
    for (int c = 0; c < g_ehci_count; c++) {
        if (g_ehcis[c].active && g_ehcis[c].op) {
            ehci_stop_controller(g_ehcis[c].op);
            g_ehcis[c].active = false;
        }
    }
    memset(g_hid_devs, 0, sizeof(g_hid_devs));
    memset(g_hubs, 0, sizeof(g_hubs));
    memset(g_msc_devs, 0, sizeof(g_msc_devs));
    memset(&g_rtw, 0, sizeof(g_rtw));
    g_ehci_inited = false;
    g_ehci_op     = NULL;
    g_active_head = NULL;
    g_active_cidx = -1;
    g_active_port = -1;
    g_present     = false;
    g_rx_armed    = false;
    g_proto       = USB_NET_NONE;
}

void usbnet_release_for_bios(void) {
    if (g_ehci_op && g_active_head && g_rx_armed) {
        ehci_unlink_to_head(g_ehci_op, g_active_head);
    }
    for (int c = 0; c < g_ehci_count; c++) {
        volatile uint8_t *op = g_ehcis[c].op;
        if (op) {
            ehci_stop_controller(op);
            ehci_write(op, EHCI_OP_USBINTR, 0U);
            ehci_write(op, EHCI_OP_USBSTS, 0x3FU);
            /* Reset EHCI & unroute ports back to UHCI companion/BIOS (CONFIGFLAG=0) */
            ehci_write(op, EHCI_OP_USBCMD, ehci_read(op, EHCI_OP_USBCMD) | (1U << 1));
            for (int i = 0; i < 50; i++) {
                if ((ehci_read(op, EHCI_OP_USBCMD) & (1U << 1)) == 0) break;
                timer_sleep_ms(1);
            }
            ehci_write(op, EHCI_OP_CONFIGFLAG, 0U);
        }
        /* Restore Legacy BIOS USB Ownership in PCI capability space */
        if (g_ehcis[c].found_eecp >= 0x40) {
            uint8_t bus  = g_ehcis[c].bus;
            uint8_t slot = g_ehcis[c].slot;
            uint8_t func = g_ehcis[c].func;
            uint8_t ec   = g_ehcis[c].found_eecp;
            uint16_t leg = (uint16_t)((g_ehcis[c].orig_legsup_hi & ~0x0100U) | 0x0001U);
            pci_cfg_write16(bus, slot, func, (uint8_t)(ec + 2), leg);
            pci_cfg_write16(bus, slot, func, (uint8_t)(ec + 4), (uint16_t)(g_ehcis[c].orig_legctlsts & 0xFFFFU));
            pci_cfg_write16(bus, slot, func, (uint8_t)(ec + 6), (uint16_t)(g_ehcis[c].orig_legctlsts >> 16));
        }
        g_ehcis[c].active = false;
    }
    memset(g_hid_devs, 0, sizeof(g_hid_devs));
    memset(g_hubs, 0, sizeof(g_hubs));
    memset(g_msc_devs, 0, sizeof(g_msc_devs));
    memset(&g_rtw, 0, sizeof(g_rtw));
    g_ehci_count  = 0;
    g_ehci_inited = false;
    g_ehci_op     = NULL;
    g_active_head = NULL;
    g_active_cidx = -1;
    g_active_port = -1;
    g_present     = false;
    g_rx_armed    = false;
    g_proto       = USB_NET_NONE;
}

void usbnet_get_stats(uint32_t *tx_pkts, uint32_t *rx_pkts, uint32_t *tx_bytes, uint32_t *rx_bytes) {
    if (tx_pkts)  *tx_pkts  = g_tx_pkts;
    if (rx_pkts)  *rx_pkts  = g_rx_pkts;
    if (tx_bytes) *tx_bytes = g_tx_bytes;
    if (rx_bytes) *rx_bytes = g_rx_bytes;
}

const usb_dev_summary_t *usbnet_get_scan_devs(int *out_count) {
    if (out_count) *out_count = g_scan_count;
    return g_scan_devs;
}

const usb_wifi_info_t *usb_wifi_get_info(void) {
    return &g_usb_wifi;
}

void usbnet_print_scan(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== USB 2.0 EHCI & ANCORAGEM ANDROID ===\n", t->accent);
    vga_puts("Controladores EHCI ativos: "); vga_print_dec((uint32_t)g_ehci_count); vga_putc('\n');
    if (g_usb_wifi.present) {
        vga_puts_color("Wi-Fi USB: ", g_usb_wifi.fw_ready ? VGA_LIGHT_GREEN : VGA_YELLOW);
        vga_puts(g_usb_wifi.name);
        vga_puts(" ("); vga_print_hex(g_usb_wifi.vid, 4); vga_putc(':'); vga_print_hex(g_usb_wifi.pid, 4);
        vga_puts(" CFG=0x"); vga_print_hex(g_usb_wifi.chip_cfg, 8);
        vga_puts(" FUNC=0x"); vga_print_hex(g_usb_wifi.sys_func, 4);
        vga_puts(")\n  Status: ");
        vga_puts(g_usb_wifi.status_msg[0] ? g_usb_wifi.status_msg : "Pronto para carregar firmware.");
        vga_putc('\n');
    }
    if (g_scan_count == 0) {
        vga_puts("Nenhum dispositivo USB 2.0 detectado nas portas EHCI.\n");
        vga_puts("Dica: Use cabo USB de DADOS (nao cabo so de carregar),\n");
        vga_puts("      plugue no notebook e verifique se aparece a notificacao.\n");
        return;
    }
    for (int i = 0; i < g_scan_count; i++) {
        vga_puts("  [C"); vga_print_dec(g_scan_devs[i].ctrl_idx);
        vga_puts(" P"); vga_print_dec(g_scan_devs[i].port); vga_puts("] ");
        vga_print_hex(g_scan_devs[i].vid, 4); vga_putc(':');
        vga_print_hex(g_scan_devs[i].pid, 4); vga_puts(" -> ");
        if (g_scan_devs[i].proto != USB_NET_NONE) vga_puts_color(g_scan_devs[i].desc, t->prompt);
        else vga_puts(g_scan_devs[i].desc);
        vga_putc('\n');
    }
}

/* USB Video Class (UVC 1.0/1.1) safe fallback stubs when no camera driver is attached */
static usb_cam_info_t g_usb_cam_info = {
    .present = false,
    .streaming = false,
    .is_mjpeg = false,
    .bulk_ok = false,
    .width = 0,
    .height = 0,
    .name = "Nenhuma Webcam UVC",
    .status_msg = "Driver USB UVC nao ativo neste build."
};

const usb_cam_info_t *usb_cam_get_info(void) {
    return &g_usb_cam_info;
}

bool usb_cam_start(void) {
    g_usb_cam_info.streaming = false;
    k_strcpy(g_usb_cam_info.status_msg, "Nenhuma webcam UVC conectada.");
    return false;
}

int usb_cam_read_frame(uint8_t *out_buf, uint32_t max_len, uint32_t *out_len) {
    (void)out_buf;
    (void)max_len;
    if (out_len) *out_len = 0;
    return -1;
}

void usb_cam_stop(void) {
    g_usb_cam_info.streaming = false;
}
