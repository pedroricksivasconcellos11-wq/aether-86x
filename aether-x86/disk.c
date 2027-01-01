/*
 * Aether-x86 OS - Protected Block Device Layer (Stage 2)
 * Reads partition tables, identifies Aether media vs internal HDDs, and strictly
 * blocks writes to any internal HDD until the user explicitly confirms.
 */
#include "disk.h"
#include "ata.h"
#include "usb_net.h"
#include "string.h"

static disk_dev_t g_devs[DISK_MAX_DEVS];
static int        g_dev_count = 0;
static char       g_last_err[96] = "";

static bool mbr_has_aether_sig(const uint8_t *mbr) {
    if (mbr[510] != 0x55U || mbr[511] != 0xAAU) return false;
    for (int i = 0; i <= 490; i++) {
        if (mbr[i] == 'A' && memcmp(mbr + i, "Aether-x86", 10) == 0) {
            return true;
        }
    }
    return false;
}

static bool sector_is_fat32_vbr(const uint8_t *sec) {
    if (sec[510] != 0x55U || sec[511] != 0xAAU) return false;
    uint16_t bps = (uint16_t)sec[11] | ((uint16_t)sec[12] << 8);
    if (bps != 512U) return false;
    return (memcmp(sec + 82, "FAT32   ", 8) == 0);
}

static uint32_t rd32_le(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static bool gpt_name_is_aether(const uint8_t *name72) {
    /* UTF-16LE case-insensitive match for "AETHER" prefix */
    static const char sig[6] = { 'A', 'E', 'T', 'H', 'E', 'R' };
    for (int i = 0; i < 6; i++) {
        uint8_t c = name72[i * 2];
        if (name72[i * 2 + 1] != 0) return false;
        if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 32);
        if (c != (uint8_t)sig[i]) return false;
    }
    return true;
}

static bool disk_raw_read(const disk_dev_t *d, uint32_t lba, uint8_t count, void *buf) {
    if (!d || !d->present) return false;
    if (d->usb_idx >= 0) return usb_msc_read(d->usb_idx, lba, count, buf);
    return ata_read_sectors(d->ata_idx, lba, count, buf);
}

static bool disk_raw_write(const disk_dev_t *d, uint32_t lba, uint8_t count, const void *buf) {
    if (!d || !d->present) return false;
    if (d->usb_idx >= 0) return usb_msc_write(d->usb_idx, lba, count, buf);
    return ata_write_sectors(d->ata_idx, lba, count, buf);
}

