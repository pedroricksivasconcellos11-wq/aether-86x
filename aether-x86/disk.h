/*
 * Aether-x86 OS - Protected Block Device Layer (Stage 2)
 * Enforces strict write protection on internal HDDs unless explicitly confirmed.
 */
#ifndef AETHER_DISK_H
#define AETHER_DISK_H

#include "types.h"

#define DISK_MAX_DEVS 8

typedef enum {
    DISK_KIND_UNKNOWN = 0,
    DISK_KIND_AETHER_IMG,    /* Aether-x86 boot/FAT32 media (safe for Partition 2 writes) */
    DISK_KIND_INTERNAL_HDD   /* Non-Aether fixed HDD -> MUST NOT WRITE without user confirmation */
} disk_kind_t;

typedef struct {
    bool        present;
    int         ata_idx;
    int         usb_idx;    /* -1 for ATA/IDE, >= 0 for USB Mass Storage */
    disk_kind_t kind;
    bool        removable;
    bool        write_confirmed;
    bool        has_fat32;
    uint32_t    fat32_lba;
    uint32_t    fat32_sectors;
    uint32_t    total_sectors;
    uint32_t    total_mb;
    char        name[8];    /* e.g. "hda", "hdb", "usb0" */
    char        model[44];
} disk_dev_t;

void disk_init(void);
bool disk_refresh_usb(void);
int  disk_count(void);
const disk_dev_t *disk_get(int idx);
bool disk_can_write(int idx);
bool disk_needs_confirmation(int idx);
void disk_confirm_internal_write(int idx, bool allow);
const char *disk_get_last_err(void);

bool disk_read(int idx, uint32_t lba, uint8_t count, void *buf);
bool disk_write(int idx, uint32_t lba, uint8_t count, const void *buf);

#endif
