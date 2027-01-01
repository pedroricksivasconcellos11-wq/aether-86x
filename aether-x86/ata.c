/*
 * Aether-x86 OS - ATA/IDE PIO 28-bit LBA Driver (Stage 2)
 * Probes Primary/Secondary IDE channels (Master/Slave) safely.
 */
#include "ata.h"
#include "io.h"
#include "pci.h"
#include "string.h"

static ata_drive_info_t g_ata[ATA_MAX_DRIVES];
static int g_ata_count = 0;
static atapi_drive_info_t g_atapi[ATA_MAX_DRIVES];
static int g_atapi_count = 0;

static void ata_400ns_delay(uint16_t ctrl) {
    (void)inb(ctrl);
    (void)inb(ctrl);
    (void)inb(ctrl);
    (void)inb(ctrl);
}

static bool ata_wait_not_bsy(uint16_t io, uint32_t spin) {
    while (spin--) {
        uint8_t st = inb((uint16_t)(io + 7U));
        if (st == 0xFFU) return false;
        if ((st & 0x80U) == 0) return true;
        cpu_pause();
    }
    return false;
}

static bool ata_wait_drq_or_err(uint16_t io, uint32_t spin) {
    while (spin--) {
        uint8_t st = inb((uint16_t)(io + 7U));
        if (st == 0xFFU) return false;
        if (st & 0x01U) return false; /* ERR */
        if (st & 0x20U) return false; /* DF */
        if ((st & 0x80U) == 0 && (st & 0x08U) != 0) return true;
        cpu_pause();
    }
    return false;
}

static void ata_extract_model(const uint16_t *id, char *dst) {
    int mi = 0;
    for (int w = 27; w <= 46; w++) {
        char hi = (char)((id[w] >> 8) & 0xFFU);
        char lo = (char)(id[w] & 0xFFU);
        dst[mi++] = hi ? hi : ' ';
        dst[mi++] = lo ? lo : ' ';
    }
    dst[mi] = '\0';
    while (mi > 0 && dst[mi - 1] == ' ') dst[--mi] = '\0';
}

static bool ata_port_already_seen(uint16_t io, uint8_t drv) {
    for (int i = 0; i < g_ata_count; i++) {
        if (g_ata[i].present && g_ata[i].io_base == io && g_ata[i].drive == drv) return true;
    }
    for (int i = 0; i < g_atapi_count; i++) {
        if (g_atapi[i].present && g_atapi[i].io_base == io && g_atapi[i].drive == drv) return true;
    }
    return false;
}

static void ata_probe_port(uint8_t ch, uint16_t io, uint16_t ctrl, uint8_t drv) {
    if (io == 0U || ctrl == 0U || ata_port_already_seen(io, drv)) return;

    /* Disable ATA interrupts (nIEN = 1) */
    outb(ctrl, 0x02U);
    outb((uint16_t)(io + 6U), (uint8_t)(0xA0U | (drv << 4)));
    ata_400ns_delay(ctrl);

    if (inb((uint16_t)(io + 7U)) == 0xFFU) return; /* Floating bus */

    outb((uint16_t)(io + 2U), 0);
    outb((uint16_t)(io + 3U), 0);
    outb((uint16_t)(io + 4U), 0);
    outb((uint16_t)(io + 5U), 0);
    outb((uint16_t)(io + 7U), 0xECU); /* IDENTIFY DEVICE */
    ata_400ns_delay(ctrl);

    uint8_t st = inb((uint16_t)(io + 7U));
    if (st == 0) return;

    if (!ata_wait_not_bsy(io, 200000U)) return;

    /* Check ATAPI optical drive signature (0x14 / 0xEB) */
    uint8_t cl = inb((uint16_t)(io + 4U));
    uint8_t chb = inb((uint16_t)(io + 5U));
    if (cl == 0x14U && chb == 0xEBU) {
        if (g_atapi_count >= ATA_MAX_DRIVES) return;
        outb((uint16_t)(io + 7U), 0xA1U); /* IDENTIFY PACKET DEVICE */
        ata_400ns_delay(ctrl);
        if (!ata_wait_not_bsy(io, 200000U) || !ata_wait_drq_or_err(io, 200000U)) return;
        uint16_t id[256];
        for (int i = 0; i < 256; i++) id[i] = inw(io);
        atapi_drive_info_t *od = &g_atapi[g_atapi_count++];
        memset(od, 0, sizeof(*od));
        od->present   = true;
        od->channel   = ch;
        od->drive     = drv;
        od->io_base   = io;
        od->ctrl_base = ctrl;
        ata_extract_model(id, od->model);
        if (!od->model[0]) k_strcpy(od->model, "ATAPI CD/DVD-RW");
        return;
    }
    if (cl != 0 || chb != 0) return;

    if (!ata_wait_drq_or_err(io, 200000U)) return;

    uint16_t id[256];
    for (int i = 0; i < 256; i++) {
        id[i] = inw(io);
    }

    uint32_t secs = ((uint32_t)id[61] << 16) | (uint32_t)id[60];
    if (secs == 0) return;

    int slot = g_ata_count;
    if (slot >= ATA_MAX_DRIVES) return;

    ata_drive_info_t *info = &g_ata[slot];
    memset(info, 0, sizeof(*info));
    info->present   = true;
    info->removable = (id[0] & 0x0080U) != 0;
    info->channel   = ch;
    info->drive     = drv;
    info->io_base   = io;
    info->ctrl_base = ctrl;
    info->sectors28 = secs;

    ata_extract_model(id, info->model);
    if (!info->model[0]) k_strcpy(info->model, "ATA Disk");

    g_ata_count++;
}