static void disk_probe_geometry(disk_dev_t *d) {
    uint8_t sec[512];
    uint8_t vbr[512];
    uint8_t gpt[512];

    if (!disk_raw_read(d, 0, 1, sec)) {
        d->kind            = DISK_KIND_INTERNAL_HDD;
        d->write_confirmed = false;
        return;
    }

    bool is_aether = mbr_has_aether_sig(sec);
    bool has_gpt_pmbr = false;

    if (sec[510] == 0x55U && sec[511] == 0xAAU) {
        for (int p = 0; p < 4; p++) {
            const uint8_t *pe = sec + 446 + p * 16;
            if (pe[4] == 0xEEU) has_gpt_pmbr = true;
        }
    }

    /* 1. Try GPT (GUID Partition Table) at LBA 1 ("EFI PART") */
    if (has_gpt_pmbr && disk_raw_read(d, 1, 1, gpt) && memcmp(gpt, "EFI PART", 8) == 0) {
        uint32_t part_lba_lo = rd32_le(gpt + 72);
        uint32_t part_lba_hi = rd32_le(gpt + 76);
        uint32_t num_parts   = rd32_le(gpt + 80);
        uint32_t ent_sz      = rd32_le(gpt + 84);
        if (part_lba_hi == 0 && part_lba_lo >= 2U && ent_sz >= 128U && ent_sz <= 512U && (512U % ent_sz) == 0U) {
            if (num_parts > 32U) num_parts = 32U;
            uint32_t per_sec = 512U / ent_sz;
            uint32_t secs_to_scan = (num_parts + per_sec - 1U) / per_sec;
            for (uint32_t gs = 0; gs < secs_to_scan && !d->has_fat32; gs++) {
                if (!disk_raw_read(d, part_lba_lo + gs, 1, gpt)) break;
                for (uint32_t ei = 0; ei < per_sec; ei++) {
                    const uint8_t *ent = gpt + ei * ent_sz;
                    bool guid_zero = true;
                    for (int b = 0; b < 16; b++) {
                        if (ent[b] != 0) { guid_zero = false; break; }
                    }
                    if (guid_zero) continue;
                    uint32_t slba = rd32_le(ent + 32);
                    uint32_t shil = rd32_le(ent + 36);
                    uint32_t elba = rd32_le(ent + 40);
                    uint32_t ehil = rd32_le(ent + 44);
                    if (shil != 0 || ehil != 0 || slba < 34U || elba <= slba) continue;
                    uint32_t psec = elba - slba + 1U;
                    if (psec > 128U && disk_raw_read(d, slba, 1, vbr) && sector_is_fat32_vbr(vbr)) {
                        d->has_fat32     = true;
                        d->fat32_lba     = slba;
                        d->fat32_sectors = psec;
                        if (gpt_name_is_aether(ent + 56) || memcmp(vbr + 3, "AETHER32", 8) == 0) {
                            is_aether = true;
                        }
                        break;
                    }
                }
            }
        }
    }

    /* 2. Inspect MBR partition entries (0x1BE + p*16) for FAT32 (0x0B / 0x0C / 0xEF) */
    if (!d->has_fat32 && sec[510] == 0x55U && sec[511] == 0xAAU) {
        for (int p = 0; p < 4; p++) {
            const uint8_t *pe = sec + 446 + p * 16;
            uint8_t ptype = pe[4];
            uint32_t plba = rd32_le(pe + 8);
            uint32_t psec = rd32_le(pe + 12);
            if ((ptype == 0x0BU || ptype == 0x0CU || ptype == 0xEFU) && plba > 0 && psec > 128 &&
                disk_raw_read(d, plba, 1, vbr) && sector_is_fat32_vbr(vbr)) {
                d->has_fat32     = true;
                d->fat32_lba     = plba;
                d->fat32_sectors = psec;
                if (memcmp(vbr + 3, "AETHER32", 8) == 0) is_aether = true;
                break;
            }
        }
    }

    /* 3. Fallback: superfloppy FAT32 directly at LBA 0 */
    if (!d->has_fat32 && sector_is_fat32_vbr(sec)) {
        d->has_fat32     = true;
        d->fat32_lba     = 0;
        d->fat32_sectors = d->total_sectors;
        if (memcmp(sec + 3, "AETHER32", 8) == 0) is_aether = true;
    }

    d->kind            = is_aether ? DISK_KIND_AETHER_IMG : DISK_KIND_INTERNAL_HDD;
    d->write_confirmed = is_aether ? true : false;
}

static bool disk_add_usb_devs(void) {
    bool added = false;
    int uc = usb_msc_count();
    for (int u = 0; u < uc; u++) {
        bool already = false;
        for (int j = 0; j < g_dev_count; j++) {
            if (g_devs[j].present && g_devs[j].usb_idx == u) {
                already = true;
                break;
            }
        }
        if (already) continue;

        int slot = -1;
        for (int j = 0; j < g_dev_count; j++) {
            if (!g_devs[j].present && g_devs[j].usb_idx >= 0) {
                slot = j;
                break;
            }
        }
        if (slot < 0) {
            if (g_dev_count >= DISK_MAX_DEVS) break;
            slot = g_dev_count++;
        }

        uint32_t sects = 0;
        char model[44];
        memset(model, 0, sizeof(model));
        if (!usb_msc_get_info(u, &sects, model, (int)sizeof(model))) continue;

        disk_dev_t *d = &g_devs[slot];
        memset(d, 0, sizeof(*d));
        d->present       = true;
        d->ata_idx       = -1;
        d->usb_idx       = u;
        d->removable     = true;
        d->total_sectors = sects;
        d->total_mb      = (uint32_t)((uint64_t)sects / 2048U);
        k_strcpy(d->name, "usb?");
        d->name[3] = (char)('0' + (u % 10));
        k_strncpy(d->model, model[0] ? model : "USB Pendrive", sizeof(d->model) - 1U);

        disk_probe_geometry(d);
        added = true;
    }
    return added;
}

