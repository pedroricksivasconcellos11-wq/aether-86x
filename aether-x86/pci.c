/*
 * Aether-x86 OS v2.0 - PCI Configuration Space Scanner Implementation
 */
#include "pci.h"
#include "io.h"
#include "vga.h"

#define PCI_ADDR_PORT 0xCF8
#define PCI_DATA_PORT 0xCFC

static pci_device_t g_devs[PCI_MAX_DEVICES];
static int g_dev_count = 0;

uint32_t pci_cfg_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    uint32_t addr = (1U << 31)
                  | ((uint32_t)bus  << 16)
                  | ((uint32_t)slot << 11)
                  | ((uint32_t)func << 8)
                  | (offset & 0xFCU);
    outl(PCI_ADDR_PORT, addr);
    return inl(PCI_DATA_PORT);
}

uint16_t pci_cfg_read16(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset) {
    uint32_t v = pci_cfg_read32(bus, slot, func, offset);
    return (uint16_t)((v >> ((offset & 2) * 8)) & 0xFFFFU);
}

void pci_cfg_write16(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint16_t val) {
    uint32_t addr = (1U << 31)
                  | ((uint32_t)bus  << 16)
                  | ((uint32_t)slot << 11)
                  | ((uint32_t)func << 8)
                  | (offset & 0xFCU);
    outl(PCI_ADDR_PORT, addr);
    uint32_t cur = inl(PCI_DATA_PORT);
    int shift = (offset & 2) * 8;
    cur &= ~(0xFFFFU << shift);
    cur |= ((uint32_t)val << shift);
    outl(PCI_ADDR_PORT, addr);
    outl(PCI_DATA_PORT, cur);
}

void pci_enable_bus_master(const pci_device_t *dev) {
    uint16_t cmd = pci_cfg_read16(dev->bus, dev->slot, dev->func, 0x04);
    cmd |= 0x0007; /* I/O space + Memory space + Bus Master DMA */
    pci_cfg_write16(dev->bus, dev->slot, dev->func, 0x04, cmd);
}

void pci_wake_d0(const pci_device_t *dev) {
    if (!dev) return;
    uint16_t sts = pci_cfg_read16(dev->bus, dev->slot, dev->func, 0x06);
    if (sts & 0x0010U) { /* Capabilities List present */
        uint8_t cap = (uint8_t)(pci_cfg_read16(dev->bus, dev->slot, dev->func, 0x34) & 0xFCU);
        for (int hops = 0; hops < 16 && cap >= 0x40U; hops++) {
            uint16_t hdr = pci_cfg_read16(dev->bus, dev->slot, dev->func, cap);
            if ((hdr & 0xFFU) == 0x01U) { /* PCI Power Management Capability */
                uint16_t pmcsr = pci_cfg_read16(dev->bus, dev->slot, dev->func, (uint8_t)(cap + 4U));
                if ((pmcsr & 0x0003U) != 0U || (pmcsr & 0x8000U) != 0U) {
                    /* Transition to D0 (00) and clear PME_Status if set */
                    pci_cfg_write16(dev->bus, dev->slot, dev->func, (uint8_t)(cap + 4U),
                                    (uint16_t)((pmcsr & ~0x0003U) | 0x8000U));
                    for (volatile int d = 0; d < 20000; d++) io_wait();
                }
                break;
            }
            cap = (uint8_t)((hdr >> 8) & 0xFCU);
        }
    }
    pci_enable_bus_master(dev);
}

