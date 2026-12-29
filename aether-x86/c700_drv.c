/*
 * Aether-x86 OS v3.12 - Compaq Presario C700 Complete Notebook Hardware Suite
 * Real bare-metal x86 drivers + unified Device Manager window (WIN_DEVMGR).
 */
#include "c700_drv.h"
#include "pci.h"
#include "paging.h"
#include "io.h"
#include "string.h"
#include "vga.h"
#include "gfx.h"
#include "timer.h"
#include "ata.h"
#include "hda.h"
#include "net.h"
#include "usb_net.h"
#include "cpu.h"
#include "keyboard.h"
#include "touch.h"

static c700_hw_t g_hw;
static int g_dm_tab = 0; /* 0=Resumo, 1=PCI/USB, 2=Energia/DVD, 3=Rede/WiFi */

static uint32_t rd32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd16_le(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

/* -------------------------------------------------------------------------- */
/* 1. ACPI RSDP / RSDT / FADT Parser & Real Hardware S5 Poweroff              */
/* -------------------------------------------------------------------------- */
static bool acpi_checksum_ok(const uint8_t *p, uint32_t len) {
    uint8_t sum = 0;
    for (uint32_t i = 0; i < len; i++) sum = (uint8_t)(sum + p[i]);
    return sum == 0;
}

static const uint8_t *acpi_scan_rsdp(uint32_t start, uint32_t len) {
    for (uint32_t off = 0; off + 20 <= len; off += 16) {
        const uint8_t *p = (const uint8_t *)(uintptr_t)(start + off);
        if (memcmp(p, "RSD PTR ", 8) == 0 && acpi_checksum_ok(p, 20)) {
            return p;
        }
    }
    return NULL;
}

static void acpi_parse_fadt(const uint8_t *fadt) {
    uint32_t len = rd32_le(fadt + 4);
    if (len < 116) return;
    if (!acpi_checksum_ok(fadt, len)) return;

    g_hw.smi_cmd     = rd32_le(fadt + 48);
    g_hw.acpi_enable = fadt[52];
    g_hw.pm1a_cnt    = rd32_le(fadt + 64);
    g_hw.pm1b_cnt    = rd32_le(fadt + 68);
    g_hw.pm_tmr      = rd32_le(fadt + 76);
    g_hw.acpi_sci_irq = rd16_le(fadt + 46);
    g_hw.slp_typa    = 0x05U;
    g_hw.slp_typb    = 0x05U;

    /* Find S5 sleep type inside DSDT _S5_ object if mapped safely */
    uint32_t dsdt_addr = rd32_le(fadt + 40);
    if (dsdt_addr >= 0x00010000U && dsdt_addr < 0xFFF00000U) {
        bool ok = true;
        if (paging_is_enabled() && dsdt_addr >= 0x00100000U) {
            ok = paging_map_mmio(dsdt_addr, 0x1000U);
        }
        if (ok) {
            const uint8_t *dsdt = (const uint8_t *)(uintptr_t)dsdt_addr;
            if (memcmp(dsdt, "DSDT", 4) == 0) {
                uint32_t dlen = rd32_le(dsdt + 4);
                if (dlen > 0x10000U) dlen = 0x10000U;
                if (paging_is_enabled() && dsdt_addr >= 0x00100000U && dlen > 0x1000U) {
                    (void)paging_map_mmio(dsdt_addr, dlen);
                }
                for (uint32_t i = 36; i + 8 < dlen; i++) {
                    if (memcmp(dsdt + i, "_S5_", 4) == 0) {
                        const uint8_t *s = dsdt + i + 4;
                        if (s[0] == 0x12U) { /* PackageOp */
                            s += 2; /* Skip pkg length (simple 1-byte) */
                            if (*s == 0x04U || *s == 0x02U || *s == 0x03U) s++;
                            if (*s == 0x0AU) { g_hw.slp_typa = s[1]; s += 2; }
                            else if (*s <= 0x07U) { g_hw.slp_typa = *s; s++; }
                            if (*s == 0x0AU) { g_hw.slp_typb = s[1]; }
                            else if (*s <= 0x07U) { g_hw.slp_typb = *s; }
                        }
                        break;
                    }
                }
            }
        }
    }
}

static void acpi_handle_table(uint32_t tbl_addr) {
    if (tbl_addr < 0x00010000U || tbl_addr >= 0xFFF00000U) return;
    if (paging_is_enabled() && tbl_addr >= 0x00100000U) {
        if (!paging_map_mmio(tbl_addr, 0x1000U)) return;
    }
    const uint8_t *tbl = (const uint8_t *)(uintptr_t)tbl_addr;
    if (memcmp(tbl, "FACP", 4) == 0) acpi_parse_fadt(tbl);
    else if (memcmp(tbl, "MCFG", 4) == 0) g_hw.has_mcfg = true;
    else if (memcmp(tbl, "APIC", 4) == 0) g_hw.has_apic = true;
    else if (memcmp(tbl, "HPET", 4) == 0) g_hw.has_hpet = true;
}

static void acpi_init(void) {
    const uint8_t *rsdp = NULL;

    /* 1. Prefer UEFI RSDP handoff at 0x0920 ("UEFI", rsdp_phys, uefi_arch) */
    uintptr_t uefi_ptr = 0x0920U;
    __asm__ volatile("" : "+r"(uefi_ptr));
    uint32_t u_magic = *(volatile uint32_t *)uefi_ptr;
    uint32_t u_rsdp  = *(volatile uint32_t *)(uefi_ptr + 4U);
    uint32_t u_arch  = *(volatile uint32_t *)(uefi_ptr + 8U);
    uintptr_t drv_ptr = 0x04F8U;
    __asm__ volatile("" : "+r"(drv_ptr));
    if (*(volatile uint8_t *)drv_ptr == 0xFEU || u_magic == 0x55454649U) {
        g_hw.uefi_boot = true;
        g_hw.uefi_arch = (u_arch == 64U || u_arch == 32U) ? (uint8_t)u_arch : 32U;
    }
    if (u_magic == 0x55454649U && u_rsdp >= 0x00010000U && u_rsdp < 0xFFF00000U) {
        if (!paging_is_enabled() || u_rsdp < 0x00100000U || paging_map_mmio(u_rsdp, 0x1000U)) {
            const uint8_t *cand = (const uint8_t *)(uintptr_t)u_rsdp;
            if (memcmp(cand, "RSD PTR ", 8) == 0 && acpi_checksum_ok(cand, 20)) {
                rsdp = cand;
            }
        }
    }

    /* 2. Legacy BIOS EBDA / 0xE0000..0xFFFFF scan fallback */
    if (!rsdp && !g_hw.uefi_boot) {
        uintptr_t ebda_ptr = 0x040EU;
        __asm__ volatile("" : "+r"(ebda_ptr));
        uint16_t ebda_seg = *(volatile uint16_t *)ebda_ptr;
        if (ebda_seg >= 0x8000U && ebda_seg < 0xA000U) {
            rsdp = acpi_scan_rsdp((uint32_t)ebda_seg << 4, 1024U);
        }
        if (!rsdp) rsdp = acpi_scan_rsdp(0x000E0000U, 0x00020000U);
    }
    if (!rsdp) return;

    g_hw.acpi_ok = true;
    g_hw.acpi_rev = rsdp[15];
    memcpy(g_hw.oem_id, rsdp + 9, 6);
    g_hw.oem_id[6] = '\0';

    uint32_t rsdt_addr = rd32_le(rsdp + 16);
    if (rsdt_addr >= 0x00010000U && rsdt_addr < 0xFFF00000U) {
        if (!paging_is_enabled() || rsdt_addr < 0x00100000U || paging_map_mmio(rsdt_addr, 0x2000U)) {
            const uint8_t *rsdt = (const uint8_t *)(uintptr_t)rsdt_addr;
            if (memcmp(rsdt, "RSDT", 4) == 0) {
                uint32_t len = rd32_le(rsdt + 4);
                if (len >= 36 && len <= 0x2000U) {
                    uint32_t n = (len - 36U) / 4U;
                    for (uint32_t i = 0; i < n && i < 32U; i++) {
                        acpi_handle_table(rd32_le(rsdt + 36U + i * 4U));
                    }
                }
            }
        }
    }

    /* ACPI 2.0+ XSDT fallback when RSDT is omitted or FADT wasn't in RSDT */
    if (g_hw.acpi_rev >= 2U && g_hw.pm1a_cnt == 0U) {
        uint32_t xsdt_lo = rd32_le(rsdp + 24);
        uint32_t xsdt_hi = rd32_le(rsdp + 28);
        if (xsdt_hi == 0U && xsdt_lo >= 0x00010000U && xsdt_lo < 0xFFF00000U) {
            if (!paging_is_enabled() || xsdt_lo < 0x00100000U || paging_map_mmio(xsdt_lo, 0x2000U)) {
                const uint8_t *xsdt = (const uint8_t *)(uintptr_t)xsdt_lo;
                if (memcmp(xsdt, "XSDT", 4) == 0) {
                    uint32_t len = rd32_le(xsdt + 4);
                    if (len >= 36 && len <= 0x2000U) {
                        uint32_t n = (len - 36U) / 8U;
                        for (uint32_t i = 0; i < n && i < 32U; i++) {
                            if (rd32_le(xsdt + 36U + i * 8U + 4U) == 0U) {
                                acpi_handle_table(rd32_le(xsdt + 36U + i * 8U));
                            }
                        }
                    }
                }
            }
        }
    }
}

bool c700_acpi_poweroff(void) {
    if (!g_hw.acpi_ok || g_hw.pm1a_cnt == 0) return false;
    if (g_hw.smi_cmd != 0 && g_hw.acpi_enable != 0) {
        if ((inw((uint16_t)g_hw.pm1a_cnt) & 1U) == 0) {
            outb((uint16_t)g_hw.smi_cmd, g_hw.acpi_enable);
            for (int i = 0; i < 50; i++) {
                if (inw((uint16_t)g_hw.pm1a_cnt) & 1U) break;
                timer_sleep_ms(2);
            }
        }
    }
    uint16_t val_a = (uint16_t)(((uint16_t)g_hw.slp_typa << 10) | (1U << 13));
    outw((uint16_t)g_hw.pm1a_cnt, val_a);
    if (g_hw.pm1b_cnt != 0) {
        uint16_t val_b = (uint16_t)(((uint16_t)g_hw.slp_typb << 10) | (1U << 13));
        outw((uint16_t)g_hw.pm1b_cnt, val_b);
    }
    timer_sleep_ms(100);
    return true;
}

/* -------------------------------------------------------------------------- */
/* 2. Notebook Embedded Controller (0x62/0x66) Battery / AC Adapter           */
/* -------------------------------------------------------------------------- */
static bool ec_wait_ibf_clear(void) {
    for (int i = 0; i < 4000; i++) {
        uint8_t st = inb(0x66);
        if (st == 0xFFU) return false;
        if ((st & 0x02U) == 0) return true;
        cpu_pause();
    }
    return false;
}
static bool ec_wait_obf_set(void) {
    for (int i = 0; i < 4000; i++) {
        uint8_t st = inb(0x66);
        if (st == 0xFFU) return false;
        if (st & 0x01U) return true;
        cpu_pause();
    }
    return false;
}
static bool ec_read_byte(uint8_t reg, uint8_t *out) {
    if (!ec_wait_ibf_clear()) return false;
    outb(0x66, 0x80U); /* RD_EC */
    if (!ec_wait_ibf_clear()) return false;
    outb(0x62, reg);
    if (!ec_wait_obf_set()) return false;
    *out = inb(0x62);
    return true;
}

static void ec_probe_battery(void) {
    uint8_t st = inb(0x66);
    if (st == 0xFFU || st == 0x00U) {
        g_hw.ec_present = false;
        g_hw.ac_online = true;
        g_hw.batt_present = false;
        g_hw.batt_pct = 100;
        k_strcpy(g_hw.power_desc, "AC / Emulado (sem EC 0x66)");
        return;
    }
    uint8_t ac = 0, pct = 0;
    if (ec_read_byte(0xA3U, &ac) && ec_read_byte(0x88U, &pct)) {
        g_hw.ec_present = true;
        g_hw.ac_online = (ac & 1U) != 0;
        if (pct <= 100U) {
            g_hw.batt_present = true;
            g_hw.batt_pct = pct;
            k_strcpy(g_hw.power_desc, g_hw.ac_online ? "Tomada AC + Bateria" : "Usando Bateria");
        } else {
            g_hw.batt_present = false;
            g_hw.batt_pct = 0;
            k_strcpy(g_hw.power_desc, "EC Ativo (AC conectado)");
        }
    } else {
        g_hw.ec_present = false;
        g_hw.ac_online = true;
        g_hw.batt_present = false;
        k_strcpy(g_hw.power_desc, "AC / Desktop (EC sem resposta)");
    }
}

/* -------------------------------------------------------------------------- */
/* 3. CPU Digital Thermal Sensor (Intel MSR 0x19C + 0x1A2)                    */
/* -------------------------------------------------------------------------- */
static void thermal_probe(void) {
    g_hw.dts_ok = false;
    uint32_t max_leaf = 0, b = 0, c = 0, d = 0;
    cpu_cpuid(0, &max_leaf, &b, &c, &d);
    if (max_leaf < 6U) return;
    /* Only Intel AuthenticIntel for MSR 0x19C */
    if (b != 0x756E6547U) return;
    uint32_t a6 = 0;
    cpu_cpuid(6, &a6, &b, &c, &d);
    if ((a6 & 1U) == 0) return;

    uint32_t lo = 0, hi = 0;
    cpu_rdmsr(0x19CU, &lo, &hi); /* IA32_THERM_STATUS */
    if ((lo & (1U << 31)) == 0) return; /* Reading valid bit */
    int delta = (int)((lo >> 16) & 0x7FU);
    int tjmax = 100; /* Safe default for Pentium Dual-Core / Core 2 Merom (Presario C700) */
    uint32_t sig = 0;
    cpu_cpuid(1, &sig, &b, &c, &d);
    uint8_t model = (uint8_t)(((sig >> 4) & 0x0FU) | ((sig >> 12) & 0xF0U));
    if (model >= 0x1AU) {
        cpu_rdmsr(0x1A2U, &lo, &hi);
        int t = (int)((lo >> 16) & 0xFFU);
        if (t >= 70 && t <= 115) tjmax = t;
    }
    g_hw.tjmax_c = tjmax;
    g_hw.cpu_temp_c = tjmax - delta;
    if (g_hw.cpu_temp_c < 0) g_hw.cpu_temp_c = 0;
    g_hw.dts_ok = true;
}

/* -------------------------------------------------------------------------- */
/* 4. Intel ICH8M SMBus (8086:283E) Safe Probe                                */
/* -------------------------------------------------------------------------- */
static bool smbus_quick_probe(uint16_t io, uint8_t addr7) {
    outb(io, 0xFEU); /* Clear HST_STS */
    for (int i = 0; i < 400; i++) {
        if ((inb(io) & 0x01U) == 0) break;
        io_wait();
    }
    outb((uint16_t)(io + 4U), (uint8_t)((addr7 << 1) | 1U)); /* Read */
    outb((uint16_t)(io + 3U), 0x00U); /* Byte offset 0 */
    outb((uint16_t)(io + 2U), 0x48U); /* Byte Data + START */
    for (int i = 0; i < 2000; i++) {
        uint8_t st = inb(io);
        if (st & 0x1CU) { outb(io, 0xFEU); return false; } /* Error/DevErr */
        if (st & 0x02U) { outb(io, 0xFEU); return true; }  /* INTR = ACK */
        io_wait();
    }
    outb(io, 0xFEU);
    return false;
}

static void smbus_probe(const pci_device_t *dev) {
    uint32_t bar4 = dev->bar[4];
    if ((bar4 & 1U) == 0) return;
    uint16_t io = (uint16_t)(bar4 & 0xFFE0U);
    if (io == 0) return;
    /* Enable I/O space */
    uint16_t cmd = pci_cfg_read16(dev->bus, dev->slot, dev->func, 0x04);
    pci_cfg_write16(dev->bus, dev->slot, dev->func, 0x04, (uint16_t)(cmd | 0x01U));
    g_hw.smbus_ok = true;
    g_hw.smbus_io = io;
    g_hw.dimm_mask = 0;
    if (smbus_quick_probe(io, 0x50U)) g_hw.dimm_mask |= 0x01U;
    if (smbus_quick_probe(io, 0x51U)) g_hw.dimm_mask |= 0x02U;
    g_hw.smbus_therm = smbus_quick_probe(io, 0x4CU);
}

/* -------------------------------------------------------------------------- */
/* 5. Intel GMA X3100 LCD Backlight Driver (BLC_PWM_CTL 0x61254)              */
/* -------------------------------------------------------------------------- */
#define IGD_BLC_PWM_CTL  0x61254U

static void intel_gpu_probe(const pci_device_t *dev) {
    uint32_t bar0 = dev->bar[0] & ~0xFU;
    g_hw.gpu_intel_ok = true;
    g_hw.gpu_did = dev->device_id;
    g_hw.gpu_mmio = bar0;
    /* Only probe GMA X3100 / Gen4 BLC_PWM_CTL (0x61254) on matching GPUs (NOT Bay Trail 0x0F31!) */
    bool is_gma_x3100 = (dev->device_id == 0x2A02U || dev->device_id == 0x2A03U ||
                         dev->device_id == 0x2A12U || dev->device_id == 0x2A42U);
    if (!is_gma_x3100 || bar0 == 0 || !paging_is_enabled()) return;
    if (!paging_map_mmio(bar0 + 0x61000U, 0x2000U)) return;

    volatile uint32_t *blc = (volatile uint32_t *)(uintptr_t)(bar0 + IGD_BLC_PWM_CTL);
    uint32_t val = *blc;
    uint32_t max = (val >> 16) & 0xFFFFU;
    uint32_t cur = val & 0xFFFFU;
    if (max >= 16U && max <= 65535U) {
        g_hw.blc_max = max;
        g_hw.blc_cur = cur;
        g_hw.backlight_pct = (int)((cur * 100U) / max);
        if (g_hw.backlight_pct < 15) g_hw.backlight_pct = 15;
        if (g_hw.backlight_pct > 100) g_hw.backlight_pct = 100;
    }
}

int c700_get_backlight(void) {
    return g_hw.backlight_pct ? g_hw.backlight_pct : 100;
}

void c700_set_backlight(int pct) {
    if (pct < 15) pct = 15;
    if (pct > 100) pct = 100;
    g_hw.backlight_pct = pct;
    bool is_gma_x3100 = (g_hw.gpu_did == 0x2A02U || g_hw.gpu_did == 0x2A03U ||
                         g_hw.gpu_did == 0x2A12U || g_hw.gpu_did == 0x2A42U);
    if (g_hw.gpu_intel_ok && is_gma_x3100 && g_hw.gpu_mmio != 0 && g_hw.blc_max >= 16U) {
        volatile uint32_t *blc = (volatile uint32_t *)(uintptr_t)(g_hw.gpu_mmio + IGD_BLC_PWM_CTL);
        uint32_t duty = (g_hw.blc_max * (uint32_t)pct) / 100U;
        if (duty < 1U) duty = 1U;
        *blc = (g_hw.blc_max << 16) | (duty & 0xFFFFU);
    }
    char nb[8];
    k_utoa((uint32_t)pct, nb, 10);
    k_strcpy(g_hw.last_msg, g_hw.blc_max ? "Brilho LCD GMA X3100: " : "Brilho alvo (software): ");
    k_strcat(g_hw.last_msg, nb);
    k_strcat(g_hw.last_msg, "%");
}

/* -------------------------------------------------------------------------- */
/* 6. USB 1.1 UHCI / OHCI / xHCI Companion Controller Scanner                 */
/* -------------------------------------------------------------------------- */
static void uhci_probe(const pci_device_t *dev) {
    g_hw.uhci_count++;
    uint32_t bar4 = dev->bar[4];
    if ((bar4 & 1U) == 0) return;
    uint16_t io = (uint16_t)(bar4 & 0xFFE0U);
    if (io == 0) return;
    uint16_t p1 = inw((uint16_t)(io + 0x10U));
    uint16_t p2 = inw((uint16_t)(io + 0x12U));
    if (p1 != 0xFFFFU && (p1 & 1U)) g_hw.usb_ls_fs_devs++;
    if (p2 != 0xFFFFU && (p2 & 1U)) g_hw.usb_ls_fs_devs++;
}

/* -------------------------------------------------------------------------- */
/* 7. Ricoh / Generic SDHCI SD/MMC Card Reader (0x08/0x05)                    */
/* -------------------------------------------------------------------------- */
static void sdhci_probe(const pci_device_t *dev) {
    uint32_t bar0 = dev->bar[0] & ~0xFU;
    g_hw.sdhci_ok = true;
    g_hw.sdhci_vid = dev->vendor_id;
    g_hw.sdhci_did = dev->device_id;
    if (bar0 == 0) return;
    if (paging_is_enabled() && !paging_map_mmio(bar0, 0x1000U)) return;
    volatile uint8_t *m = (volatile uint8_t *)(uintptr_t)bar0;
    uint32_t pstate = *(volatile uint32_t *)(m + 0x24U);
    uint16_t hvn = *(volatile uint16_t *)(m + 0xFEU);
    g_hw.sdhci_ver = (uint8_t)(hvn & 0xFFU);
    g_hw.sd_card_in = (pstate & (1U << 16)) != 0;
    g_hw.sd_wp = (pstate & (1U << 19)) == 0; /* 0 = write protected */
}

/* -------------------------------------------------------------------------- */
/* 8. Atheros AR242x / Broadcom BCM43xx Wi-Fi Hardware & RF-Kill Probe        */
/* -------------------------------------------------------------------------- */
static void wifi_probe(const pci_device_t *dev) {
    g_hw.wifi_ok = true;
    g_hw.wifi_vid = dev->vendor_id;
    g_hw.wifi_did = dev->device_id;
    g_hw.wifi_rf_on = true;

    if (dev->vendor_id == 0x168CU) {
        k_strcpy(g_hw.wifi_name, "Atheros AR5007EG / AR242x");
    } else if (dev->vendor_id == 0x14E4U) {
        k_strcpy(g_hw.wifi_name, "Broadcom BCM4311 / BCM4312");
    } else {
        k_strcpy(g_hw.wifi_name, "Wi-Fi PCIe Generico");
    }

    uint32_t bar0 = dev->bar[0] & ~0xFU;
    if (bar0 == 0 || (dev->bar[0] & 1U)) return;
    pci_enable_bus_master(dev);
    if (paging_is_enabled() && !paging_map_mmio(bar0, 0x8000U)) return;
    volatile uint32_t *m = (volatile uint32_t *)(uintptr_t)bar0;

    if (dev->vendor_id == 0x168CU) {
        /* Wake AR2425/AR5007EG from sleep before reading SREV;
         * do NOT guess RF-kill from raw GPIO0 (Presario C700 polarity varies). */
        uint32_t sctl = m[0x4004U / 4U];
        if (sctl != 0xFFFFFFFFU) m[0x4004U / 4U] = sctl & ~0x00030000U;
        g_hw.wifi_chip_rev = m[0x4020U / 4U];
    } else if (dev->vendor_id == 0x14E4U) {
        g_hw.wifi_chip_rev = m[0x0000U];
    }
}

/* -------------------------------------------------------------------------- */
/* Master Scan / Refresh                                                      */
/* -------------------------------------------------------------------------- */
void c700_refresh(void) {
    int keep_bl = g_hw.backlight_pct ? g_hw.backlight_pct : 100;
    bool keep_acpi = g_hw.acpi_ok;
    c700_hw_t saved = g_hw;

    memset(&g_hw, 0, sizeof(g_hw));
    if (keep_acpi) g_hw = saved;
    g_hw.backlight_pct = keep_bl;
    g_hw.uhci_count = 0; g_hw.ohci_count = 0; g_hw.ehci_count = 0; g_hw.xhci_count = 0;
    g_hw.usb_ls_fs_devs = 0;
    g_hw.wifi_ok = false; g_hw.sdhci_ok = false; g_hw.fw_ok = false;
    g_hw.cardbus_ok = false; g_hw.ahci_ok = false; g_hw.smbus_ok = false;
    g_hw.gpu_intel_ok = false;
    g_hw.baytrail_soc = false; g_hw.is_tf74w = false; g_hw.sst_audio_ok = false;
    g_hw.i2c_count = 0; g_hw.sdio_count = 0;

    if (!keep_acpi) acpi_init();
    ec_probe_battery();
    thermal_probe();

    /* Detect Atom Z3735G / Bay Trail-T CPU signature (CCE TF74W) */
    const char *brand = cpu_get_info()->brand;
    if (k_strstr(brand, "Z3735") || k_strstr(brand, "Bay Trail")) {
        g_hw.baytrail_soc = true;
        g_hw.is_tf74w = true;
    }

    int n = pci_get_count();
    for (int i = 0; i < n; i++) {
        const pci_device_t *d = pci_get_device(i);
        if (!d) continue;
        if (d->vendor_id == 0x8086U) {
            if (d->device_id == 0x0F00U || d->device_id == 0x0F31U ||
                d->device_id == 0x0F35U || d->device_id == 0x0F1CU) {
                g_hw.baytrail_soc = true;
            }
            if (d->device_id == 0x0F28U) {
                g_hw.baytrail_soc = true;
                g_hw.sst_audio_ok = true;
            }
            if (d->device_id >= 0x0F41U && d->device_id <= 0x0F47U) {
                g_hw.baytrail_soc = true;
                g_hw.i2c_count++;
            }
            if (d->device_id == 0x0F14U || d->device_id == 0x0F15U ||
                d->device_id == 0x0F16U || d->device_id == 0x0F50U) {
                g_hw.baytrail_soc = true;
                g_hw.sdio_count++;
            }
        }
        if (d->class_code == 0x0C && d->subclass == 0x05) smbus_probe(d);
        else if (d->class_code == 0x0C && d->subclass == 0x03) {
            if (d->prog_if == 0x00) uhci_probe(d);
            else if (d->prog_if == 0x10) g_hw.ohci_count++;
            else if (d->prog_if == 0x20) g_hw.ehci_count++;
            else if (d->prog_if == 0x30) g_hw.xhci_count++;
        } else if (d->class_code == 0x03 && d->vendor_id == 0x8086U) {
            intel_gpu_probe(d);
        } else if (d->class_code == 0x08 && d->subclass == 0x05) {
            sdhci_probe(d);
            g_hw.sdio_count++;
        } else if (d->class_code == 0x0C && d->subclass == 0x00) {
            g_hw.fw_ok = true; g_hw.fw_vid = d->vendor_id; g_hw.fw_did = d->device_id;
        } else if (d->class_code == 0x06 && d->subclass == 0x07) {
            g_hw.cardbus_ok = true;
        } else if ((d->class_code == 0x02 && d->subclass == 0x80) ||
                   d->vendor_id == 0x168CU || d->vendor_id == 0x14E4U) {
            wifi_probe(d);
        } else if (d->class_code == 0x01 && d->subclass == 0x06) {
            g_hw.ahci_ok = true; g_hw.ahci_vid = d->vendor_id; g_hw.ahci_did = d->device_id;
        }
    }

    if (g_hw.baytrail_soc && g_hw.sdio_count > 0) {
        g_hw.is_tf74w = true;
    }

    int act = 3; /* CPU + PS/2 Kbd + VESA LFB always active */
    if (mouse_is_active()) act++;
    if (touch_is_ready()) act++;
    if (g_hw.acpi_ok) act++;
    if (g_hw.ec_present) act++;
    if (g_hw.dts_ok) act++;
    if (g_hw.smbus_ok) act++;
    if (g_hw.gpu_intel_ok) act++;
    if (g_hw.ehci_count || g_hw.uhci_count || g_hw.ohci_count || g_hw.xhci_count) act++;
    if (g_hw.sdhci_ok || g_hw.sdio_count) act++;
    if (g_hw.fw_ok) act++;
    if (g_hw.wifi_ok) act++;
    if (g_hw.ahci_ok || ata_drive_count() > 0) act++;
    if (atapi_drive_count() > 0) act++;
    if (hda_is_present() || g_hw.sst_audio_ok) act++;
    if (net_get_config()->nic_present) act++;
    g_hw.active_drivers = act;

    if (!g_hw.last_msg[0]) {
        k_strcpy(g_hw.last_msg, g_hw.baytrail_soc
            ? "Perfil Bay Trail-T / CCE TF74W detectado (sem trava de rede)."
            : "Barramentos e drivers verificados (rede anti-trava ativa).");
    }
}

void c700_init(void) {
    memset(&g_hw, 0, sizeof(g_hw));
    g_hw.backlight_pct = 100;
    c700_refresh();
}

const c700_hw_t *c700_get_hw(void) {
    return &g_hw;
}

/* -------------------------------------------------------------------------- */
/* Shell Diagnostic Reports                                                   */
/* -------------------------------------------------------------------------- */
void c700_print_acpi(void) {
    vga_puts_color("=== ACPI & ENERGIA (COMPAQ PRESARIO C700) ===\n", VGA_LIGHT_CYAN);
    if (!g_hw.acpi_ok) {
        vga_puts_color("RSDP ACPI nao localizado (usando portas fallback).\n", VGA_YELLOW);
        return;
    }
    vga_puts("OEM: "); vga_puts(g_hw.oem_id);
    vga_puts(" | Rev: "); vga_print_dec(g_hw.acpi_rev);
    vga_puts(" | SCI IRQ: "); vga_print_dec(g_hw.acpi_sci_irq); vga_putc('\n');
    vga_puts("PM1a_CNT: 0x"); vga_print_hex(g_hw.pm1a_cnt, 4);
    vga_puts(" | SLP_TYP S5: "); vga_print_dec(g_hw.slp_typa);
    vga_puts(" | Tabelas:");
    if (g_hw.has_apic) vga_puts(" APIC");
    if (g_hw.has_hpet) vga_puts(" HPET");
    if (g_hw.has_mcfg) vga_puts(" MCFG");
    vga_putc('\n');
}

void c700_print_battery(void) {
    c700_refresh();
    vga_puts_color("=== BATERIA, ENERGIA & TERMICO ===\n", VGA_LIGHT_CYAN);
    vga_puts("Status: "); vga_puts(g_hw.power_desc);
    if (g_hw.batt_present) {
        vga_puts(" ("); vga_print_dec(g_hw.batt_pct); vga_puts("%)");
    }
    vga_putc('\n');
    vga_puts("CPU Temp (DTS): ");
    if (g_hw.dts_ok) { vga_print_dec((uint32_t)g_hw.cpu_temp_c); vga_puts(" C\n"); }
    else vga_puts("N/A nesta CPU/emulador\n");
    vga_puts("Brilho LCD: "); vga_print_dec((uint32_t)c700_get_backlight()); vga_puts("%\n");
}

void c700_print_drivers(void) {
    c700_refresh();
    vga_puts_color(g_hw.baytrail_soc
        ? "=== DRIVERS CCE TF74W / BAY TRAIL-T + C700 ===\n"
        : "=== DRIVERS COMPAQ PRESARIO C700 / CCE TF74W ===\n", VGA_LIGHT_CYAN);
    vga_puts("Drivers ativos: "); vga_print_dec((uint32_t)g_hw.active_drivers);
    vga_puts(" | PCI: "); vga_print_dec((uint32_t)pci_get_count()); vga_putc('\n');
    vga_puts("  [OK] Firmware  : ");
    if (g_hw.uefi_boot) {
        vga_puts(g_hw.uefi_arch == 64U ? "UEFI 64-bit (GPT/GOP)" : "UEFI 32-bit (IA32 GPT/GOP)");
    } else {
        vga_puts("BIOS Legacy (MBR/VBE)");
    }
    vga_putc('\n');
    vga_puts("  [OK] ACPI FADT : "); vga_puts(g_hw.acpi_ok ? g_hw.oem_id : "Fallback"); vga_putc('\n');
    vga_puts("  [OK] Touchpad  : "); vga_puts(mouse_get_device_desc()); vga_putc('\n');
    vga_puts("  [OK] Video     : ");
    if (g_hw.gpu_did == 0x0F31U) vga_puts("Intel HD Bay Trail (VESA LFB)");
    else if (g_hw.gpu_intel_ok) vga_puts("Intel GMA X3100 (PWM)");
    else vga_puts("VESA VBE LFB");
    vga_putc('\n');
    vga_puts("  [OK] Audio     : ");
    if (g_hw.sst_audio_ok) vga_puts("Intel SST LPE (aguarda DSP/I2S)");
    else vga_puts(hda_get_status());
    vga_putc('\n');
    vga_puts("  [OK] Rede LAN  : "); vga_puts(net_get_config()->nic_name); vga_putc('\n');
    vga_puts("  [..] Wi-Fi     : ");
    if (g_hw.baytrail_soc) vga_puts("RTL8723BS SDIO (sem firmware/SDIO)");
    else if (g_hw.wifi_ok) { vga_puts(g_hw.wifi_name); vga_puts(" [PCI OK / sem driver RF]"); }
    else vga_puts("Nao detectada");
    vga_putc('\n');
    vga_puts("  [..] USB       : EHCI="); vga_print_dec(g_hw.ehci_count);
    vga_puts(" UHCI="); vga_print_dec(g_hw.uhci_count);
    vga_puts(" OHCI="); vga_print_dec(g_hw.ohci_count);
    vga_puts(" xHCI="); vga_print_dec(g_hw.xhci_count);
    if (g_hw.xhci_count) vga_puts(" (xHCI detectado)");
    vga_putc('\n');
    if (g_hw.baytrail_soc || g_hw.i2c_count || touch_get_info()->i2c_ctrl_found) {
        vga_puts("  [");
        vga_puts(touch_is_ready() ? "OK" : "..");
        vga_puts("] I2C/Touch : ");
        vga_print_dec(g_hw.i2c_count);
        vga_puts(" ctrl - ");
        vga_puts(touch_get_desc());
        vga_putc('\n');
    }
    vga_puts("  [..] SD/SDIO   : ");
    if (g_hw.sdhci_ok) vga_puts(g_hw.sd_card_in ? "Cartao inserido" : "Slot vazio");
    else if (g_hw.sdio_count) vga_puts("Bay Trail eMMC/SDIO detectado");
    else vga_puts("Nao detectado");
    vga_putc('\n');
    vga_puts("  [..] FireWire  : "); vga_puts(g_hw.fw_ok ? "Ricoh IEEE 1394" : "Nao detectado"); vga_putc('\n');
    vga_puts("  [..] SMBus     : "); vga_puts(g_hw.smbus_ok ? "Intel SMBus ativo" : "Nao detectado"); vga_putc('\n');
    vga_puts("  [..] ATA/DVD   : HDD="); vga_print_dec((uint32_t)ata_drive_count());
    vga_puts(" DVD-RW="); vga_print_dec((uint32_t)atapi_drive_count()); vga_putc('\n');
}

/* -------------------------------------------------------------------------- */
/* Device Manager Window (WIN_DEVMGR)                                         */
/* -------------------------------------------------------------------------- */
static void dm_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    gfx_fill_rect(x, y, w, h, bg);
    gfx_rect(x, y, w, h, RGB(148, 163, 184));
    int tw = (int)k_strlen(lbl) * 8;
    gfx_draw_text_bold(x + (w - tw) / 2, y + (h - 14) / 2, lbl, fg);
}