void disk_init(void) {
    memset(g_devs, 0, sizeof(g_devs));
    g_dev_count = 0;
    g_last_err[0] = '\0';

    ata_init();
    int ac = ata_drive_count();
    for (int i = 0; i < ac && g_dev_count < DISK_MAX_DEVS; i++) {
        const ata_drive_info_t *ai = ata_get_info(i);
        if (!ai) continue;

        disk_dev_t *d = &g_devs[g_dev_count];
        memset(d, 0, sizeof(*d));
        d->present       = true;
        d->ata_idx       = i;
        d->usb_idx       = -1;
        d->removable     = ai->removable;
        d->total_sectors = ai->sectors28;
        d->total_mb      = (uint32_t)((uint64_t)ai->sectors28 / 2048U);
        k_strcpy(d->name, "hd?");
        d->name[2] = (char)('a' + (ai->channel * 2 + ai->drive));
        k_strncpy(d->model, ai->model, sizeof(d->model) - 1U);

        disk_probe_geometry(d);
        g_dev_count++;
    }

    usb_msc_init_bus(false);
    (void)disk_add_usb_devs();
}

bool disk_refresh_usb(void) {
    usb_msc_init_bus(false);
    /* Mark disconnected USB drives inactive so hot-replug can reuse slots */
    for (int j = 0; j < g_dev_count; j++) {
        if (g_devs[j].present && g_devs[j].usb_idx >= 0) {
            uint32_t s = 0;
            if (!usb_msc_get_info(g_devs[j].usb_idx, &s, NULL, 0)) {
                g_devs[j].present = false;
                g_devs[j].has_fat32 = false;
            }
        }
    }
    return disk_add_usb_devs();
}

int disk_count(void) {
    return g_dev_count;
}

const disk_dev_t *disk_get(int idx) {
    if (idx < 0 || idx >= g_dev_count || !g_devs[idx].present) return NULL;
    return &g_devs[idx];
}

bool disk_needs_confirmation(int idx) {
    if (idx < 0 || idx >= g_dev_count || !g_devs[idx].present) return false;
    return (g_devs[idx].kind == DISK_KIND_INTERNAL_HDD && !g_devs[idx].write_confirmed);
}

bool disk_can_write(int idx) {
    if (idx < 0 || idx >= g_dev_count || !g_devs[idx].present) return false;
    return g_devs[idx].write_confirmed;
}

void disk_confirm_internal_write(int idx, bool allow) {
    if (idx < 0 || idx >= g_dev_count || !g_devs[idx].present) return;
    if (g_devs[idx].kind == DISK_KIND_AETHER_IMG) {
        g_devs[idx].write_confirmed = true;
    } else {
        g_devs[idx].write_confirmed = allow;
    }
}

const char *disk_get_last_err(void) {
    return g_last_err;
}

bool disk_read(int idx, uint32_t lba, uint8_t count, void *buf) {
    if (idx < 0 || idx >= g_dev_count || !g_devs[idx].present) {
        k_strcpy(g_last_err, "Unidade de disco invalida.");
        return false;
    }
    if (!disk_raw_read(&g_devs[idx], lba, count, buf)) {
        k_strcpy(g_last_err, g_devs[idx].usb_idx >= 0 ? "Erro de leitura USB no setor." : "Erro de leitura ATA no setor.");
        return false;
    }
    return true;
}

bool disk_write(int idx, uint32_t lba, uint8_t count, const void *buf) {
    if (idx < 0 || idx >= g_dev_count || !g_devs[idx].present) {
        k_strcpy(g_last_err, "Unidade de disco invalida.");
        return false;
    }
    const disk_dev_t *d = &g_devs[idx];
    if (!d->write_confirmed) {
        k_strcpy(g_last_err, "HD interno protegido! Confirme gravacao antes.");
        return false;
    }
    /* Guard: NEVER allow FAT32/OS file writes to touch Aether MBR/kernel/VBE/OTA (LBA 0..2047) */
    if (d->kind == DISK_KIND_AETHER_IMG && d->has_fat32 && d->fat32_lba >= 2048U) {
        if (lba < d->fat32_lba || (uint64_t)lba + count > (uint64_t)d->fat32_lba + d->fat32_sectors) {
            k_strcpy(g_last_err, "Bloqueado: escrita fora da particao FAT32.");
            return false;
        }
    }
    if (!disk_raw_write(d, lba, count, buf)) {
        k_strcpy(g_last_err, d->usb_idx >= 0 ? "Erro de escrita USB no setor." : "Erro de escrita ATA no setor.");
        return false;
    }
    return true;
}