void pci_scan(void) {
    g_dev_count = 0;
    for (uint32_t bus = 0; bus < 16; bus++) {
        for (uint8_t slot = 0; slot < 32; slot++) {
            uint16_t vendor = pci_cfg_read16((uint8_t)bus, slot, 0, 0x00);
            if (vendor == 0xFFFF) continue;

            uint32_t hdr = pci_cfg_read32((uint8_t)bus, slot, 0, 0x0C);
            uint8_t max_func = ((hdr >> 16) & 0x80) ? 8 : 1;

            for (uint8_t func = 0; func < max_func; func++) {
                vendor = pci_cfg_read16((uint8_t)bus, slot, func, 0x00);
                if (vendor == 0xFFFF) continue;
                if (g_dev_count >= PCI_MAX_DEVICES) return;

                pci_device_t *d = &g_devs[g_dev_count++];
                d->bus = (uint8_t)bus;
                d->slot = slot;
                d->func = func;
                d->vendor_id = vendor;
                d->device_id = pci_cfg_read16((uint8_t)bus, slot, func, 0x02);
                uint32_t cls = pci_cfg_read32((uint8_t)bus, slot, func, 0x08);
                d->class_code = (uint8_t)((cls >> 24) & 0xFF);
                d->subclass   = (uint8_t)((cls >> 16) & 0xFF);
                d->prog_if    = (uint8_t)((cls >> 8) & 0xFF);
                d->irq_line   = (uint8_t)(pci_cfg_read32((uint8_t)bus, slot, func, 0x3C) & 0xFF);
                for (int b = 0; b < 6; b++) {
                    d->bar[b] = pci_cfg_read32((uint8_t)bus, slot, func, (uint8_t)(0x10 + b * 4));
                }
            }
        }
    }
}

int pci_get_count(void) {
    return g_dev_count;
}

const pci_device_t *pci_get_device(int index) {
    if (index < 0 || index >= g_dev_count) return NULL;
    return &g_devs[index];
}

const pci_device_t *pci_find_device(uint16_t vendor_id, uint16_t device_id) {
    for (int i = 0; i < g_dev_count; i++) {
        if (g_devs[i].vendor_id == vendor_id && g_devs[i].device_id == device_id) {
            return &g_devs[i];
        }
    }
    return NULL;
}

