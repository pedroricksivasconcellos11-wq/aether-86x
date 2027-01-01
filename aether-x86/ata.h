/*
 * Aether-x86 OS - ATA/IDE PIO 28-bit LBA Driver (Stage 2)
 */
#ifndef AETHER_ATA_H
#define AETHER_ATA_H

#include "types.h"

#define ATA_MAX_DRIVES 6

typedef struct {
    bool     present;
    bool     removable;
    uint8_t  channel;   /* 0 = Primary, 1 = Secondary, 2+ = PCI Native IDE */
    uint8_t  drive;     /* 0 = Master, 1 = Slave */
    uint16_t io_base;
    uint16_t ctrl_base;
    uint32_t sectors28; /* Total 28-bit LBA sectors */
    char     model[44];
} ata_drive_info_t;

typedef struct {
    bool     present;
    uint8_t  channel;
    uint8_t  drive;
    uint16_t io_base;
    uint16_t ctrl_base;
    char     model[44];
} atapi_drive_info_t;

void ata_init(void);
int  ata_drive_count(void);
const ata_drive_info_t *ata_get_info(int idx);
bool ata_read_sectors(int idx, uint32_t lba, uint8_t count, void *buf);
bool ata_write_sectors(int idx, uint32_t lba, uint8_t count, const void *buf);

int  atapi_drive_count(void);
const atapi_drive_info_t *atapi_get_info(int idx);
bool atapi_eject(int idx);

#endif