static void dm_row(int x, int y, int w, const char *label, const char *val, uint32_t dot, const char *badge) {
    gfx_fill_rect(x + 8, y + 4, 8, 8, dot);
    gfx_draw_text_bold(x + 22, y + 1, label, RGB(15, 23, 42));
    gfx_draw_text(x + 178, y + 1, val, RGB(51, 65, 85));
    int bw = 74;
    gfx_fill_rect(x + w - bw - 8, y, bw, 17, dot);
    int tw = (int)k_strlen(badge) * 8;
    gfx_draw_text_bold(x + w - bw - 8 + (bw - tw) / 2, y + 1, badge, RGB(255, 255, 255));
}

void devmgr_get_meta(char *title, int *w, int *h) {
    k_strcpy(title, "Gerenciador de Dispositivos (C700)");
    *w = 588;
    *h = 468;
}

void devmgr_draw(int cx, int cy, int cw, int ch) {
    gfx_fill_rect(cx, cy, cw, ch, RGB(241, 245, 249));

    /* Header */
    char hdr[72], nb[12];
    k_utoa((uint32_t)g_hw.active_drivers, nb, 10);
    k_strcpy(hdr, g_hw.baytrail_soc
        ? "CCE TF74W / Intel Bay Trail-T  ("
        : "Compaq C700 / CCE TF74W  (");
    k_strcat(hdr, nb);
    k_strcat(hdr, " drivers ativos)");
    gfx_draw_text_bold(cx + 14, cy + 12, hdr, RGB(30, 58, 138));
    dm_btn(cx + cw - 108, cy + 8, 94, 24, "Atualizar", RGB(37, 99, 235), RGB(255, 255, 255));

    /* Tabs */
    static const char *tabs[4] = { "Resumo HW", "PCI & USB", "Energia / DVD", "Rede / Wi-Fi" };
    for (int i = 0; i < 4; i++) {
        bool on = (g_dm_tab == i);
        dm_btn(cx + 14 + i * 138, cy + 38, 132, 24, tabs[i],
               on ? RGB(30, 58, 138) : RGB(226, 232, 240),
               on ? RGB(255, 255, 255) : RGB(15, 23, 42));
    }

    /* Main Panel */
    int px = cx + 14, py = cy + 68, pw = cw - 28, ph = 304;
    gfx_fill_rect(px, py, pw, ph, RGB(255, 255, 255));
    gfx_rect(px, py, pw, ph, RGB(148, 163, 184));

    const uint32_t OK   = RGB(22, 163, 74);
    const uint32_t WARN = RGB(217, 119, 6);
    const uint32_t OFF  = RGB(100, 116, 139);

    char buf[64];
    int ry = py + 10;

    if (g_dm_tab == 0) {
        dm_row(px, ry, pw, "CPU / Chipset", cpu_get_info()->brand, OK, "ATIVO"); ry += 24;
        dm_row(px, ry, pw, "Video / LCD",
               (g_hw.gpu_did == 0x0F31U) ? "Intel HD Bay Trail (VESA LFB)" :
               (g_hw.gpu_intel_ok ? "Intel GMA X3100 (PWM Backlight)" : "VESA VBE LFB True-Color"),
               OK, "ATIVO"); ry += 24;
        {
            const touch_info_t *ti = touch_get_info();
            const char *tdesc = (ti->i2c_ctrl_found || ti->ready) ? touch_get_desc() :
                (mouse_is_synaptics() ? "Synaptics Touchpad PS/2" : "PS/2 Wheel Mouse + USB HID");
            uint32_t tcol = ti->ready ? OK : (ti->i2c_ctrl_found ? WARN : (mouse_is_active() ? OK : WARN));
            const char *tbdg = ti->ready ? "TOUCH" : (ti->i2c_ctrl_found ? "I2C" : (mouse_is_active() ? "ATIVO" : "WAIT"));
            dm_row(px, ry, pw, "Touch / Mouse", tdesc, tcol, tbdg); ry += 24;
        }
        dm_row(px, ry, pw, "Audio HDA/SST",
               g_hw.sst_audio_ok ? "Intel SST LPE (requer DSP/I2S)" :
               (hda_is_present() ? "Intel ICH8M HDA / Conexant" : "PC Speaker (fallback)"),
               g_hw.sst_audio_ok ? WARN : (hda_is_present() ? OK : WARN),
               g_hw.sst_audio_ok ? "SEM DSP" : (hda_is_present() ? "48kHz" : "BEEP")); ry += 24;
        dm_row(px, ry, pw, "Rede LAN RJ-45", net_get_config()->nic_present ? net_get_config()->nic_name : "Nenhuma placa Realtek", net_get_config()->nic_present ? OK : OFF, net_link_up() ? "LINK UP" : (net_get_config()->nic_present ? "PRONTO" : "AUSENTE")); ry += 24;
        dm_row(px, ry, pw, "Wi-Fi",
               g_hw.baytrail_soc ? "RTL8723BS SDIO (sem firmware)" :
               (g_hw.wifi_ok ? g_hw.wifi_name : "Ausente neste PC/emulador"),
               (g_hw.wifi_ok || g_hw.baytrail_soc) ? WARN : OFF,
               (g_hw.wifi_ok || g_hw.baytrail_soc) ? "SEM DRV" : "AUSENTE"); ry += 24;

        k_strcpy(buf, "EHCI:"); k_utoa(g_hw.ehci_count, nb, 10); k_strcat(buf, nb);
        k_strcat(buf, " UHCI:"); k_utoa(g_hw.uhci_count, nb, 10); k_strcat(buf, nb);
        k_strcat(buf, " OHCI:"); k_utoa(g_hw.ohci_count, nb, 10); k_strcat(buf, nb);
        k_strcat(buf, " xHCI:"); k_utoa(g_hw.xhci_count, nb, 10); k_strcat(buf, nb);
        dm_row(px, ry, pw, "USB 1.1/2.0/3.0", buf,
               (g_hw.ehci_count || g_hw.uhci_count) ? OK : (g_hw.xhci_count ? WARN : OFF),
               (g_hw.ehci_count || g_hw.uhci_count) ? "ATIVO" : (g_hw.xhci_count ? "xHCI" : "AUSENTE")); ry += 24;

        dm_row(px, ry, pw, "SD / eMMC / SDIO",
               g_hw.sdhci_ok ? (g_hw.sd_card_in ? "Ricoh SDHCI (Cartao OK)" : "Ricoh SDHCI (Slot vazio)") :
               (g_hw.sdio_count ? "Bay Trail eMMC/SDIO detectado" : "Nao detectado"),
               g_hw.sdhci_ok ? OK : (g_hw.sdio_count ? WARN : OFF),
               g_hw.sdhci_ok ? "PRONTO" : (g_hw.sdio_count ? "DETECT" : "AUSENTE")); ry += 24;
        dm_row(px, ry, pw, "I2C / FireWire",
               g_hw.i2c_count ? "Bay Trail DW_apb_i2c (TF74W)" :
               (g_hw.fw_ok ? "Ricoh IEEE 1394 OHCI" : "Nao detectado"),
               touch_is_ready() ? OK : (g_hw.i2c_count ? WARN : (g_hw.fw_ok ? OK : OFF)),
               touch_is_ready() ? "I2C OK" : (g_hw.i2c_count ? "DRV OK" : (g_hw.fw_ok ? "DETECT" : "AUSENTE"))); ry += 24;
        dm_row(px, ry, pw, "Firmware / ACPI",
               g_hw.uefi_boot
                   ? (g_hw.uefi_arch == 64U ? "UEFI 64-bit GPT + ACPI" : "UEFI IA32 GPT + ACPI")
                   : (g_hw.acpi_ok ? "BIOS Legacy MBR + ACPI" : "Fallback BIOS / QEMU"),
               (g_hw.acpi_ok || g_hw.uefi_boot) ? OK : WARN,
               g_hw.uefi_boot ? "UEFI" : (g_hw.acpi_ok ? "ATIVO" : "BASE")); ry += 24;

        k_strcpy(buf, "HDD:"); k_utoa((uint32_t)ata_drive_count(), nb, 10); k_strcat(buf, nb);
        k_strcat(buf, " | DVD-RW ATAPI:"); k_utoa((uint32_t)atapi_drive_count(), nb, 10); k_strcat(buf, nb);
        dm_row(px, ry, pw, "Armazenamento", buf, (ata_drive_count() || atapi_drive_count()) ? OK : OFF, "PIO/LBA"); ry += 24;

        dm_row(px, ry, pw, "Bateria / EC", g_hw.power_desc, g_hw.ec_present ? OK : WARN, g_hw.ec_present ? "LIVE" : "AC/EMU");
    } else if (g_dm_tab == 1) {
        gfx_draw_text_bold(px + 12, ry, "Dispositivos PCI detectados (VEN:DEV  CLS  IRQ):", RGB(30, 58, 138));
        ry += 20;
        int max = pci_get_count();
        if (max > 11) max = 11;
        for (int i = 0; i < max; i++) {
            const pci_device_t *d = pci_get_device(i);
            if (!d) continue;
            k_utoa(d->vendor_id, nb, 16); k_strcpy(buf, nb); k_strcat(buf, ":");
            k_utoa(d->device_id, nb, 16); k_strcat(buf, nb);
            k_strcat(buf, "  "); k_strncpy(buf + k_strlen(buf), pci_get_device_name(d), 36);
            gfx_draw_text(px + 14, ry, buf, RGB(15, 23, 42));
            ry += 19;
        }
        ry += 6;
        k_strcpy(buf, "Portas USB 1.1 com disp.: ");
        k_utoa(g_hw.usb_ls_fs_devs, nb, 10); k_strcat(buf, nb);
        k_strcat(buf, " | CardBus: "); k_strcat(buf, g_hw.cardbus_ok ? "OK" : "N/A");
        k_strcat(buf, " | AHCI: "); k_strcat(buf, g_hw.ahci_ok ? "OK" : "IDE");
        gfx_draw_text_bold(px + 14, py + ph - 26, buf, RGB(30, 64, 175));
    } else if (g_dm_tab == 2) {
        dm_row(px, ry, pw, "ACPI Tabela FADT", g_hw.acpi_ok ? g_hw.oem_id : "Nao encontrado", g_hw.acpi_ok ? OK : WARN, g_hw.acpi_ok ? "OK" : "FALLBK"); ry += 26;
        k_strcpy(buf, "0x"); k_utoa(g_hw.pm1a_cnt, nb, 16); k_strcat(buf, nb);
        k_strcat(buf, " | S5="); k_utoa(g_hw.slp_typa, nb, 10); k_strcat(buf, nb);
        k_strcat(buf, " | SCI IRQ="); k_utoa(g_hw.acpi_sci_irq, nb, 10); k_strcat(buf, nb);
        dm_row(px, ry, pw, "Porta PM1a_CNT", buf, g_hw.pm1a_cnt ? OK : OFF, g_hw.pm1a_cnt ? "S5 OK" : "QEMU"); ry += 26;

        k_strcpy(buf, g_hw.power_desc);
        if (g_hw.batt_present) {
            k_strcat(buf, " "); k_utoa(g_hw.batt_pct, nb, 10); k_strcat(buf, nb); k_strcat(buf, "%");
        }
        dm_row(px, ry, pw, "Bateria / AC", buf, g_hw.ec_present ? OK : WARN, g_hw.ec_present ? "EC OK" : "AC"); ry += 26;

        if (g_hw.dts_ok) {
            k_utoa((uint32_t)g_hw.cpu_temp_c, nb, 10); k_strcpy(buf, nb); k_strcat(buf, " C (TjMax ");
            k_utoa((uint32_t)g_hw.tjmax_c, nb, 10); k_strcat(buf, nb); k_strcat(buf, " C)");
        } else {
            k_strcpy(buf, "MSR 0x19C indisponivel nesta CPU/VM");
        }
        dm_row(px, ry, pw, "Temp. CPU (DTS)", buf, g_hw.dts_ok ? OK : OFF, g_hw.dts_ok ? "LIVE" : "N/A"); ry += 26;

        k_strcpy(buf, g_hw.smbus_ok ? "DIMM0:" : "Controlador ICH8M ausente");
        if (g_hw.smbus_ok) {
            k_strcat(buf, (g_hw.dimm_mask & 1) ? "OK" : "--");
            k_strcat(buf, " DIMM1:"); k_strcat(buf, (g_hw.dimm_mask & 2) ? "OK" : "--");
            k_strcat(buf, " Term:"); k_strcat(buf, g_hw.smbus_therm ? "OK" : "--");
        }
        dm_row(px, ry, pw, "SMBus / SPD RAM", buf, g_hw.smbus_ok ? OK : OFF, g_hw.smbus_ok ? "ICH8M" : "N/A"); ry += 26;

        const atapi_drive_info_t *od = atapi_get_info(0);
        dm_row(px, ry, pw, "Drive DVD-RW", od ? od->model : "Nenhum drive ATAPI detectado", od ? OK : OFF, od ? "ATAPI" : "AUSENTE"); ry += 26;

        k_utoa((uint32_t)c700_get_backlight(), nb, 10);
        k_strcpy(buf, nb); k_strcat(buf, "% ");
        k_strcat(buf, g_hw.blc_max ? "(GMA X3100 PWM hardware)" : "(Ajuste alvo/software)");
        dm_row(px, ry, pw, "Brilho LCD", buf, g_hw.blc_max ? OK : WARN, "PWM");
    } else {
        dm_row(px, ry, pw, "Ethernet RJ-45", net_get_config()->nic_name, net_get_config()->nic_present ? OK : OFF, net_link_up() ? "UP" : "DOWN"); ry += 26;
        char ipb[20];
        k_format_ip(net_get_config()->ip, ipb);
        dm_row(px, ry, pw, "IPv4 Local", net_get_config()->ip ? ipb : "Sem DHCP / offline", net_get_config()->ip ? OK : WARN, "TCP/IP"); ry += 26;
        dm_row(px, ry, pw, "USB Tether", usbnet_is_present() ? usbnet_get_name() : "Aguardando Android RNDIS", usbnet_is_present() ? OK : OFF, usbnet_is_present() ? "ATIVO" : "WAIT"); ry += 26;
        dm_row(px, ry, pw, "Wi-Fi",
               g_hw.baytrail_soc ? "RTL8723BS SDIO (sem firmware)" :
               (g_hw.wifi_ok ? g_hw.wifi_name : "Nenhuma placa Atheros/Broadcom"),
               (g_hw.wifi_ok || g_hw.baytrail_soc) ? WARN : OFF,
               (g_hw.wifi_ok || g_hw.baytrail_soc) ? "SEM DRV" : "AUSENTE"); ry += 26;
        dm_row(px, ry, pw, "Motor WPA2-PSK", "IEEE 802.11i (PBKDF2/EAPOL/RSN)", OK, "PRONTO"); ry += 26;
        dm_row(px, ry, pw, "Audio", g_hw.sst_audio_ok ? "Intel SST LPE (aguarda DSP)" : hda_get_status(),
               g_hw.sst_audio_ok ? WARN : (hda_is_present() ? OK : WARN),
               g_hw.sst_audio_ok ? "SEM DSP" : (hda_is_running() ? "DMA" : "BEEP")); ry += 28;
        gfx_draw_text(px + 14, ry,
                      g_hw.baytrail_soc
                      ? "CCE TF74W nao tem RJ-45; Wi-Fi RTL8723BS usa SDIO c/ firmware."
                      : "Anti-trava ativo: DHCP backoff + mouse livre + EHCI cooldown.",
                      RGB(71, 85, 105));
        gfx_draw_text(px + 14, ry + 18, "Internet nativa via Realtek RJ-45 ou USB Android RNDIS (EHCI).", RGB(71, 85, 105));
    }

    /* Bottom Controls: Brightness bar + DVD Eject */
    int by = py + ph + 10;
    gfx_draw_text_bold(cx + 14, by + 6, "Brilho LCD:", RGB(15, 23, 42));
    dm_btn(cx + 104, by + 2, 34, 24, "-", RGB(226, 232, 240), RGB(15, 23, 42));
    int bx = cx + 144, bw = 130, pct = c700_get_backlight();
    gfx_fill_rect(bx, by + 8, bw, 12, RGB(203, 213, 225));
    gfx_fill_rect(bx, by + 8, (bw * pct) / 100, 12, RGB(245, 158, 11));
    gfx_rect(bx, by + 8, bw, 12, RGB(100, 116, 139));
    dm_btn(cx + 280, by + 2, 34, 24, "+", RGB(226, 232, 240), RGB(15, 23, 42));
    k_utoa((uint32_t)pct, nb, 10); k_strcpy(buf, nb); k_strcat(buf, "%");
    gfx_draw_text_bold(cx + 322, by + 6, buf, RGB(15, 23, 42));

    dm_btn(cx + cw - 122, by + 2, 108, 24, "Ejetar DVD",
           atapi_drive_count() > 0 ? RGB(14, 116, 144) : RGB(203, 213, 225),
           atapi_drive_count() > 0 ? RGB(255, 255, 255) : RGB(100, 116, 139));

    /* Touch calibration strip for CCE TF74W (Silead GSL1680) */
    {
        const touch_info_t *ti = touch_get_info();
        int ty = by + 32;
        gfx_draw_text_bold(cx + 14, ty + 5, "Touch TF74W:", RGB(15, 23, 42));
        dm_btn(cx + 114, ty + 1, 92, 22, ti->swap_xy ? "[X] Troca XY" : "[ ] Troca XY",
               ti->swap_xy ? RGB(37, 99, 235) : RGB(226, 232, 240),
               ti->swap_xy ? RGB(255, 255, 255) : RGB(15, 23, 42));
        dm_btn(cx + 212, ty + 1, 74, 22, ti->inv_x ? "[X] InvX" : "[ ] InvX",
               ti->inv_x ? RGB(37, 99, 235) : RGB(226, 232, 240),
               ti->inv_x ? RGB(255, 255, 255) : RGB(15, 23, 42));
        dm_btn(cx + 292, ty + 1, 74, 22, ti->inv_y ? "[X] InvY" : "[ ] InvY",
               ti->inv_y ? RGB(37, 99, 235) : RGB(226, 232, 240),
               ti->inv_y ? RGB(255, 255, 255) : RGB(15, 23, 42));
        dm_btn(cx + 372, ty + 1, 94, 22, "Re-probe I2C", RGB(22, 163, 74), RGB(255, 255, 255));
    }

    gfx_draw_text(cx + 14, cy + ch - 20, g_hw.last_msg, RGB(30, 64, 175));
}

