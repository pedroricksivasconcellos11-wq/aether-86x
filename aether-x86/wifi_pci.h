/*
 * Aether-x86 OS - Phase 10 PCI Wi-Fi Hardware Probe & Atheros AR5xxx Base Bring-Up
 * Discovers PCI/PCIe wireless NICs (Class 0x02, Subclass 0x80), wakes D0,
 * enables bus mastering, maps BAR0 MMIO safely via paging_map_mmio(),
 * reads Atheros AR5xxx (ath5k) SREV & hardware MAC, and exposes wifi_radio_ops_t.
 */
#ifndef AETHER_WIFI_PCI_H
#define AETHER_WIFI_PCI_H

#include "types.h"
#include "wifi_wpa2.h"

typedef struct {
    bool        present;
    uint8_t     bus;
    uint8_t     slot;
    uint8_t     func;
    uint16_t    vendor_id;
    uint16_t    device_id;
    uint8_t     irq_line;
    uint32_t    bar0;
    bool        bar0_is_io;
    uint32_t    reg0_sample;
    uint32_t    srev;
    bool        mac_valid;
    uint8_t     mac[6];
    const char *vendor_name;
    const char *chip_family;
    const char *driver_status;
} wifi_pci_info_t;

void wifi_pci_scan(void);
int  wifi_pci_count(void);
const wifi_pci_info_t *wifi_pci_get(int idx);
const wifi_radio_ops_t *wifi_pci_get_ops(void);
void wifi_pci_print(void);

#endif