static const char *pci_name(const pci_device_t *d) {
    if (d->vendor_id == 0x10EC) {
        if (d->device_id == 0x8139) return "Realtek RTL8139 Fast Ethernet";
        if (d->device_id == 0x8136) return "Realtek RTL8101E/8136 Ethernet";
        if (d->device_id == 0x8168 || d->device_id == 0x8161) return "Realtek RTL8168 Gigabit Ethernet";
        if (d->device_id == 0x8169) return "Realtek RTL8169 Gigabit Ethernet";
        if (d->device_id == 0x8125) return "Realtek RTL8125 2.5GbE Ethernet";
        if (d->device_id == 0x8176 || d->device_id == 0x8178 || d->device_id == 0x8179 || d->device_id == 0x818B)
            return "Realtek RTL8188/8192CE Wi-Fi";
        if (d->device_id == 0x8723 || d->device_id == 0xB723) return "Realtek RTL8723AE/BE Wi-Fi";
        if (d->device_id == 0x8812 || d->device_id == 0x8821 || d->device_id == 0xC821)
            return "Realtek RTL8821AE/CE Wi-Fi";
        if (d->device_id == 0x8822 || d->device_id == 0xB822 || d->device_id == 0xC822)
            return "Realtek RTL8822BE/CE Wi-Fi";
        if (d->device_id == 0xB852) return "Realtek RTL8852BE Wi-Fi 6";
        if (d->class_code == 0x02 && d->subclass == 0x80) return "Realtek PCIe Wi-Fi Controller";
        return "Realtek Network Device";
    }
    if (d->vendor_id == 0x1969) {
        switch (d->device_id) {
            case 0x1026: case 0x1048: case 0x1062: case 0x1063:
            case 0x1073: case 0x1083: case 0x1090: case 0x1091:
            case 0x2048: case 0x2060: case 0x2062:
                return "Atheros AR81xx Gigabit/FE";
            case 0xE091: case 0xE0A1: case 0xE0B1:
                return "Killer E2200/E2400/E2500 NIC";
            default: return "Qualcomm Atheros Ethernet";
        }
    }
    if (d->vendor_id == 0x1814 || d->vendor_id == 0x14C3) {
        if (d->device_id == 0x3090) return "Ralink RT3090 802.11n Wi-Fi";
        if (d->device_id == 0x3290) return "Ralink RT3290 Wi-Fi/BT";
        if (d->device_id == 0x5390 || d->device_id == 0x539F) return "Ralink RT5390 802.11n Wi-Fi";
        if (d->device_id == 0x7630 || d->device_id == 0x7662) return "MediaTek MT76xx Wi-Fi";
        if (d->device_id == 0x7921 || d->device_id == 0x7961) return "MediaTek MT7921 Wi-Fi 6";
        return "Ralink/MediaTek Wi-Fi";
    }
    if (d->vendor_id == 0x168C) {
        switch (d->device_id) {
            case 0x0013: return "Atheros AR5212/AR5213 Wi-Fi";
            case 0x0014: case 0x0015: case 0x0016: case 0x0017:
            case 0x0018: case 0x0019: case 0x001A: case 0x001B:
            case 0x001D: case 0x1014:
                return "Atheros AR5xxx/AR241x Wi-Fi";
            case 0x001C: return "Atheros AR5007EG/AR242x Wi-Fi";
            case 0x0023: case 0x0024: return "Atheros AR5416/AR5418 802.11n";
            case 0x0029: case 0x002A: return "Atheros AR922x/AR9280 802.11n";
            case 0x002B: case 0x002C: return "Atheros AR9285/AR2427 Wi-Fi";
            case 0x002D: case 0x002E: return "Atheros AR9227/AR9287 802.11n";
            case 0x0030: case 0x0033: return "Atheros AR93xx 802.11n";
            case 0x0032: return "Atheros AR9485 802.11n";
            case 0x0034: return "Atheros AR9462 802.11n";
            case 0x0036: case 0x0037: return "Atheros QCA9565/AR956x Wi-Fi";
            case 0xABCD: case 0xFF19: case 0xFF1C: case 0xFF1D:
                return "Atheros Wi-Fi (Compat/EE)";
            default: return "Atheros Wi-Fi (AR5xxx/AR9xxx)";
        }
    }
    if (d->vendor_id == 0x14E4) {
        if (d->device_id == 0x4311 || d->device_id == 0x4312) return "Broadcom BCM4311/4312 Wi-Fi";
        if (d->device_id == 0x4315) return "Broadcom BCM4312 LP-PHY Wi-Fi";
        if (d->device_id == 0x4318 || d->device_id == 0x4328 || d->device_id == 0x432B)
            return "Broadcom BCM4318/432x Wi-Fi";
        if (d->device_id == 0x4353 || d->device_id == 0x4357 || d->device_id == 0x4365 ||
            d->device_id == 0x43A0 || d->device_id == 0x43B1 || d->device_id == 0x4727)
            return "Broadcom BCM43xx/1313 Wi-Fi";
        if (d->device_id == 0x1677 || d->device_id == 0x1681 || d->device_id == 0x1692 ||
            d->device_id == 0x16B1 || d->device_id == 0x16B5)
            return "Broadcom NetLink/NetXtreme NIC";
        return "Broadcom Wi-Fi/NIC";
    }
    if (d->vendor_id == 0x1AF4) {
        if (d->device_id == 0x1000 || d->device_id == 0x1041) return "VirtIO Network (QEMU/KVM)";
        if (d->device_id == 0x1001 || d->device_id == 0x1042) return "VirtIO Block Storage";
        if (d->device_id == 0x1002 || d->device_id == 0x1045) return "VirtIO Memory Balloon";
        if (d->device_id == 0x1003 || d->device_id == 0x1043) return "VirtIO Console/Serial";
        if (d->device_id == 0x1004 || d->device_id == 0x1048) return "VirtIO SCSI Controller";
        if (d->device_id == 0x1009 || d->device_id == 0x1049) return "VirtIO 9P Host Share";
        if (d->device_id == 0x1050) return "VirtIO GPU Display";
        return "VirtIO Paravirtual Device";
    }
    if (d->vendor_id == 0x15AD) {
        if (d->device_id == 0x0405) return "VMware SVGA II Graphics";
        if (d->device_id == 0x07B0) return "VMware VMXNET3 Ethernet";
        if (d->device_id == 0x0740) return "VMware VMCI Device";
        return "VMware Virtual Device";
    }
    if (d->vendor_id == 0x80EE) {
        if (d->device_id == 0xBEEF) return "VirtualBox Graphics Adapter";
        if (d->device_id == 0xCAFE) return "VirtualBox Guest Additions";
        return "VirtualBox Virtual Device";
    }
    if (d->vendor_id == 0x1002) {
        if (d->class_code == 0x03) return "AMD/ATI Radeon GPU (VESA LFB)";
        if (d->class_code == 0x04) return "AMD HDMI/DP HD Audio";
        return "AMD/ATI PCIe Device";
    }
    if (d->vendor_id == 0x1022) {
        if (d->class_code == 0x01 && d->subclass == 0x06) return "AMD SATA AHCI Controller";
        if (d->class_code == 0x04) return "AMD HD Audio Controller";
        if (d->class_code == 0x0C && d->subclass == 0x03) return "AMD USB Controller";
        if (d->class_code == 0x0C && d->subclass == 0x05) return "AMD SMBus Controller";
        return "AMD Chipset Device";
    }
    if (d->vendor_id == 0x1180) {
        if (d->class_code == 0x0C && d->subclass == 0x00) return "Ricoh IEEE 1394 FireWire";
        if (d->class_code == 0x08 && d->subclass == 0x05) return "Ricoh SD/MMC Host (SDHCI)";
        if (d->class_code == 0x08 && d->subclass == 0x80) return "Ricoh MS/xD Card Reader";
        if (d->class_code == 0x06 && d->subclass == 0x07) return "Ricoh CardBus Bridge";
        return "Ricoh Notebook Controller";
    }
    if (d->vendor_id == 0x10DE) {
        if (d->device_id == 0x1244) return "NVIDIA GeForce GTX 550 Ti (GF116)";
        if (d->device_id == 0x1241) return "NVIDIA GeForce GT 545 (GF116)";
        if (d->device_id == 0x1243) return "NVIDIA GeForce GT 545 (GF116)";
        if (d->device_id == 0x1245) return "NVIDIA GeForce GTS 450 (GF116)";
        if (d->device_id == 0x0DC4) return "NVIDIA GeForce GTS 450 (GF106)";
        if (d->device_id == 0x0BEE || d->device_id == 0x0BE4 || d->device_id == 0x0BEA || d->device_id == 0x0E09) {
            return "NVIDIA GF116 HDMI/DP HD Audio";
        }
        if (d->class_code == 0x03) return "NVIDIA GeForce GPU (VESA LFB)";
        if (d->class_code == 0x04 && d->subclass == 0x03) return "NVIDIA HD Audio Controller";
        return "NVIDIA PCIe Device";
    }
    if (d->vendor_id == 0x8086) {
        /* Intel Core i5-650 (Clarkdale) & Intel 5-Series (H55/H57/P55) Desktop */
        if (d->device_id == 0x0040 || d->device_id == 0x0044) return "Intel Clarkdale DRAM (i5-650)";
        if (d->device_id == 0x0041) return "Intel Clarkdale PCIe x16 Root";
        if (d->device_id == 0x3B02 || d->device_id == 0x3B06 || d->device_id == 0x3B08 ||
            d->device_id == 0x3B0A || d->device_id == 0x3B16) return "Intel 5-Series H55/P55 LPC";
        if (d->device_id == 0x3B22 || d->device_id == 0x3B23 || d->device_id == 0x3B29 ||
            d->device_id == 0x3B2F) return "Intel 5-Series SATA AHCI";
        if (d->device_id == 0x3B30) return "Intel 5-Series SMBus Controller";
        if (d->device_id == 0x3B34 || d->device_id == 0x3B3C) return "Intel 5-Series USB 2.0 EHCI";
        if (d->device_id == 0x3B56) return "Intel 5-Series HD Audio";
        if (d->device_id == 0x2A00) return "Intel GM965/GL960 Host Bridge";
        if (d->device_id == 0x2A02 || d->device_id == 0x2A03 || d->device_id == 0x2A12) return "Intel GMA X3100 Graphics";
        if (d->device_id == 0x284B) return "Intel ICH8M HD Audio";
        if (d->device_id == 0x283E) return "Intel ICH8M SMBus Controller";
        if (d->device_id == 0x2815) return "Intel ICH8M LPC Bridge";
        if (d->device_id == 0x2836 || d->device_id == 0x283A) return "Intel ICH8M USB 2.0 EHCI";
        if (d->device_id >= 0x2830 && d->device_id <= 0x2835) return "Intel ICH8M USB 1.1 UHCI";
        if (d->device_id == 0x2829) return "Intel ICH8M SATA AHCI";
        if (d->device_id == 0x2850) return "Intel ICH8M PATA IDE";
        /* Intel Atom Z3735G Bay Trail-T (CCE TF74W Tablet) */
        if (d->device_id == 0x0F00) return "Intel Bay Trail SoC (TF74W)";
        if (d->device_id == 0x0F31) return "Intel HD Graphics (Bay Trail)";
        if (d->device_id == 0x0F35) return "Intel Bay Trail USB 3.0 xHCI";
        if (d->device_id == 0x0F34) return "Intel Bay Trail USB 2.0 EHCI";
        if (d->device_id == 0x0F28) return "Intel Bay Trail SST Audio (LPE)";
        if (d->device_id == 0x0F04) return "Intel Bay Trail HD Audio";
        if (d->device_id == 0x0F1C) return "Intel Bay Trail LPC Bridge";
        if (d->device_id == 0x0F12) return "Intel Bay Trail SMBus";
        if (d->device_id == 0x0F14 || d->device_id == 0x0F15 || d->device_id == 0x0F16 || d->device_id == 0x0F50) {
            return "Intel Bay Trail eMMC/SDIO Host";
        }
        if (d->device_id >= 0x0F41 && d->device_id <= 0x0F47) return "Intel Bay Trail Serial IO I2C";
        /* Intel Gigabit Ethernet (e1000 / e1000e / I217 / I218 / I219) */
        if (d->device_id == 0x100E || d->device_id == 0x100F) return "Intel e1000 Gigabit Ethernet";
        if (d->device_id == 0x10D3 || d->device_id == 0x10EA || d->device_id == 0x10F5)
            return "Intel e1000e / 8257x Ethernet";
        if (d->device_id == 0x1502 || d->device_id == 0x1503 || d->device_id == 0x153A ||
            d->device_id == 0x153B || d->device_id == 0x155A || d->device_id == 0x156F ||
            d->device_id == 0x1570 || d->device_id == 0x15B7 || d->device_id == 0x15B8 ||
            d->device_id == 0x15D7 || d->device_id == 0x15D8)
            return "Intel I217/I218/I219 GbE";
        /* Intel Wireless (Centrino / AC / Wi-Fi 6 AX) */
        if (d->device_id == 0x0082 || d->device_id == 0x0085 || d->device_id == 0x0887 ||
            d->device_id == 0x4222 || d->device_id == 0x422B || d->device_id == 0x4230 ||
            d->device_id == 0x4232 || d->device_id == 0x4235 || d->device_id == 0x4238 || d->device_id == 0x4239)
            return "Intel Centrino Wireless-N";
        if (d->device_id == 0x08B1 || d->device_id == 0x08B2 || d->device_id == 0x095A ||
            d->device_id == 0x24F3 || d->device_id == 0x24FD || d->device_id == 0x2526 ||
            d->device_id == 0x3165 || d->device_id == 0x3166 || d->device_id == 0x9DF0 || d->device_id == 0xA370)
            return "Intel Dual Band AC Wi-Fi";
        if (d->device_id == 0x2723 || d->device_id == 0x2725 || d->device_id == 0x06F0 || d->device_id == 0x51F0)
            return "Intel Wi-Fi 6 AX200/AX210";
        if (d->class_code == 0x06 && d->subclass == 0x00) return "Intel Host Bridge";
        if (d->class_code == 0x06 && d->subclass == 0x01) return "Intel LPC / ICH8M Southbridge";
        if (d->class_code == 0x03) return "Intel Video Controller";
        if (d->class_code == 0x0C && d->subclass == 0x03) {
            if (d->prog_if == 0x30) return "Intel USB 3.0 xHCI Controller";
            return "Intel USB Controller";
        }
        if (d->class_code == 0x0C && d->subclass == 0x05) return "Intel SMBus Controller";
        if (d->class_code == 0x0C && d->subclass == 0x80) return "Intel Serial IO (I2C/SPI)";
        if (d->class_code == 0x04 && d->subclass == 0x03) return "Intel HD Audio";
        if (d->class_code == 0x04 && d->subclass == 0x01) return "Intel SST Audio (LPE)";
        if (d->class_code == 0x01 && d->subclass == 0x08) return "Intel NVMe SSD Controller";
        if (d->class_code == 0x01 && d->subclass == 0x06) return "Intel SATA AHCI Controller";
        if (d->class_code == 0x01) return "Intel SATA/PATA Storage";
        return "Intel Chipset Device";
    }
    if (d->class_code == 0x02 && d->subclass == 0x00) return "Ethernet Controller";
    if (d->class_code == 0x02 && d->subclass == 0x80) return "Wi-Fi Wireless Controller";
    if (d->class_code == 0x03) return "VGA/GPU Display Controller";
    if (d->class_code == 0x01 && d->subclass == 0x08 && d->prog_if == 0x02) return "NVMe SSD (PCIe Storage)";
    if (d->class_code == 0x01 && d->subclass == 0x06) return "SATA AHCI Controller";
    if (d->class_code == 0x01) return "Storage Controller (IDE/SATA)";
    if (d->class_code == 0x08 && d->subclass == 0x05) return "SD/MMC Card Reader (SDHCI)";
    if (d->class_code == 0x08 && d->subclass == 0x80) return "Card Reader (MS/xD)";
    if (d->class_code == 0x0C && d->subclass == 0x00) return "IEEE 1394 FireWire";
    if (d->class_code == 0x0C && d->subclass == 0x03) {
        if (d->prog_if == 0x00) return "USB 1.1 UHCI Controller";
        if (d->prog_if == 0x10) return "USB 1.1 OHCI Controller";
        if (d->prog_if == 0x20) return "USB 2.0 EHCI Controller";
        if (d->prog_if == 0x30) return "USB 3.0 xHCI Controller";
        return "USB Controller";
    }
    if (d->class_code == 0x0C && d->subclass == 0x05) return "SMBus Controller";
    if (d->class_code == 0x04) return "Audio Controller";
    if (d->class_code == 0x06 && d->subclass == 0x07) return "CardBus Bridge";
    if (d->class_code == 0x06) return "PCI/ISA Bridge";
    return "PCI Device";
}

