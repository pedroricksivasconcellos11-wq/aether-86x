/*
 * Aether-x86 OS v2.6.1 (Compaq Presario C700) - Pure Bare-Metal USB 2.0 EHCI
 * Host Controller + Android USB Tethering (RNDIS & CDC-ECM) Driver.
 * 100% Original Freestanding C. Zero external libraries.
 */
#include "usb_net.h"
#include "pci.h"
#include "paging.h"
#include "timer.h"
#include "vga.h"
#include "string.h"
#include "cpu.h"
#include "io.h"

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

/* -------------------------------------------------------------------------- */
/* DMA-Aligned Static Pools (Zero malloc, page-aligned for EHCI 4KB safety)   */
/* -------------------------------------------------------------------------- */
static ehci_qh_t   g_ctrl_heads[4];
static ehci_qh_t   g_ctrl_qh;
static ehci_qh_t   g_tx_qh;
static ehci_qh_t   g_rx_qh;

static ehci_qtd_t  g_qtd_pool[4];
static ehci_qtd_t  g_rx_qtd;
static ehci_qtd_t  g_tx_qtd;

static usb_setup_t g_setup_pkt __attribute__((aligned(64)));
static uint8_t     g_ctrl_buf[1024] __attribute__((aligned(4096)));
static uint8_t     g_rx_buf[2048]   __attribute__((aligned(4096)));
static uint8_t     g_tx_buf[2048]   __attribute__((aligned(4096)));

/* Controller & Port Discovery State */
static ehci_ctrl_t       g_ehcis[4];
static int               g_ehci_count   = 0;
static bool              g_ehci_inited  = false;
static uint8_t           g_port_state[4][16];
static uint32_t          g_port_retry_ms[4][16];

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