void ata_init(void) {
    memset(g_ata, 0, sizeof(g_ata));
    memset(g_atapi, 0, sizeof(g_atapi));
    g_ata_count = 0;
    g_atapi_count = 0;

    /* 1. Legacy Primary / Secondary IDE ports */
    static const uint16_t leg_io[2]   = { 0x1F0U, 0x170U };
    static const uint16_t leg_ctrl[2] = { 0x3F6U, 0x376U };
    for (uint8_t ch = 0; ch < 2; ch++) {
        for (uint8_t drv = 0; drv < 2; drv++) {
            ata_probe_port(ch, leg_io[ch], leg_ctrl[ch], drv);
        }
    }

    /* 2. PCI Native IDE controllers (Intel H55 / ICH / SATA Legacy-Native IDE) */
    uint8_t next_ch = 2U;
    int pcnt = pci_get_count();
    for (int i = 0; i < pcnt; i++) {
        const pci_device_t *dev = pci_get_device(i);
        if (!dev || dev->class_code != 0x01U || dev->subclass != 0x01U) continue;
        /* Only probe BAR0..BAR3 when the channel is actually in PCI Native mode */
        bool prim_native = (dev->prog_if & 0x01U) != 0U;
        bool sec_native  = (dev->prog_if & 0x04U) != 0U;
        if (!prim_native && !sec_native) continue;

        uint16_t p_io = 0U, p_ctrl = 0U;
        if (prim_native) {
            uint32_t raw0 = dev->bar[0];
            uint32_t raw1 = dev->bar[1];
            if (raw0 != 0xFFFFFFFFU && raw1 != 0xFFFFFFFFU &&
                (raw0 & 1U) != 0U && (raw1 & 1U) != 0U) {
                uint16_t io   = (uint16_t)(raw0 & ~3U);
                uint16_t ctrl = (uint16_t)((raw1 & ~3U) + 2U);
                if (io != 0U && ctrl != 2U && io != 0x1F0U && io != 0x170U) {
                    p_io = io;
                    p_ctrl = ctrl;
                    for (uint8_t drv = 0; drv < 2; drv++) ata_probe_port(next_ch, p_io, p_ctrl, drv);
                    next_ch++;
                }
            }
        }
        if (sec_native) {
            uint32_t raw2 = dev->bar[2];
            uint32_t raw3 = dev->bar[3];
            if (raw2 != 0xFFFFFFFFU && raw3 != 0xFFFFFFFFU &&
                (raw2 & 1U) != 0U && (raw3 & 1U) != 0U) {
                uint16_t io   = (uint16_t)(raw2 & ~3U);
                uint16_t ctrl = (uint16_t)((raw3 & ~3U) + 2U);
                if (io != 0U && ctrl != 2U && io != 0x170U && io != 0x1F0U && io != p_io) {
                    for (uint8_t drv = 0; drv < 2; drv++) ata_probe_port(next_ch, io, ctrl, drv);
                    next_ch++;
                }
            }
        }
    }
}

int ata_drive_count(void) {
    return g_ata_count;
}

const ata_drive_info_t *ata_get_info(int idx) {
    if (idx < 0 || idx >= g_ata_count || !g_ata[idx].present) return NULL;
    return &g_ata[idx];
}

int atapi_drive_count(void) {
    return g_atapi_count;
}

const atapi_drive_info_t *atapi_get_info(int idx) {
    if (idx < 0 || idx >= g_atapi_count || !g_atapi[idx].present) return NULL;
    return &g_atapi[idx];
}