bool devmgr_handle_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)ch;
    if (!ms->left_pressed) return false;
    int mx = ms->x, my = ms->y;

    /* Refresh button */
    if (mx >= cx + cw - 108 && mx < cx + cw - 14 && my >= cy + 8 && my < cy + 32) {
        touch_init(gfx_width(), gfx_height());
        c700_refresh();
        k_strcpy(g_hw.last_msg, "Hardware + I2C Touch re-escaneados.");
        return true;
    }
    /* Tabs */
    for (int i = 0; i < 4; i++) {
        int tx = cx + 14 + i * 138;
        if (mx >= tx && mx < tx + 132 && my >= cy + 38 && my < cy + 62) {
            g_dm_tab = i;
            return true;
        }
    }
    int by = cy + 68 + 304 + 10;
    /* Backlight - / + */
    if (mx >= cx + 104 && mx < cx + 138 && my >= by + 2 && my < by + 26) {
        c700_set_backlight(c700_get_backlight() - 10);
        return true;
    }
    if (mx >= cx + 280 && mx < cx + 314 && my >= by + 2 && my < by + 26) {
        c700_set_backlight(c700_get_backlight() + 10);
        return true;
    }
    /* Touch calibration & re-probe */
    int ty = by + 32;
    if (my >= ty + 1 && my < ty + 23) {
        const touch_info_t *ti = touch_get_info();
        if (mx >= cx + 114 && mx < cx + 206) {
            touch_set_calibration(!ti->swap_xy, ti->inv_x, ti->inv_y);
            k_strcpy(g_hw.last_msg, "Calibracao touch: X/Y alternado.");
            return true;
        }
        if (mx >= cx + 212 && mx < cx + 286) {
            touch_set_calibration(ti->swap_xy, !ti->inv_x, ti->inv_y);
            k_strcpy(g_hw.last_msg, "Calibracao touch: eixo X invertido.");
            return true;
        }
        if (mx >= cx + 292 && mx < cx + 366) {
            touch_set_calibration(ti->swap_xy, ti->inv_x, !ti->inv_y);
            k_strcpy(g_hw.last_msg, "Calibracao touch: eixo Y invertido.");
            return true;
        }
        if (mx >= cx + 372 && mx < cx + 466) {
            touch_init(gfx_width(), gfx_height());
            c700_refresh();
            k_strcpy(g_hw.last_msg, touch_get_desc());
            return true;
        }
    }
    /* Eject DVD */
    if (mx >= cx + cw - 122 && mx < cx + cw - 14 && my >= by + 2 && my < by + 26) {
        if (atapi_drive_count() > 0) {
            bool ok = atapi_eject(0);
            k_strcpy(g_hw.last_msg, ok ? "Comando ejetar enviado ao DVD-RW!" : "Falha ao ejetar unidade ATAPI.");
        } else {
            k_strcpy(g_hw.last_msg, "Nenhum drive optico ATAPI presente.");
        }
        return true;
    }
    return false;
}

