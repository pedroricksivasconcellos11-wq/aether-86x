/*
 * Aether-x86 OS - Phase 7 PCI GPU / Display Controller Hardware Probe
 */
#include "gpu_probe.h"
#include "pci.h"
#include "libc_shim.h"
#include "vga.h"

#define GPU_MAX 4

static gpu_info_t g_gpus[GPU_MAX];
static int        g_gpu_count = 0;

static const char *lookup_vendor(uint16_t vid) {
    switch (vid) {
        case 0x8086U: return "Intel";
        case 0x10DEU: return "NVIDIA";
        case 0x1002U: return "AMD/ATI";
        case 0x1234U: return "QEMU/Bochs/v86";
        case 0x15ADU: return "VMware";
        case 0x80EEU: return "VirtualBox";
        case 0x1AF4U: return "VirtIO";
        case 0x1B36U: return "Red Hat QXL";
        default:      return "Desconhecido";
    }
}

static const char *lookup_hint(uint16_t vid, uint16_t did) {
    if (vid == 0x8086U && (did == 0x2A02U || did == 0x2A03U))
        return "GMA X3100 (Compaq C700 / GM965)";
    if (vid == 0x8086U && (did == 0x27A2U || did == 0x27AEU))
        return "GMA 950 (i945GM)";
    if (vid == 0x8086U) return "Intel Integrated Graphics";
    if (vid == 0x1234U && did == 0x1111U) return "Bochs/v86 VBE Framebuffer";
    if (vid == 0x15ADU) return "VMware SVGA II";
    if (vid == 0x80EEU) return "VirtualBox VBoxVGA";
    if (vid == 0x10DEU) return "NVIDIA GeForce / Quadro";
    if (vid == 0x1002U) return "AMD/ATI Radeon";
    return "VGA / Display Controller generico";
}

void gpu_probe_scan(void) {
    g_gpu_count = 0;
    int n = pci_get_count();
    for (int i = 0; i < n && g_gpu_count < GPU_MAX; i++) {
        const pci_device_t *d = pci_get_device(i);
        if (!d || d->class_code != 0x03U) continue;
        gpu_info_t *g = &g_gpus[g_gpu_count++];
        g->present       = true;
        g->bus           = d->bus;
        g->slot          = d->slot;
        g->func          = d->func;
        g->vendor_id     = d->vendor_id;
        g->device_id     = d->device_id;
        g->subclass      = d->subclass;
        g->bar0          = d->bar[0];
        g->bar1          = d->bar[1];
        g->bar2          = d->bar[2];
        g->vendor_name   = lookup_vendor(d->vendor_id);
        g->model_hint    = lookup_hint(d->vendor_id, d->device_id);
        g->driver_status = "VESA/GOP ativo (sem aceleracao 3D/OpenGL/D3D)";
    }
}

int gpu_probe_count(void) {
    return g_gpu_count;
}

const gpu_info_t *gpu_probe_get(int idx) {
    if (idx < 0 || idx >= g_gpu_count) return NULL;
    return &g_gpus[idx];
}

void gpu_probe_print(void) {
    if (g_gpu_count == 0) gpu_probe_scan();
    vga_puts_color("=== HARDWARE DE VIDEO / GPU (PCI CLASS 0x03) ===\n", VGA_LIGHT_CYAN);
    if (g_gpu_count == 0) {
        vga_puts("Nenhuma GPU PCI detectada (verifique lspci).\n");
        return;
    }
    char line[112];
    for (int i = 0; i < g_gpu_count; i++) {
        const gpu_info_t *g = &g_gpus[i];
        aether_snprintf(line, sizeof(line),
            "[%d] %02X:%02X.%X  %04X:%04X  %s - %s\n",
            i, g->bus, g->slot, g->func,
            g->vendor_id, g->device_id,
            g->vendor_name, g->model_hint);
        vga_puts_color(line, VGA_LIGHT_GREEN);
        aether_snprintf(line, sizeof(line),
            "    BAR0=0x%08X  BAR1=0x%08X  BAR2=0x%08X\n",
            g->bar0, g->bar1, g->bar2);
        vga_puts(line);
        aether_snprintf(line, sizeof(line), "    Driver: %s\n", g->driver_status);
        vga_puts_color(line, VGA_YELLOW);
    }
}
