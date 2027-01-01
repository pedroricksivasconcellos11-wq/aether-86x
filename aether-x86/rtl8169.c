/*
 * Aether-x86 OS v3.17 - Realtek RTL8101E/8136/8168/8169 Descriptor Ring Driver
 * 100% Original Implementation. Zero external libraries.
 */
#include "rtl8169.h"
#include "pci.h"
#include "paging.h"
#include "timer.h"
#include "io.h"
#include "string.h"

typedef struct PACKED {
    volatile uint32_t command;
    volatile uint32_t vlan;
    volatile uint32_t addr_lo;
    volatile uint32_t addr_hi;
} r8169_desc_t;

#define NUM_RX_DESC 24
#define NUM_TX_DESC 8
#define DESC_OWN    (1U << 31)
#define DESC_EOR    (1U << 30)
#define DESC_FS     (1U << 29)
#define DESC_LS     (1U << 28)
#define DESC_RES    (1U << 21)

static bool     g_present = false;
static uint16_t g_dev_id = 0;
static uint16_t g_io = 0;
static volatile uint8_t *g_mmio = NULL;
static bool     g_use_mmio = false;
static uint8_t  g_mac[6];
static uint32_t g_rx_idx = 0;
static uint32_t g_tx_idx = 0;
static uint32_t g_tx_pkts = 0, g_rx_pkts = 0, g_tx_bytes = 0, g_rx_bytes = 0;
static uint16_t g_last_isr = 0;
static uint16_t g_last_bmsr = 0;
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
static uint32_t r8_read32(uint16_t off) {
    return g_use_mmio ? *(volatile uint32_t *)(g_mmio + off) : inl((uint16_t)(g_io + off));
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

static uint16_t r8_phy_read(uint8_t reg) {
    r8_write32(0x60, ((uint32_t)(reg & 0x1FU) << 16));
    for (int i = 0; i < 2000; i++) {
        uint32_t v = r8_read32(0x60);
        if (v & 0x80000000U) return (uint16_t)(v & 0xFFFFU);
        cpu_pause();
    }
    return 0xFFFFU;
}

static void r8_phy_write(uint8_t reg, uint16_t val) {
    r8_write32(0x60, 0x80000000U | ((uint32_t)(reg & 0x1FU) << 16) | (uint32_t)val);
    for (int i = 0; i < 2000; i++) {
        if ((r8_read32(0x60) & 0x80000000U) == 0U) break;
        cpu_pause();
    }
}

static bool mac_valid(const uint8_t m[6]) {
    uint8_t orv = 0, andv = 0xFF;
    for (int i = 0; i < 6; i++) { orv |= m[i]; andv &= m[i]; }
    return (orv != 0U && andv != 0xFFU && (m[0] & 1U) == 0U);
}

static void arm_rx_ring(void) {
    for (int i = 0; i < NUM_RX_DESC; i++) {
        g_rx_desc[i].addr_lo = (uint32_t)(uintptr_t)g_rx_buf[i];
        g_rx_desc[i].addr_hi = 0U;
        g_rx_desc[i].vlan = 0U;
        __asm__ volatile("" ::: "memory");
        g_rx_desc[i].command = DESC_OWN | 1536U | ((i == NUM_RX_DESC - 1) ? DESC_EOR : 0U);
    }
}

static bool map_mmio_bar(uint32_t bar_lo, uint32_t bar_hi, bool is64) {
    if (bar_lo == 0U) return false;
    if (is64 && bar_hi != 0U) return false;
    if (paging_is_enabled() && !paging_map_mmio(bar_lo, 0x2000U)) return false;
    g_mmio = (volatile uint8_t *)(uintptr_t)bar_lo;
    g_use_mmio = true;
    return r8_read8(0x37) != 0xFFU;
}

bool rtl8169_init(net_rx_callback_t rx_cb) {
    g_present = false;
    g_rx_cb = rx_cb;

    static const uint16_t ids[] = { 0x8136, 0x8168, 0x8169, 0x8167, 0x8161 };
    const pci_device_t *dev = NULL;
    for (int i = 0; i < 5; i++) {
        dev = pci_find_device(0x10EC, ids[i]);
        if (dev) { g_dev_id = ids[i]; break; }
    }
    if (!dev) return false;

    pci_wake_d0(dev);

    bool mapped = false;
    /* Prefer reachable 32-bit MMIO BAR2 (standard on PCIe RTL8101E/8168) or BAR0 MMIO, else I/O BAR0 */
    if ((dev->bar[2] & 1U) == 0U && (dev->bar[2] & ~0xFU) != 0U) {
        bool is64 = ((dev->bar[2] & 0x06U) == 0x04U);
        mapped = map_mmio_bar(dev->bar[2] & ~0xFU, is64 ? dev->bar[3] : 0U, is64);
    }
    if (!mapped && (dev->bar[0] & 1U) == 0U && (dev->bar[0] & ~0xFU) != 0U) {
        bool is64 = ((dev->bar[0] & 0x06U) == 0x04U);
        mapped = map_mmio_bar(dev->bar[0] & ~0xFU, is64 ? dev->bar[1] : 0U, is64);
    }
    if (!mapped && (dev->bar[0] & 1U) != 0U && (dev->bar[0] & 0xFFFCU) >= 0x100U) {
        g_io = (uint16_t)(dev->bar[0] & 0xFFFCU);
        g_use_mmio = false;
        mapped = (r8_read8(0x37) != 0xFFU);
    }
    if (!mapped) return false;

    /* Preserve pre-reset MAC in case EEPROM reload lags */
    uint8_t pre_mac[6];
    for (int i = 0; i < 6; i++) pre_mac[i] = r8_read8((uint16_t)i);

    /* Software reset */
    r8_write8(0x37, 0x10);
    for (int i = 0; i < 50; i++) {
        if ((r8_read8(0x37) & 0x10) == 0) break;
        timer_sleep_ms(1);
    }

    for (int i = 0; i < 6; i++) g_mac[i] = r8_read8((uint16_t)i);
    if (!mac_valid(g_mac) && mac_valid(pre_mac)) {
        memcpy(g_mac, pre_mac, 6);
    }
    if (!mac_valid(g_mac)) {
        g_mac[0] = 0x02; g_mac[1] = 0xAE; g_mac[2] = 0x74;
        g_mac[3] = (uint8_t)(g_dev_id >> 8);
        g_mac[4] = (uint8_t)(g_dev_id & 0xFFU);
        g_mac[5] = 0x71;
    }

    /* Unlock config registers and program MAC + clear PM/WOL stalls */
    r8_write8(0x50, 0xC0);
    for (int i = 0; i < 6; i++) r8_write8((uint16_t)i, g_mac[i]);
    r8_write8(0x52, (uint8_t)(r8_read8(0x52) & ~0x01U)); /* Config1: clear PMEn */
    r8_write8(0x56, (uint8_t)(r8_read8(0x56) & ~0x31U)); /* Config5: clear UWF/MWF/BWF/PME_STS */

    /* Clear CPlusCmd (disable BIOS PXE checksum/VLAN/64-bit DAC leftovers) */
    r8_write16(0xE0, 0x0000);

    /* Ensure internal PHY is powered on, advertises 10/100/(1000) & restarts Auto-Negotiation */
    r8_phy_write(0x04, 0x01E1U); /* ANAR: 100FD/100HD/10FD/10HD + 802.3 */
    if (g_dev_id != 0x8136U) {
        r8_phy_write(0x09, 0x0300U); /* GBCR: 1000BASE-T FD & HD */
    }
    r8_phy_write(0x00, 0x1200U); /* BMCR: Auto-Neg Enable + Restart */
    timer_sleep_ms(15);
    (void)r8_phy_read(0x01); /* First read clears latch-low Link bit */
    g_last_bmsr = r8_phy_read(0x01);

    /* Init RX & TX descriptor rings */
    memset((void *)g_rx_desc, 0, sizeof(g_rx_desc));
    memset((void *)g_tx_desc, 0, sizeof(g_tx_desc));
    arm_rx_ring();

    /* Accept all multicast/broadcast hashes and configure DMA base registers */
    r8_write32(0x08, 0xFFFFFFFFU); /* MAR0 */
    r8_write32(0x0C, 0xFFFFFFFFU); /* MAR4 */
    r8_write16(0xDA, 1536);        /* RMS: RX max size */
    r8_write8(0xEC, 0x3B);         /* MTPS: TX max size */
    r8_write32(0xE4, (uint32_t)(uintptr_t)g_rx_desc);
    r8_write32(0xE8, 0U);
    r8_write32(0x20, (uint32_t)(uintptr_t)g_tx_desc);
    r8_write32(0x24, 0U);
    r8_write32(0x28, 0U);          /* THPDS lo */
    r8_write32(0x2C, 0U);          /* THPDS hi */
    r8_write32(0x4C, 0U);          /* MPC: clear missed packet counter */

    r8_write16(0x3C, 0x0000);      /* Poll mode (mask IRQs) */
    r8_write16(0x3E, 0xFFFF);      /* Ack pending interrupts */

    /* Enable TX + RX BEFORE writing RCR/TCR (Realtek RTL8101E/8168 silicon order) */
    r8_write8(0x37, 0x0C);
    r8_write32(0x44, 0x0000E70EU); /* RCR: accept broadcast/multicast/phys + no threshold stall */
    r8_write32(0x40, 0x03000700U); /* TCR: standard IFG + max DMA burst */
    r8_write8(0x50, 0x00);         /* Lock config registers */
    (void)r8_read8(0x37);

    g_rx_idx = 0;
    g_tx_idx = 0;
    g_present = true;
    return true;
}

bool rtl8169_is_present(void) { return g_present; }

bool rtl8169_link_up(void) {
    if (!g_present) return false;
    if ((r8_read8(0x6C) & 0x02U) != 0U) return true;
    (void)r8_phy_read(0x01); /* Clear latch-low status bit */
    uint16_t bmsr = r8_phy_read(0x01);
    if (bmsr != 0xFFFFU) {
        g_last_bmsr = bmsr;
        if ((bmsr & 0x0004U) != 0U) return true;
    }
    return false;
}

void rtl8169_get_mac(uint8_t out_mac[6]) { memcpy(out_mac, g_mac, 6); }

bool rtl8169_send(const uint8_t *frame, uint16_t len) {
    if (!g_present || len == 0 || len > 1514) return false;
    r8169_desc_t *d = &g_tx_desc[g_tx_idx];
    for (int w = 0; w < 200 && (d->command & DESC_OWN); w++) {
        cpu_pause();
    }
    if (d->command & DESC_OWN) return false;
    uint16_t pad = (len < 60) ? 60 : len;
    memcpy(g_tx_buf[g_tx_idx], frame, len);
    if (pad > len) memset(g_tx_buf[g_tx_idx] + len, 0, (size_t)(pad - len));

    d->addr_lo = (uint32_t)(uintptr_t)g_tx_buf[g_tx_idx];
    d->addr_hi = 0U;
    d->vlan = 0U;
    __asm__ volatile("" ::: "memory");
    d->command = DESC_OWN | DESC_FS | DESC_LS | ((g_tx_idx == NUM_TX_DESC - 1) ? DESC_EOR : 0U) | pad;
    __asm__ volatile("" ::: "memory");
    r8_write8(0x38, 0x40); /* Notify normal priority TX poll */
    (void)r8_read8(0x37);  /* Flush PCIe posted write */
    g_tx_idx = (g_tx_idx + 1U) % NUM_TX_DESC;
    g_tx_pkts++;
    g_tx_bytes += pad;
    return true;
}

void rtl8169_poll(void) {
    if (!g_present) return;
    uint16_t isr = r8_read16(0x3E);
    if (isr) {
        g_last_isr = isr;
        r8_write16(0x3E, isr);
    }

    int guard = NUM_RX_DESC;
    while (guard-- > 0) {
        r8169_desc_t *d = &g_rx_desc[g_rx_idx];
        __asm__ volatile("" ::: "memory");
        uint32_t cmd = d->command;
        if (cmd & DESC_OWN) break;
        uint16_t len = (uint16_t)(cmd & 0x3FFFU);
        if ((cmd & (DESC_FS | DESC_LS)) == (DESC_FS | DESC_LS) &&
            (cmd & DESC_RES) == 0U && len >= 18U && len <= 1522U) {
            uint16_t flen = (uint16_t)(len - 4U);
            g_rx_pkts++;
            g_rx_bytes += flen;
            if (g_rx_cb) g_rx_cb(g_rx_buf[g_rx_idx], flen);
        }
        d->addr_lo = (uint32_t)(uintptr_t)g_rx_buf[g_rx_idx];
        d->addr_hi = 0U;
        d->vlan = 0U;
        __asm__ volatile("" ::: "memory");
        d->command = DESC_OWN | 1536U | ((g_rx_idx == NUM_RX_DESC - 1) ? DESC_EOR : 0U);
        g_rx_idx = (g_rx_idx + 1U) % NUM_RX_DESC;
    }

    if (isr & (0x0010U | 0x0040U)) { /* RDU or RX FIFO overflow: resync hardware RDSAR cleanly */
        r8_write8(0x37, 0x04); /* Pause RX while reloading RDSAR */
        arm_rx_ring();
        r8_write32(0xE4, (uint32_t)(uintptr_t)g_rx_desc);
        r8_write32(0xE8, 0U);
        g_rx_idx = 0;
        r8_write8(0x37, 0x0C);
        r8_write32(0x44, 0x0000E70EU);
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

void rtl8169_get_debug(uint8_t *out_phy, uint16_t *out_bmsr, uint16_t *out_isr, uint8_t *out_mode) {
    if (out_phy)  *out_phy  = g_present ? r8_read8(0x6C) : 0U;
    if (out_bmsr) *out_bmsr = g_last_bmsr;
    if (out_isr)  *out_isr  = g_last_isr;
    if (out_mode) *out_mode = g_present ? (g_use_mmio ? 1U : 2U) : 0U;
}
