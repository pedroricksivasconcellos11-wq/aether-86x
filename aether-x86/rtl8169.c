/*
 * Aether-x86 OS v2.0 - Realtek RTL8101E/8136/8168/8169 Descriptor Ring Driver
 * 100% Original Implementation. Zero external libraries.
 */
#include "rtl8169.h"
#include "pci.h"
#include "paging.h"
#include "io.h"
#include "string.h"

typedef struct PACKED {
    uint32_t command;
    uint32_t vlan;
    uint32_t addr_lo;
    uint32_t addr_hi;
} r8169_desc_t;

#define NUM_RX_DESC 8
#define NUM_TX_DESC 4
#define DESC_OWN    (1U << 31)
#define DESC_EOR    (1U << 30)
#define DESC_FS     (1U << 29)
#define DESC_LS     (1U << 28)

static bool     g_present = false;
static uint16_t g_dev_id = 0;
static uint16_t g_io = 0;
static volatile uint8_t *g_mmio = NULL;
static bool     g_use_mmio = false;
static uint8_t  g_mac[6];
static uint32_t g_rx_idx = 0;
static uint32_t g_tx_idx = 0;
static uint32_t g_tx_pkts = 0, g_rx_pkts = 0, g_tx_bytes = 0, g_rx_bytes = 0;
static net_rx_callback_t g_rx_cb = NULL;

static ALIGNED(256) r8169_desc_t g_rx_desc[NUM_RX_DESC];
static ALIGNED(256) r8169_desc_t g_tx_desc[NUM_TX_DESC];
static ALIGNED(16)  uint8_t g_rx_buf[NUM_RX_DESC][1536];
static ALIGNED(16)  uint8_t g_tx_buf[NUM_TX_DESC][1536];

static uint8_t r8_read8(uint16_t off) {
    return g_use_mmio ? g_mmio[off] : inb((uint16_t)(g_io + off));
}
static uint16_t r8_read16(uint16_t off) {
    return g_use_mmio ? *(volatile uint16_t *)(g_mmio + off) : inw((uint16_t)(g_io + off));
}
static void r8_write8(uint16_t off, uint8_t v) {
    if (g_use_mmio) g_mmio[off] = v; else outb((uint16_t)(g_io + off), v);
}
static void r8_write16(uint16_t off, uint16_t v) {
    if (g_use_mmio) *(volatile uint16_t *)(g_mmio + off) = v; else outw((uint16_t)(g_io + off), v);
}
static void r8_write32(uint16_t off, uint32_t v) {
    if (g_use_mmio) *(volatile uint32_t *)(g_mmio + off) = v; else outl((uint16_t)(g_io + off), v);
}

bool rtl8169_init(net_rx_callback_t rx_cb) {
    g_present = false;
    g_rx_cb = rx_cb;

    static const uint16_t ids[] = { 0x8136, 0x8168, 0x8169, 0x8167 };
    const pci_device_t *dev = NULL;
    for (int i = 0; i < 4; i++) {
        dev = pci_find_device(0x10EC, ids[i]);
        if (dev) { g_dev_id = ids[i]; break; }
    }
    if (!dev) return false;

    pci_enable_bus_master(dev);

    if (dev->bar[0] & 1U) {
        g_io = (uint16_t)(dev->bar[0] & 0xFFFCU);
        g_use_mmio = false;
    } else if (dev->bar[2] & ~0xFU) {
        uint32_t bar = dev->bar[2] & ~0xFU;
        if (paging_is_enabled() && !paging_map_mmio(bar, 0x2000U)) return false;
        g_mmio = (volatile uint8_t *)(uintptr_t)bar;
        g_use_mmio = true;
    } else if (dev->bar[0] & ~0xFU) {
        uint32_t bar = dev->bar[0] & ~0xFU;
        if (paging_is_enabled() && !paging_map_mmio(bar, 0x2000U)) return false;
        g_mmio = (volatile uint8_t *)(uintptr_t)bar;
        g_use_mmio = true;
    } else {
        return false;
    }

    /* Reset chip */
    r8_write8(0x37, 0x10);
    for (int i = 0; i < 20000; i++) {
        if ((r8_read8(0x37) & 0x10) == 0) break;
        cpu_pause();
    }

    /* Read MAC address */
    for (int i = 0; i < 6; i++) g_mac[i] = r8_read8((uint16_t)i);

    /* Unlock config registers */
    r8_write8(0x50, 0xC0);

    /* Init RX descriptors */
    memset(g_rx_desc, 0, sizeof(g_rx_desc));
    memset(g_tx_desc, 0, sizeof(g_tx_desc));
    for (int i = 0; i < NUM_RX_DESC; i++) {
        g_rx_desc[i].addr_lo = (uint32_t)(uintptr_t)g_rx_buf[i];
        g_rx_desc[i].command = DESC_OWN | 1536U | ((i == NUM_RX_DESC - 1) ? DESC_EOR : 0);
    }

    r8_write16(0xDA, 1536); /* RX max size */
    r8_write8(0xEC, 0x3B);  /* TX max size */
    r8_write32(0xE4, (uint32_t)(uintptr_t)g_rx_desc);
    r8_write32(0xE8, 0);
    r8_write32(0x20, (uint32_t)(uintptr_t)g_tx_desc);
    r8_write32(0x24, 0);

    r8_write32(0x44, 0x0000E70E); /* RCR: accept broadcast/multicast/phys */
    r8_write32(0x40, 0x03000700); /* TCR */
    r8_write16(0x3C, 0x0000);     /* Poll mode */
    r8_write16(0x3E, 0xFFFF);
    r8_write8(0x37, 0x0C);        /* Enable TX + RX */
    r8_write8(0x50, 0x00);        /* Lock config registers */

    g_rx_idx = 0;
    g_tx_idx = 0;
    g_present = true;
    return true;
}

