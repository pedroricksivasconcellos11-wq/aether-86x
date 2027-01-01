/*
 * Aether-x86 OS - Phase 7 PCI GPU / Display Controller Hardware Probe
 * Scans PCI Class 0x03 (Display Controller) devices and inspects vendor,
 * device ID, BAR0/BAR2 MMIO apertures, and driver readiness.
 */
#ifndef AETHER_GPU_PROBE_H
#define AETHER_GPU_PROBE_H

#include "types.h"

typedef struct {
    bool        present;
    uint8_t     bus;
    uint8_t     slot;
    uint8_t     func;
    uint16_t    vendor_id;
    uint16_t    device_id;
    uint8_t     subclass;
    uint32_t    bar0;
    uint32_t    bar1;
    uint32_t    bar2;
    const char *vendor_name;
    const char *model_hint;
    const char *driver_status;
} gpu_info_t;

void gpu_probe_scan(void);
int  gpu_probe_count(void);
const gpu_info_t *gpu_probe_get(int idx);
void gpu_probe_print(void);

#endif