void devmgr_set_tab(int tab) {
    if (tab >= 0 && tab <= 3) g_dm_tab = tab;
}

bool devmgr_handle_key(uint8_t key) {
    if (key == '1') { g_dm_tab = 0; return true; }
    if (key == '2') { g_dm_tab = 1; return true; }
    if (key == '3') { g_dm_tab = 2; return true; }
    if (key == '4') { g_dm_tab = 3; return true; }
    if (key == 'r' || key == 'R') { c700_refresh(); return true; }
    if (key == '+' || key == '=') { c700_set_backlight(c700_get_backlight() + 10); return true; }
    if (key == '-') { c700_set_backlight(c700_get_backlight() - 10); return true; }
    return false;
}

/* -------------------------------------------------------------------------- */
/* Central Wi-Fi & Internet Presario C700 (WIN_WIFI)                          */
/* -------------------------------------------------------------------------- */
static char g_wf_msg[72] = "Sem driver Wi-Fi RF: use Celular USB (Ancoragem) ou cabo RJ-45.";

static void wf_hex_u16(uint16_t v, char *out) {
    static const char hx[] = "0123456789ABCDEF";
    out[0] = hx[(v >> 12) & 0xF];
    out[1] = hx[(v >> 8) & 0xF];
    out[2] = hx[(v >> 4) & 0xF];
    out[3] = hx[v & 0xF];
    out[4] = '\0';
}

