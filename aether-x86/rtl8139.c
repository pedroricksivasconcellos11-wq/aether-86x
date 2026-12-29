/*
 * Aether-x86 OS v2.0 - Realtek RTL8139 Bare-Metal PCI Ethernet Driver
 * 100% Original Implementation. Zero external libraries.
 */
#include "rtl8139.h"
#include "pci.h"
#include "io.h"
#include "string.h"
#include "timer.h"

/* RTL8139 Register Offsets */
#define REG_IDR0      0x00
#define REG_TSD0      0x10
#define REG_TSAD0     0x20
#define REG_RBSTART   0x30
#define REG_CMD       0x37
#define REG_CAPR      0x38
#define REG_IMR       0x3C
#define REG_ISR       0x3E
#define REG_TCR       0x40
#define REG_RCR       0x44
#define REG_CONFIG1   0x52
#define REG_MSR       0x58
#define REG_BMSR      0x64

#define RX_BUF_SIZE   (8192 + 16 + 1500)
#define TX_BUF_SIZE   1536

static bool     g_present = false;
static uint16_t g_io_base = 0;
static uint8_t  g_mac[6];
static uint32_t g_rx_pos = 0;
static uint8_t  g_tx_cur = 0;
static net_rx_callback_t g_rx_cb = NULL;

static uint32_t g_tx_pkts = 0;
static uint32_t g_rx_pkts = 0;
static uint32_t g_tx_bytes = 0;
static uint32_t g_rx_bytes = 0;

/* DMA buffers statically placed in low kernel .bss (< 16 MB) */
static ALIGNED(16) uint8_t g_rx_buf[RX_BUF_SIZE];
static ALIGNED(16) uint8_t g_tx_buf[4][TX_BUF_SIZE];

bool rtl8139_init(net_rx_callback_t rx_cb) {
    g_present = false;
    g_rx_cb = rx_cb;

    const pci_device_t *dev = pci_find_device(0x10EC, 0x8139);
    if (!dev) return false;

    uint32_t bar0 = dev->bar[0];
    if (!(bar0 & 0x1U)) return false;
    g_io_base = (uint16_t)(bar0 & 0xFFFCU);

    pci_enable_bus_master(dev);

    /* Power on RTL8139 */
    outb((uint16_t)(g_io_base + REG_CONFIG1), 0x00);

    /* Software Reset */
    outb((uint16_t)(g_io_base + REG_CMD), 0x10);
    for (int i = 0; i < 10000; i++) {
        if ((inb((uint16_t)(g_io_base + REG_CMD)) & 0x10) == 0) break;
        cpu_pause();
    }

    /* Read real hardware MAC address */
    for (int i = 0; i < 6; i++) {
        g_mac[i] = inb((uint16_t)(g_io_base + REG_IDR0 + i));
    }

    /* Zero buffers and set RX ring buffer base */
    memset(g_rx_buf, 0, sizeof(g_rx_buf));
    memset(g_tx_buf, 0, sizeof(g_tx_buf));
    outl((uint16_t)(g_io_base + REG_RBSTART), (uint32_t)(uintptr_t)g_rx_buf);

    /* Enable RX/TX interrupt status bits (we poll cleanly so shared PCI IRQs never hang) */
    outw((uint16_t)(g_io_base + REG_IMR), 0x0000);
    outw((uint16_t)(g_io_base + REG_ISR), 0xFFFF);

    /* RCR: AB (broadcast) | AM (multicast) | APM (physical match) | WRAP (bit 7) */
    outl((uint16_t)(g_io_base + REG_RCR), 0x0000008E);
    /* TCR: standard IFG + max DMA burst 1024 */
    outl((uint16_t)(g_io_base + REG_TCR), 0x03000600);

    /* Enable Receiver & Transmitter */
    outb((uint16_t)(g_io_base + REG_CMD), 0x0C);

    g_rx_pos = 0;
    g_tx_cur = 0;
    g_present = true;
    return true;
}

bool rtl8139_is_present(void) {
    return g_present;
}

bool rtl8139_link_up(void) {
    if (!g_present) return false;
    uint16_t bmsr = inw((uint16_t)(g_io_base + REG_BMSR));
    if (bmsr != 0xFFFF && (bmsr & 0x0004)) return true;
    /* Fallback: some QEMU revisions leave MSR bit 2 active-low LINKB */
    uint8_t msr = inb((uint16_t)(g_io_base + REG_MSR));
    return (msr & 0x04) == 0;
}

void rtl8139_get_mac(uint8_t out_mac[6]) {
    memcpy(out_mac, g_mac, 6);
}

