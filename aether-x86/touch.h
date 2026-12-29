/*
 * Aether-x86 OS v3.15 - CCE TF74W / Bay Trail-T Capacitive Touchscreen Driver
 *
 * Bare-metal hardware support:
 *   - Intel Bay Trail Serial IO LPSS DesignWare APB I2C (PCI 8086:0F41..0F47)
 *   - Silead GSL1680 / GSL1688 (0x40) — CCE TF74W panel digitizer
 *     (reads BIOS-preloaded state 0xB0 or loads /SISTEMA/SILEAD.FW from FAT32)
 *   - Goodix GT911 / GT9xx (0x5D / 0x14) fallback
 *   - FocalTech FT5x06 / EDT (0x38) fallback
 */
#ifndef AETHER_TOUCH_H
#define AETHER_TOUCH_H

#include "types.h"

typedef enum {
    TOUCH_NONE      = 0,
    TOUCH_GSL1680   = 1,
    TOUCH_GOODIX911 = 2,
    TOUCH_FOCALTECH = 3
} touch_chip_t;

typedef struct {
    bool         i2c_ctrl_found;
    uint8_t      i2c_bus_count;
    uint8_t      active_bus_idx;
    uint8_t      i2c_addr7;
    touch_chip_t chip;
    bool         ready;
    bool         fw_loaded;
    bool         touching;
    int          raw_x;
    int          raw_y;
    int          max_raw_x;
    int          max_raw_y;
    bool         swap_xy;
    bool         inv_x;
    bool         inv_y;
    uint32_t     chip_id;
    uint32_t     events_count;
    char         desc[48];
} touch_info_t;

void touch_init(int screen_w, int screen_h);
void touch_set_bounds(int screen_w, int screen_h);
void touch_poll(void);
bool touch_is_ready(void);
bool touch_is_touching(void);
const touch_info_t *touch_get_info(void);
const char *touch_get_desc(void);
void touch_set_calibration(bool swap_xy, bool inv_x, bool inv_y);

#endif
