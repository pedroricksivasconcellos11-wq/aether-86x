/*
 * Aether-x86 OS - Phase 10 PCI Wi-Fi Hardware Probe & Atheros AR5xxx Bring-Up
 *
 * Safely maps BAR0 MMIO via paging_map_mmio() before register access,
 * wakes Atheros AR5xxx/AR2425 (168c:001c - Compaq Presario C700) from sleep,
 * reads real chip revision (AR5K_SREV 0x4020) and hardware MAC (AR5K_STA_ID0/1).
 *
 * Note: Full 802.11g/n RX/TX DMA + WPA2-PSK association requires the full
 * Linux ath5k/b43/rtw88 driver stack (included in the Aether Linux + Wine kit).
 */
#include "wifi_pci.h"
#include "pci.h"
#include "paging.h"
#include "io.h"
#include "libc_shim.h"
#include "vga.h"

#define WIFI_PCI_MAX 4

/* Atheros AR5212/AR2425 (ath5k) MMIO register offsets */
#define AR5K_SLEEP_CTL   0x4004U
#define AR5K_SLE_ALLOW   0x00030000U
#define AR5K_SREV        0x4020U
#define AR5K_STA_ID0     0x8000U
#define AR5K_STA_ID1     0x8004U

static wifi_pci_info_t g_wifi_devs[WIFI_PCI_MAX];
static int             g_wifi_count = 0;

static const char *lookup_vendor(uint16_t vid) {
    switch (vid) {
        case 0x168CU: return "Atheros/Qualcomm";
        case 0x14E4U: return "Broadcom";
        case 0x8086U: return "Intel";
        case 0x10ECU: return "Realtek";
        case 0x1814U: return "Ralink";
        case 0x14C3U: return "MediaTek";
        case 0x11ABU: return "Marvell";
        default:      return "Generico";
    }
}

static const char *lookup_family(uint16_t vid, uint16_t did) {
    if (vid == 0x168CU) {
        if (did == 0x0013U || did == 0x001AU || did == 0x001BU || did == 0x001CU)
            return "AR5xxx / AR2425 (ath5k 802.11b/g)";
        if (did == 0x0023U || did == 0x0024U || did == 0x002AU || did == 0x002BU ||
            did == 0x002EU || did == 0x0032U || did == 0x0034U)
            return "AR9xxx / ath9k (802.11n)";
        return "Atheros Wireless (ath)";
    }
    if (vid == 0x14E4U) {
        if (did == 0x4311U || did == 0x4312U || did == 0x4315U || did == 0x4318U ||
            did == 0x4320U || did == 0x4324U || did == 0x4328U || did == 0x432BU)
            return "BCM43xx / b43 (802.11b/g/n)";
        return "Broadcom Wireless";
    }
    if (vid == 0x8086U) {
        if (did == 0x4222U || did == 0x4227U) return "PRO/Wireless 3945ABG (iwl3945)";
        if (did == 0x4229U || did == 0x4230U) return "Wireless WiFi Link 4965AGN (iwl4965)";
        return "Intel Wireless (iwlwifi)";
    }
    if (vid == 0x10ECU) {
        if (did == 0x8185U || did == 0x8199U) return "RTL818x (802.11b/g)";
        if (did == 0x8172U || did == 0x8176U || did == 0x8178U) return "RTL8192CE (802.11n)";
        if (did == 0xB821U || did == 0xC821U) return "RTL8821CE / rtw88 (802.11ac)";
        return "Realtek PCIe Wireless";
    }
    if (vid == 0x1814U) return "Ralink RT2xxx/RT3xxx (rt2800pci)";
    if (vid == 0x14C3U) return "MediaTek MT76xx";
    return "Adaptador Wi-Fi PCI (02:80)";
}

static bool wifi_pci_link_up(void) {
    return false;
}

static void wifi_pci_get_mac(uint8_t out[6]) {
    if (!out) return;
    if (g_wifi_count > 0 && g_wifi_devs[0].mac_valid) {
        for (int i = 0; i < 6; i++) out[i] = g_wifi_devs[0].mac[i];
        return;
    }
    for (int i = 0; i < 6; i++) out[i] = 0;
}

static bool wifi_pci_send_eth(const uint8_t *frame, uint16_t len) {
    (void)frame;
    (void)len;
    return false;
}

static void wifi_pci_poll(void) {
}

static void wifi_pci_stop(void) {
}

static const wifi_radio_ops_t g_wifi_pci_ops = {
    .name     = "wifi-pci-ath5k-probe",
    .link_up  = wifi_pci_link_up,
    .get_mac  = wifi_pci_get_mac,
    .send_eth = wifi_pci_send_eth,
    .poll     = wifi_pci_poll,
    .stop     = wifi_pci_stop,
};

static bool mac_looks_valid(const uint8_t mac[6]) {
    bool all0 = true, allf = true;
    for (int i = 0; i < 6; i++) {
        if (mac[i] != 0x00U) all0 = false;
        if (mac[i] != 0xFFU) allf = false;
    }
    return !all0 && !allf;
}