bool rtl8169_is_present(void) { return g_present; }
bool rtl8169_link_up(void)    { return g_present && ((r8_read8(0x6C) & 0x02) != 0); }
void rtl8169_get_mac(uint8_t out_mac[6]) { memcpy(out_mac, g_mac, 6); }

bool rtl8169_send(const uint8_t *frame, uint16_t len) {
    if (!g_present || len == 0 || len > 1514) return false;
    r8169_desc_t *d = &g_tx_desc[g_tx_idx];
    if (d->command & DESC_OWN) return false;
    uint16_t pad = (len < 60) ? 60 : len;
    memcpy(g_tx_buf[g_tx_idx], frame, len);
    if (pad > len) memset(g_tx_buf[g_tx_idx] + len, 0, (size_t)(pad - len));

    d->addr_lo = (uint32_t)(uintptr_t)g_tx_buf[g_tx_idx];
    d->addr_hi = 0;
    d->vlan = 0;
    d->command = DESC_OWN | DESC_FS | DESC_LS | ((g_tx_idx == NUM_TX_DESC - 1) ? DESC_EOR : 0) | pad;
    r8_write8(0x38, 0x40); /* Notify normal priority TX poll */
    g_tx_idx = (g_tx_idx + 1) % NUM_TX_DESC;
    g_tx_pkts++;
    g_tx_bytes += pad;
    return true;
}

void rtl8169_poll(void) {
    if (!g_present) return;
    uint16_t isr = r8_read16(0x3E);
    if (isr) r8_write16(0x3E, isr);

    int guard = 6;
    while (guard-- > 0) {
        r8169_desc_t *d = &g_rx_desc[g_rx_idx];
        if (d->command & DESC_OWN) break;
        uint16_t len = (uint16_t)(d->command & 0x3FFFU);
        if (len >= 18 && len <= 1522) {
            uint16_t flen = (uint16_t)(len - 4);
            g_rx_pkts++;
            g_rx_bytes += flen;
            if (g_rx_cb) g_rx_cb(g_rx_buf[g_rx_idx], flen);
        }
        d->command = DESC_OWN | 1536U | ((g_rx_idx == NUM_RX_DESC - 1) ? DESC_EOR : 0);
        g_rx_idx = (g_rx_idx + 1) % NUM_RX_DESC;
    }

    if (isr & 0x0010U) { /* RX Descriptor Unavailable / overflow recovery */
        for (int i = 0; i < NUM_RX_DESC; i++) {
            g_rx_desc[i].command = DESC_OWN | 1536U | ((i == NUM_RX_DESC - 1) ? DESC_EOR : 0);
        }
        g_rx_idx = 0;
    }
}

void rtl8169_stop(void) {
    if (!g_present) return;
    r8_write16(0x3C, 0x0000);
    r8_write8(0x37, 0x00);
    r8_write16(0x3E, 0xFFFF);
    g_present = false;
}

void rtl8169_get_stats(uint32_t *tx_pkts, uint32_t *rx_pkts, uint32_t *tx_bytes, uint32_t *rx_bytes, uint16_t *dev_id) {
    if (tx_pkts)  *tx_pkts  = g_tx_pkts;
    if (rx_pkts)  *rx_pkts  = g_rx_pkts;
    if (tx_bytes) *tx_bytes = g_tx_bytes;
    if (rx_bytes) *rx_bytes = g_rx_bytes;
    if (dev_id)   *dev_id   = g_dev_id;
}
