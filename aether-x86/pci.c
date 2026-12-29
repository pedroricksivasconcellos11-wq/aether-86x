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
        if (d->device_id == 0x8168) return "Realtek RTL8168 Gigabit Ethernet";
        if (d->device_id == 0x8169) return "Realtek RTL8169 Gigabit Ethernet";
        return "Realtek Network Device";
    }
    if (d->vendor_id == 0x168C) {
        if (d->device_id == 0x001C) return "Atheros AR5007EG/AR242x Wi-Fi";
        if (d->device_id == 0x0013) return "Atheros AR5212/AR5213 Wi-Fi";
        return "Atheros Wi-Fi (AR242x/AR5xxx)";
    }
    if (d->vendor_id == 0x14E4) {
        if (d->device_id == 0x4311 || d->device_id == 0x4312) return "Broadcom BCM4311/4312 Wi-Fi";
        if (d->device_id == 0x4315) return "Broadcom BCM4312 LP-PHY Wi-Fi";
        return "Broadcom Wi-Fi/NIC";
    }
    if (d->vendor_id == 0x1180) {
        if (d->class_code == 0x0C && d->subclass == 0x00) return "Ricoh IEEE 1394 FireWire";
        if (d->class_code == 0x08 && d->subclass == 0x05) return "Ricoh SD/MMC Host (SDHCI)";
        if (d->class_code == 0x08 && d->subclass == 0x80) return "Ricoh MS/xD Card Reader";
        if (d->class_code == 0x06 && d->subclass == 0x07) return "Ricoh CardBus Bridge";
        return "Ricoh Notebook Controller";
    }
    if (d->vendor_id == 0x8086) {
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
        if (d->device_id == 0x100E) return "Intel e1000 Ethernet (QEMU)";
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
        if (d->class_code == 0x01 && d->subclass == 0x06) return "Intel SATA AHCI Controller";
        if (d->class_code == 0x01) return "Intel SATA/PATA Storage";
        return "Intel Chipset Device";
    }
    if (d->class_code == 0x02 && d->subclass == 0x00) return "Ethernet Controller";
    if (d->class_code == 0x02 && d->subclass == 0x80) return "Wi-Fi Wireless Controller";
    if (d->class_code == 0x03) return "VGA/GPU Display Controller";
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
