/*
 * Aether-x86 OS v2.0 - PCI Configuration Space Scanner
 */
#ifndef AETHER_PCI_H
#define AETHER_PCI_H

#include "types.h"

#define PCI_MAX_DEVICES 48

typedef struct {
    uint8_t  bus;
    uint8_t  slot;
    uint8_t  func;
    uint16_t vendor_id;
    uint16_t device_id;
    uint8_t  class_code;
    uint8_t  subclass;
    uint8_t  prog_if;
    uint8_t  irq_line;
    uint32_t bar[6];
} pci_device_t;

uint32_t pci_cfg_read32(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset);
uint16_t pci_cfg_read16(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset);
void     pci_cfg_write16(uint8_t bus, uint8_t slot, uint8_t func, uint8_t offset, uint16_t val);
void     pci_enable_bus_master(const pci_device_t *dev);
void     pci_wake_d0(const pci_device_t *dev);
void     pci_scan(void);
int      pci_get_count(void);
const pci_device_t *pci_get_device(int index);
const pci_device_t *pci_find_device(uint16_t vendor_id, uint16_t device_id);
const char *pci_get_device_name(const pci_device_t *dev);
void     pci_print_devices(void);
void     pci_print_wifi_report(void);

#endif