static void wf_try_usb_action(void) {
    c700_refresh();
    if (net_try_usb_tether(false)) {
        if (net_dhcp_discover(false)) {
            k_strcpy(g_wf_msg, "Celular USB conectado! Internet pronta com IP DHCP.");
        } else {
            k_strcpy(g_wf_msg, "Celular USB ativo, mas roteador nao deu IP DHCP.");
        }
        return;
    }

    const net_config_t *nc = net_get_config();
    if (nc->nic_present && net_link_up()) {
        k_strcpy(g_wf_msg, "Cabo RJ-45 ja conectado! Clique em 'Cabo RJ-45 (DHCP)'.");
        return;
    }
    if (usbnet_has_pending_phone()) {
        k_strcpy(g_wf_msg, "Celular USB visto! Ative 'Ancoragem USB' nele e clique de novo.");
        return;
    }

    int scount = 0;
    const usb_dev_summary_t *devs = usbnet_get_scan_devs(&scount);
    if (scount > 0 && devs) {
        char vid[8], pid[8], sub[38];
        wf_hex_u16(devs[0].vid, vid);
        wf_hex_u16(devs[0].pid, pid);
        k_strncpy(sub, devs[0].desc, 37);
        sub[37] = '\0';
        k_strcpy(g_wf_msg, "USB ");
        k_strcat(g_wf_msg, vid);
        k_strcat(g_wf_msg, ":");
        k_strcat(g_wf_msg, pid);
        k_strcat(g_wf_msg, " visto: ");
        k_strcat(g_wf_msg, sub);
        return;
    }

    if (g_hw.ehci_count == 0) {
        k_strcpy(g_wf_msg, "Sem EHCI USB 2.0 nesta VM (no C700 real plugue cabo de DADOS).");
    } else {
        k_strcpy(g_wf_msg, "Nenhum celular USB visto (verifique cabo de DADOS e USB 2.0).");
    }
}