const char *pci_get_device_name(const pci_device_t *dev) {
    return dev ? pci_name(dev) : "Dispositivo";
}

void pci_print_devices(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== BARRAMENTO PCI (HARDWARE REAL DETECTADO) ===\n", t->accent);
    vga_puts("BDF      VEN :DEV  CLS IRQ DESCRICAO\n");
    for (int i = 0; i < g_dev_count; i++) {
        const pci_device_t *d = &g_devs[i];
        vga_print_hex(d->bus, 2); vga_putc(':');
        vga_print_hex(d->slot, 2); vga_putc('.');
        vga_print_hex(d->func, 1); vga_puts("  ");
        vga_print_hex(d->vendor_id, 4); vga_putc(':');
        vga_print_hex(d->device_id, 4); vga_putc(' ');
        vga_print_hex(d->class_code, 2); vga_putc(' ');
        if (d->irq_line < 10) vga_putc(' ');
        vga_print_dec(d->irq_line);
        vga_puts("  ");
        vga_puts(pci_name(d));
        vga_putc('\n');
    }
    vga_puts("Total: "); vga_print_dec((uint32_t)g_dev_count); vga_puts(" dispositivos PCI.\n");
}

void pci_print_wifi_report(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== DIAGNOSTICO WI-FI (COMPAQ PRESARIO C700) ===\n", t->accent);
    int found = 0;
    for (int i = 0; i < g_dev_count; i++) {
        const pci_device_t *d = &g_devs[i];
        if ((d->class_code == 0x02 && d->subclass == 0x80) ||
            d->vendor_id == 0x168C || d->vendor_id == 0x14E4) {
            found = 1;
            vga_puts("Placa Wi-Fi encontrada: ");
            vga_print_hex(d->vendor_id, 4); vga_putc(':');
            vga_print_hex(d->device_id, 4); vga_puts(" -> ");
            vga_puts(pci_name(d)); vga_putc('\n');
        }
    }
    if (!found) {
        vga_puts_color("Nenhuma placa Wi-Fi PCIe detectada.\n", t->warn);
    }
    vga_puts("\nNota: Conexao de Internet nativa ativa via cabo RJ-45\n");
    vga_puts("      (Realtek RTL8139 / RTL8101E / RTL8136 / RTL8168).\n");
    vga_puts("      Placas Atheros/Broadcom antigas exigem firmware WPA2\n");
    vga_puts("      fechado; use cabo Ethernet no roteador para navegar!\n");
}