bool atapi_eject(int idx) {
    if (idx < 0 || idx >= g_atapi_count || !g_atapi[idx].present) return false;
    const atapi_drive_info_t *od = &g_atapi[idx];
    uint16_t io   = od->io_base;
    uint16_t ctrl = od->ctrl_base;

    uint32_t irq = irq_save();
    outb(ctrl, 0x02U);
    outb((uint16_t)(io + 6U), (uint8_t)(0xA0U | (od->drive << 4)));
    ata_400ns_delay(ctrl);
    if (!ata_wait_not_bsy(io, 300000U)) { irq_restore(irq); return false; }

    outb((uint16_t)(io + 1U), 0x00U); /* PIO */
    outb((uint16_t)(io + 4U), 12U);   /* Byte count low */
    outb((uint16_t)(io + 5U), 0x00U); /* Byte count high */
    outb((uint16_t)(io + 7U), 0xA0U); /* PACKET */
    if (!ata_wait_drq_or_err(io, 300000U)) { irq_restore(irq); return false; }

    /* SCSI START STOP UNIT (0x1B): LoEj=1, Start=0 -> Eject tray */
    static const uint16_t cdb[6] = { 0x001BU, 0x0000U, 0x0002U, 0x0000U, 0x0000U, 0x0000U };
    for (int i = 0; i < 6; i++) outw(io, cdb[i]);
    (void)ata_wait_not_bsy(io, 500000U);
    irq_restore(irq);
    return true;
}

static bool ata_select_lba28(const ata_drive_info_t *d, uint32_t lba, uint8_t count, uint8_t cmd) {
    uint16_t io   = d->io_base;
    uint16_t ctrl = d->ctrl_base;
    outb(ctrl, 0x02U);
    if (!ata_wait_not_bsy(io, 300000U)) return false;

    outb((uint16_t)(io + 6U), (uint8_t)(0xE0U | (d->drive << 4) | ((lba >> 24) & 0x0FU)));
    ata_400ns_delay(ctrl);
    outb((uint16_t)(io + 1U), 0x00U);
    outb((uint16_t)(io + 2U), count);
    outb((uint16_t)(io + 3U), (uint8_t)(lba & 0xFFU));
    outb((uint16_t)(io + 4U), (uint8_t)((lba >> 8) & 0xFFU));
    outb((uint16_t)(io + 5U), (uint8_t)((lba >> 16) & 0xFFU));
    outb((uint16_t)(io + 7U), cmd);
    return true;
}

bool ata_read_sectors(int idx, uint32_t lba, uint8_t count, void *buf) {
    if (idx < 0 || idx >= g_ata_count || !buf || count == 0) return false;
    const ata_drive_info_t *d = &g_ata[idx];
    if (!d->present || lba >= d->sectors28 || (uint64_t)lba + count > d->sectors28) return false;
    if (lba > 0x0FFFFFFFU) return false;

    uint32_t irq = irq_save();
    if (!ata_select_lba28(d, lba, count, 0x20U)) {
        irq_restore(irq);
        return false;
    }

    uint16_t io = d->io_base;
    uint16_t *dst = (uint16_t *)buf;
    for (uint8_t s = 0; s < count; s++) {
        if (!ata_wait_drq_or_err(io, 400000U)) {
            irq_restore(irq);
            return false;
        }
        for (int w = 0; w < 256; w++) {
            dst[(uint32_t)s * 256U + (uint32_t)w] = inw(io);
        }
        ata_400ns_delay(d->ctrl_base);
    }
    irq_restore(irq);
    return true;
}

bool ata_write_sectors(int idx, uint32_t lba, uint8_t count, const void *buf) {
    if (idx < 0 || idx >= g_ata_count || !buf || count == 0) return false;
    const ata_drive_info_t *d = &g_ata[idx];
    if (!d->present || lba >= d->sectors28 || (uint64_t)lba + count > d->sectors28) return false;
    if (lba > 0x0FFFFFFFU) return false;

    uint32_t irq = irq_save();
    if (!ata_select_lba28(d, lba, count, 0x30U)) {
        irq_restore(irq);
        return false;
    }

    uint16_t io = d->io_base;
    const uint16_t *src = (const uint16_t *)buf;
    for (uint8_t s = 0; s < count; s++) {
        if (!ata_wait_drq_or_err(io, 400000U)) {
            irq_restore(irq);
            return false;
        }
        for (int w = 0; w < 256; w++) {
            outw(io, src[(uint32_t)s * 256U + (uint32_t)w]);
        }
        ata_400ns_delay(d->ctrl_base);
    }

    /* Flush drive write cache */
    outb((uint16_t)(io + 7U), 0xE7U);
    (void)ata_wait_not_bsy(io, 500000U);

    irq_restore(irq);
    return true;
}