void wifi_gui_get_meta(char *title, int *w, int *h) {
    k_strcpy(title, "Central Wi-Fi (Presario C700)");
    *w = 568;
    *h = 442;
}

void wifi_gui_draw(int cx, int cy, int cw, int ch) {
    gfx_fill_rect(cx, cy, cw, ch, RGB(241, 245, 249));

    const uint32_t OK   = RGB(22, 163, 74);
    const uint32_t WARN = RGB(217, 119, 6);
    const uint32_t OFF  = RGB(100, 116, 139);
    const uint32_t NAVY = RGB(30, 58, 138);

    /* Header */
    gfx_draw_text_bold(cx + 14, cy + 12, "Wi-Fi & Internet (Presario C700)", NAVY);
    dm_btn(cx + cw - 156, cy + 8, 142, 24, "Escanear PCI/USB", RGB(37, 99, 235), RGB(255, 255, 255));

    /* Card 1: Honest Hardware Status */
    int px = cx + 14, py = cy + 40, pw = cw - 28;
    gfx_fill_rect(px, py, pw, 98, RGB(255, 255, 255));
    gfx_rect(px, py, pw, 98, RGB(148, 163, 184));

    if (g_hw.wifi_ok) {
        char vid[8], did[8], line[64];
        wf_hex_u16(g_hw.wifi_vid, vid);
        wf_hex_u16(g_hw.wifi_did, did);
        k_strncpy(line, g_hw.wifi_name, 19);
        k_strcat(line, " "); k_strcat(line, vid); k_strcat(line, ":"); k_strcat(line, did);
        dm_row(px, py + 8, pw, "Placa Wi-Fi PCIe", line, WARN, "SEM DRV");
        dm_row(px, py + 32, pw, "Driver 802.11 RF", "Falta driver ath5k/b43 neste OS", WARN, "AVISO");
    } else {
        dm_row(px, py + 8, pw, "Placa Wi-Fi PCIe", "Ausente (Emulador Web v86)", OFF, "AUSENTE");
        dm_row(px, py + 32, pw, "Notebook C700 real", "AR5007EG (use Celular USB / RJ45)", WARN, "AVISO");
    }

    const net_config_t *nc = net_get_config();
    char netdesc[56];
    uint32_t net_col = WARN;
    const char *net_badge = "AGUARD.";
    if (net_link_up() && nc->ip != 0) {
        char ipb[20];
        k_format_ip(nc->ip, ipb);
        k_strncpy(netdesc, nc->nic_name, 16);
        k_strcat(netdesc, " "); k_strcat(netdesc, ipb);
        net_col = OK;
        net_badge = "ONLINE";
    } else if (usbnet_has_pending_phone()) {
        k_strcpy(netdesc, "Celular USB visto (ligue Tether!)");
        net_badge = "PENDENTE";
    } else {
        k_strcpy(netdesc, usbnet_is_present() ? usbnet_get_name() : "Sem cabo RJ-45 ou Celular USB");
    }
    dm_row(px, py + 56, pw, "Link Internet Ativo", netdesc, net_col, net_badge);
    gfx_draw_text(px + 10, py + 79,
                  "LED azul do C700 aceso = placa ok, mas sem driver RF aqui.",
                  RGB(71, 85, 105));

    /* Card 2: Transparent Explanation & Android USB Tethering Guide */
    int wy = py + 106;
    gfx_fill_rect(px, wy, pw, 166, RGB(255, 255, 255));
    gfx_rect(px, wy, pw, 166, RGB(148, 163, 184));
    gfx_draw_text_bold(px + 10, wy + 8, "Por que nao conectou no Wi-Fi direto (e como conectar):", NAVY);
    gfx_draw_text(px + 10, wy + 29, "1. A placa Atheros AR5007EG nao tem driver RF neste kernel.", RGB(51, 65, 85));
    gfx_draw_text(px + 10, wy + 46, "   (nao e possivel conectar no roteador direto por aqui).", RGB(51, 65, 85));

    gfx_fill_rect(px + 10, wy + 68, pw - 20, 88, RGB(240, 253, 244));
    gfx_rect(px + 10, wy + 68, pw - 20, 88, RGB(134, 239, 172));
    gfx_draw_text_bold(px + 18, wy + 74, "2. Use o Wi-Fi do seu Celular Android pelo cabo USB:", RGB(21, 128, 61));
    gfx_draw_text(px + 18, wy + 94,  "a) Ligue o celular no Wi-Fi e plugue cabo USB de DADOS.", RGB(15, 23, 42));
    gfx_draw_text(px + 18, wy + 111, "b) Celular: Config > Conexoes > Roteador > Ancoragem USB", RGB(15, 23, 42));
    gfx_draw_text(px + 18, wy + 128, "c) Clique no botao verde 'Wi-Fi via Celular USB' abaixo.", RGB(15, 23, 42));

    /* Card 3: Instant Working Internet Actions for C700 */
    int ay = wy + 174;
    gfx_draw_text_bold(px, ay, "Conectar C700 a Internet Agora (Celular USB ou Cabo RJ-45):", NAVY);
    dm_btn(px,       ay + 22, 214, 30, "Wi-Fi via Celular USB", RGB(22, 163, 74), RGB(255, 255, 255));
    dm_btn(px + 222, ay + 22, 178, 30, "Cabo RJ-45 (DHCP)", RGB(37, 99, 235), RGB(255, 255, 255));
    dm_btn(px + 408, ay + 22, pw - 408, 30, "Drivers C700", RGB(71, 85, 105), RGB(255, 255, 255));

    gfx_draw_text_bold(cx + 14, cy + ch - 20, g_wf_msg, NAVY);
}

bool wifi_gui_handle_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    (void)ch;
    if (!ms->left_pressed) return false;
    int mx = ms->x, my = ms->y;
    int px = cx + 14, py = cy + 40, pw = cw - 28;
    int ay = py + 106 + 174;

    if (mx >= cx + cw - 156 && mx < cx + cw - 14 && my >= cy + 8 && my < cy + 32) {
        c700_refresh();
        wf_try_usb_action();
        return true;
    }
    if (my >= ay + 22 && my < ay + 52) {
        if (mx >= px && mx < px + 214) {
            wf_try_usb_action();
            return true;
        }
        if (mx >= px + 222 && mx < px + 400) {
            bool ok = net_dhcp_discover(false);
            k_strcpy(g_wf_msg, ok ? "Ethernet RJ-45 conectada via DHCP!" : "Sem resposta DHCP no cabo RJ-45.");
            return true;
        }
        if (mx >= px + 408 && mx < px + pw) {
            devmgr_set_tab(3);
            gui_open_app(WIN_DEVMGR);
            return true;
        }
    }
    return false;
}

bool wifi_gui_handle_key(uint8_t key) {
    if (key == 'r' || key == 'R') {
        wf_try_usb_action();
        return true;
    }
    return false;
}