bool rtl8139_send(const uint8_t *frame, uint16_t len) {
    if (!g_present || len == 0 || len > 1514) return false;

    uint8_t idx = g_tx_cur;
    uint32_t tsd = inl((uint16_t)(g_io_base + REG_TSD0 + idx * 4));
    /* Bit 13 (OWN=1) means NIC finished previous TX or descriptor is free */
    if ((tsd & (1U << 13)) == 0 && (tsd & 0x1FFFU) != 0) {
        return false;
    }
    uint16_t pad_len = (len < 60) ? 60 : len;

    memcpy(g_tx_buf[idx], frame, len);
    if (pad_len > len) {
        memset(g_tx_buf[idx] + len, 0, (size_t)(pad_len - len));
    }

    outl((uint16_t)(g_io_base + REG_TSAD0 + idx * 4), (uint32_t)(uintptr_t)g_tx_buf[idx]);
    outl((uint16_t)(g_io_base + REG_TSD0 + idx * 4), (uint32_t)pad_len);

    g_tx_cur = (uint8_t)((g_tx_cur + 1) & 3);
    g_tx_pkts++;
    g_tx_bytes += pad_len;
    return true;
}

static void rtl8139_rx_recover(void) {
    outb((uint16_t)(g_io_base + REG_CMD), 0x08); /* Disable RX, keep TX */
    g_rx_pos = 0;
    outl((uint16_t)(g_io_base + REG_RBSTART), (uint32_t)(uintptr_t)g_rx_buf);
    outw((uint16_t)(g_io_base + REG_CAPR), 0xFFF0);
    outw((uint16_t)(g_io_base + REG_ISR), 0x0050); /* Clear RXOVW/FOVW */
    outb((uint16_t)(g_io_base + REG_CMD), 0x0C); /* Re-enable RX + TX */
}

void rtl8139_poll(void) {
    if (!g_present) return;

    /* Acknowledge any pending ISR status */
    uint16_t status = inw((uint16_t)(g_io_base + REG_ISR));
    if (status) {
        outw((uint16_t)(g_io_base + REG_ISR), status);
        if (status & 0x0050) { /* RXOVW or FIFO Overflow on busy real routers */
            rtl8139_rx_recover();
            return;
        }
    }

    /* Drain RX buffer while BUFE (Buffer Empty, bit 0) is 0; cap burst so mouse stays smooth */
    int guard = 6;
    while ((inb((uint16_t)(g_io_base + REG_CMD)) & 0x01) == 0 && guard-- > 0) {
        uint16_t *hdr = (uint16_t *)(g_rx_buf + g_rx_pos);
        uint16_t rx_stat = hdr[0];
        uint16_t rx_len  = hdr[1]; /* Includes 4-byte Ethernet CRC */

        /* Guard against corrupt/zero-length headers that otherwise spin/corrupt CAPR */
        if (rx_len < 18 || rx_len > 1522 || (rx_stat & 0x003EU)) {
            if ((rx_stat & 0x0001) == 0 || rx_len == 0 || rx_len > 1522) {
                rtl8139_rx_recover();
                break;
            }
        } else if (rx_stat & 0x0001) {
            uint16_t frame_len = (uint16_t)(rx_len - 4);
            const uint8_t *frame = g_rx_buf + g_rx_pos + 4;
            g_rx_pkts++;
            g_rx_bytes += frame_len;
            if (g_rx_cb) g_rx_cb(frame, frame_len);
        }

        /* Advance pointer aligned to 4 bytes */
        g_rx_pos = (g_rx_pos + rx_len + 4 + 3) & ~3U;
        if (g_rx_pos >= 8192) g_rx_pos %= 8192;

        outw((uint16_t)(g_io_base + REG_CAPR), (uint16_t)(g_rx_pos - 16));
    }
}

void rtl8139_stop(void) {
    if (!g_present) return;
    outw((uint16_t)(g_io_base + REG_IMR), 0x0000);
    outb((uint16_t)(g_io_base + REG_CMD), 0x00);
    outw((uint16_t)(g_io_base + REG_ISR), 0xFFFF);
    g_present = false;
}

void rtl8139_get_stats(uint32_t *tx_pkts, uint32_t *rx_pkts, uint32_t *tx_bytes, uint32_t *rx_bytes, uint16_t *io_base) {
    if (tx_pkts)  *tx_pkts  = g_tx_pkts;
    if (rx_pkts)  *rx_pkts  = g_rx_pkts;
    if (tx_bytes) *tx_bytes = g_tx_bytes;
    if (rx_bytes) *rx_bytes = g_rx_bytes;
    if (io_base)  *io_base  = g_io_base;
}