void wifi_pci_scan(void) {
    g_wifi_count = 0;
    int n = pci_get_count();
    for (int i = 0; i < n && g_wifi_count < WIFI_PCI_MAX; i++) {
        const pci_device_t *d = pci_get_device(i);
        if (!d) continue;
        /* PCI Class 0x02 (Network), Subclass 0x80 (Other/Wireless) or Class 0x0D (Wireless) */
        if (!((d->class_code == 0x02U && d->subclass == 0x80U) || d->class_code == 0x0DU)) {
            continue;
        }
        wifi_pci_info_t *w = &g_wifi_devs[g_wifi_count++];
        w->present     = true;
        w->bus         = d->bus;
        w->slot        = d->slot;
        w->func        = d->func;
        w->vendor_id   = d->vendor_id;
        w->device_id   = d->device_id;
        w->irq_line    = d->irq_line;
        w->bar0_is_io  = (d->bar[0] & 0x1U) != 0U;
        w->bar0        = w->bar0_is_io ? (d->bar[0] & ~0x3U) : (d->bar[0] & ~0xFU);
        w->vendor_name = lookup_vendor(d->vendor_id);
        w->chip_family = lookup_family(d->vendor_id, d->device_id);
        w->reg0_sample = 0U;
        w->srev        = 0U;
        w->mac_valid   = false;
        for (int m = 0; m < 6; m++) w->mac[m] = 0;

        pci_wake_d0(d);
        pci_enable_bus_master(d);

        if (w->bar0 != 0U) {
            if (w->bar0_is_io && w->bar0 < 0xFFFFU) {
                w->reg0_sample = inl((uint16_t)w->bar0);
            } else if (!w->bar0_is_io && paging_map_mmio(w->bar0, 0x10000U)) {
                volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)w->bar0;
                w->reg0_sample = mmio[0];

                /* Atheros AR5xxx/AR2425 (ath5k) safe wake + SREV + MAC read */
                if (w->vendor_id == 0x168CU &&
                    (w->device_id == 0x0013U || w->device_id == 0x001AU ||
                     w->device_id == 0x001BU || w->device_id == 0x001CU ||
                     w->device_id == 0x0023U || w->device_id == 0x0024U)) {
                    uint32_t sleep = mmio[AR5K_SLEEP_CTL / 4U];
                    if (sleep != 0xFFFFFFFFU) {
                        mmio[AR5K_SLEEP_CTL / 4U] = sleep & ~AR5K_SLE_ALLOW;
                        for (volatile int dly = 0; dly < 2000; dly++) { }
                    }
                    uint32_t srev = mmio[AR5K_SREV / 4U];
                    if (srev != 0xFFFFFFFFU) w->srev = srev;

                    uint32_t id0 = mmio[AR5K_STA_ID0 / 4U];
                    uint32_t id1 = mmio[AR5K_STA_ID1 / 4U];
                    if (id0 != 0xFFFFFFFFU && id1 != 0xFFFFFFFFU) {
                        uint8_t cand[6];
                        cand[0] = (uint8_t)(id0 & 0xFFU);
                        cand[1] = (uint8_t)((id0 >> 8) & 0xFFU);
                        cand[2] = (uint8_t)((id0 >> 16) & 0xFFU);
                        cand[3] = (uint8_t)((id0 >> 24) & 0xFFU);
                        cand[4] = (uint8_t)(id1 & 0xFFU);
                        cand[5] = (uint8_t)((id1 >> 8) & 0xFFU);
                        if (mac_looks_valid(cand)) {
                            for (int k = 0; k < 6; k++) w->mac[k] = cand[k];
                            w->mac_valid = true;
                        }
                    }
                }
            }
        }
        if (w->mac_valid) {
            w->driver_status = "AR5xxx acordado (SREV/MAC OK); p/ associar WPA2 use Aether Linux+Wine";
        } else {
            w->driver_status = "BAR0/D0 OK (falta RX/TX DMA 802.11 -> use Aether Linux+Wine ou USB)";
        }
    }
}

int wifi_pci_count(void) {
    return g_wifi_count;
}

const wifi_pci_info_t *wifi_pci_get(int idx) {
    if (idx < 0 || idx >= g_wifi_count) return NULL;
    return &g_wifi_devs[idx];
}

const wifi_radio_ops_t *wifi_pci_get_ops(void) {
    return &g_wifi_pci_ops;
}

void wifi_pci_print(void) {
    wifi_pci_scan();
    vga_puts_color("=== DRIVER / PROBE WI-FI PCI (CLASS 0x02:0x80) ===\n", VGA_LIGHT_CYAN);
    if (g_wifi_count == 0) {
        vga_puts("Nenhuma placa Wi-Fi PCI/PCIe detectada neste hardware.\n");
        vga_puts("Nota: Drivers Wi-Fi USB ativos -> RTL8811CU/8821CU e ZT9101/S9101.\n");
        return;
    }
    char line[120];
    for (int i = 0; i < g_wifi_count; i++) {
        const wifi_pci_info_t *w = &g_wifi_devs[i];
        aether_snprintf(line, sizeof(line),
            "[%d] %02X:%02X.%X  %04X:%04X  %s - %s\n",
            i, w->bus, w->slot, w->func,
            w->vendor_id, w->device_id,
            w->vendor_name, w->chip_family);
        vga_puts_color(line, VGA_LIGHT_GREEN);
        aether_snprintf(line, sizeof(line),
            "    BAR0=%s 0x%08X | IRQ=%u | REG0=0x%08X | SREV=0x%08X\n",
            w->bar0_is_io ? "IO" : "MMIO",
            w->bar0, w->irq_line, w->reg0_sample, w->srev);
        vga_puts(line);
        if (w->mac_valid) {
            aether_snprintf(line, sizeof(line),
                "    MAC HW: %02X:%02X:%02X:%02X:%02X:%02X\n",
                w->mac[0], w->mac[1], w->mac[2], w->mac[3], w->mac[4], w->mac[5]);
            vga_puts_color(line, VGA_LIGHT_GREEN);
        }
        aether_snprintf(line, sizeof(line), "    Status: %s\n", w->driver_status);
        vga_puts_color(line, VGA_YELLOW);
    }
}