static usb_dev_summary_t g_scan_devs[8];
static int               g_scan_count = 0;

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
    ehci_write(op, EHCI_OP_USBINTR, 0);
    ehci_write(op, EHCI_OP_USBSTS, 0x3FU);
    ehci_write(op, EHCI_OP_CTRLDSSEG, 0);
    ehci_write(op, EHCI_OP_PERIODIC, 0);
    ehci_write(op, EHCI_OP_ASYNCLIST, (uint32_t)(uintptr_t)&g_ctrl_heads[idx]);

    /* Enable Async Schedule + Run (125us microframe SOFs continuously active) */
    ehci_write(op, EHCI_OP_USBCMD, (8U << 16) | (1U << 5) | 1U);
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
            ehci_write(op, EHCI_OP_ASYNCLIST, (uint32_t)(uintptr_t)&g_ctrl_heads[c]);
            ehci_write(op, EHCI_OP_USBCMD, (8U << 16) | (1U << 5) | 1U);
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
static int ehci_ctrl_xfer(uint8_t addr, uint16_t ep0_mps,
                          uint8_t bmReq, uint8_t bReq, uint16_t wVal, uint16_t wIdx,
                          void *data, uint16_t wLen) {
    if (!g_ehci_op || !g_active_head) return -1;
    if (wLen > sizeof(g_ctrl_buf)) return -1;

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
    g_ctrl_qh.ep_chars     = (uint32_t)addr | (2U << 12) | (1U << 14) | ((uint32_t)ep0_mps << 16);
    g_ctrl_qh.ep_caps      = (1U << 30);
    g_ctrl_qh.next_qtd     = (uint32_t)(uintptr_t)q_setup;
    g_ctrl_qh.alt_next_qtd = 1U;

    cpu_barrier();
    g_active_head->horiz_next = (uint32_t)(uintptr_t)&g_ctrl_qh | 0x02U;
    cpu_barrier();

    bool ok = false;
    uint32_t t0 = timer_get_ms();
    while ((timer_get_ms() - t0) < 150U) {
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
    if (!ok) return -1;

    if (dir_in && wLen > 0) {
        uint32_t rem = (q_data->token >> 16) & 0x7FFFU;
        uint32_t got = (wLen >= rem) ? (wLen - rem) : 0U;
        if (data && got > 0) memcpy(data, g_ctrl_buf, got);
        return (int)got;
    }
    return (int)wLen;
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
    if (g_scan_count < 8) {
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

static bool probe_port_device(int cidx, int port, bool verbose) {
    if (cidx < 0 || cidx >= g_ehci_count || !g_ehcis[cidx].active) return false;
    volatile uint8_t *op = g_ehcis[cidx].op;

    uint32_t sc = ehci_read(op, EHCI_OP_PORTSC(port));
    if (sc & 0x2AU) {
        /* Clear latched R/WC change bits without disturbing PortPower */
        ehci_write(op, EHCI_OP_PORTSC(port), (sc & ~0U) | (1U << 12));
        sc = ehci_read(op, EHCI_OP_PORTSC(port));
    }
    if ((sc & 1U) == 0) {
        g_port_state[cidx][port] = PORT_ST_EMPTY;
        return false;
    }

    /* Check Low-Speed line status (K-state) */
    if (((sc >> 10) & 3U) == 1U) {
        g_port_state[cidx][port] = PORT_ST_OTHER;
        record_scan_dev(cidx, port, 0, 0, USB_NET_NONE, "USB Low-Speed (Mouse/Teclado)");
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
        /* Not High-Speed device (Full-Speed only / USB 1.1) */
        g_port_state[cidx][port] = PORT_ST_OTHER;
        record_scan_dev(cidx, port, 0, 0, USB_NET_NONE, "USB 1.1 Full-Speed (Sem USB 2.0 HS)");
        return false;
    }

    /* Temporarily target controller cidx for EP0 control transfers */
    g_ehci_op     = op;
    g_active_head = &g_ctrl_heads[cidx];

    uint8_t dev_desc[18];
    int dgot = -1;
    for (int tries = 0; tries < 3; tries++) {
        dgot = ehci_ctrl_xfer(0, 64, 0x80, 0x06, 0x0100, 0, dev_desc, 18);
        if (dgot >= 18) break;
        timer_sleep_ms(15);
    }
    if (dgot < 18) {
        g_port_state[cidx][port] = PORT_ST_OTHER;
        return false;
    }

    uint8_t new_addr = (uint8_t)(2 + port);
    if (ehci_ctrl_xfer(0, 64, 0x00, 0x05, new_addr, 0, NULL, 0) < 0) {
        g_port_state[cidx][port] = PORT_ST_OTHER;
        return false;
    }
    timer_sleep_ms(10);

    uint8_t  dev_cls  = dev_desc[4];
    uint16_t vid      = (uint16_t)(dev_desc[8]  | ((uint16_t)dev_desc[9]  << 8));
    uint16_t pid      = (uint16_t)(dev_desc[10] | ((uint16_t)dev_desc[11] << 8));
    uint8_t  num_cfgs = dev_desc[17];
    if (num_cfgs == 0) num_cfgs = 1;
    if (num_cfgs > 4) num_cfgs = 4;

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
            if (ehci_ctrl_xfer(new_addr, 64, 0x00, 0x09, cfg_val, 0, NULL, 0) < 0) continue;
            timer_sleep_ms(12);

            if (data_alt != 0) {
                ehci_ctrl_xfer(new_addr, 64, 0x01, 0x0B, data_alt, data_if, NULL, 0);
                timer_sleep_ms(5);
            }

            g_active_cidx = cidx;
            g_active_port = port;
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
                ehci_ctrl_xfer(new_addr, 64, 0x21, 0x43, 0x000F, ctrl_if, NULL, 0);
                k_strcpy(g_name, "USB CDC-ECM Tether");
                ok = true;
            }

            if (ok) {
                g_port_state[cidx][port] = PORT_ST_TETHER;
                g_pending_phone = false;
                record_scan_dev(cidx, port, vid, pid, proto, g_name);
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

    /*
     * CRITICAL ANDROID WAKEUP:
     * When Android starts in Charging/MTP/ADB mode, it does NOT show the USB
     * mode notification or unlock "Ancoragem USB" until the host completes
     * SET_CONFIGURATION AND keeps sending 125us EHCI Start-of-Frame tokens!
     */
    bool is_storage_hub_hid = (dev_cls == 0x09 || first_if_cls == 0x08 || first_if_cls == 0x03 || first_if_cls == 0x09);
    if (!is_storage_hub_hid) {
        ehci_ctrl_xfer(new_addr, 64, 0x00, 0x09, first_cfg_val ? first_cfg_val : 1, 0, NULL, 0);
        timer_sleep_ms(15);
        if (first_num_if == 0) {
            k_strcpy(fallback_desc, "Celular Android (Modo Carga -> Ative Tether)");
        }
        g_port_state[cidx][port] = PORT_ST_PHONE;
        g_pending_phone = true;
    } else {
        g_port_state[cidx][port] = PORT_ST_OTHER;
    }

    record_scan_dev(cidx, port, vid, pid, USB_NET_NONE, fallback_desc);
    if (verbose) {
        vga_puts("[USB] Ctrl "); vga_print_dec((uint32_t)cidx);
        vga_puts(" Porta "); vga_print_dec((uint32_t)port);
        vga_puts(": "); vga_puts(fallback_desc);
        vga_puts(" ("); vga_print_hex(vid, 4); vga_putc(':'); vga_print_hex(pid, 4); vga_puts(")\n");
    }
    return false;
}

/* -------------------------------------------------------------------------- */
/* Public USB Net API                                                         */
/* -------------------------------------------------------------------------- */
bool usbnet_init(net_rx_callback_t rx_cb, bool verbose) {
    if (g_present && g_rx_armed && g_ehci_op && g_active_head) {
        ehci_unlink_to_head(g_ehci_op, g_active_head);
    }
    g_present       = false;
    g_rx_armed      = false;
    g_proto         = USB_NET_NONE;
    g_active_cidx   = -1;
    g_active_port   = -1;
    g_pending_phone = false;
    g_tx_fails      = 0;
    g_rx_errs       = 0;
    g_rx_cb         = rx_cb;
    g_scan_count    = 0;
    memset(g_port_retry_ms, 0, sizeof(g_port_retry_ms));

    ensure_all_ehci_running();

    for (int c = 0; c < g_ehci_count; c++) {
        if (!g_ehcis[c].active) continue;
        for (int p = 0; p < g_ehcis[c].nports; p++) {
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
                g_port_state[c][p] = PORT_ST_EMPTY;
                g_port_retry_ms[c][p] = 0;
                continue;
            }

            /* Cooldown prevents flapping/unsupported USB devices from resetting & freezing GUI */
            if (g_port_retry_ms[c][p] != 0 && (int32_t)(now_ms - g_port_retry_ms[c][p]) < 0) {
                if (changed) ehci_write(op, EHCI_OP_PORTSC(p), sc | (1U << 12));
                continue;
            }

            /* Probe if newly attached (CSC=1) or previously empty/unknown */
            if (changed || g_port_state[c][p] == PORT_ST_EMPTY) {
                ehci_write(op, EHCI_OP_PORTSC(p), sc | (1U << 12));
                timer_sleep_ms(40);
                if (probe_port_device(c, p, false)) {
                    g_present = true;
                    g_tx_fails = 0;
                    g_rx_errs = 0;
                    g_port_retry_ms[c][p] = 0;
                    arm_rx_qh();
                    return true;
                }
                g_port_retry_ms[c][p] = timer_get_ms() + 5000U;
            }
        }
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

void usbnet_print_scan(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== USB 2.0 EHCI & ANCORAGEM ANDROID ===\n", t->accent);
    vga_puts("Controladores EHCI ativos: "); vga_print_dec((uint32_t)g_ehci_count); vga_putc('\n');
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
