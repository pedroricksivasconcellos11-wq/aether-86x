/*
 * Aether-x86 OS v3.15 - CCE TF74W / Bay Trail-T Capacitive Touchscreen Driver
 *
 * Implements bare-metal Synopsys DesignWare DW_apb_i2c host controller access
 * on Intel Atom Z3735G / Bay Trail-T (PCI 8086:0F41..0F47), plus non-blocking
 * probing & coordinate polling for Silead GSL1680 (0x40), Goodix GT911
 * (0x5D/0x14), and FocalTech FT5x06 (0x38).
 */
#include "touch.h"
#include "pci.h"
#include "paging.h"
#include "mouse.h"
#include "timer.h"
#include "fat32.h"
#include "kheap.h"
#include "string.h"
#include "cpu.h"

/* DesignWare APB I2C Register Offsets (byte offsets / 4 = uint32 index) */
#define DW_IC_CON            0x00U
#define DW_IC_TAR            0x04U
#define DW_IC_DATA_CMD       0x10U
#define DW_IC_SS_SCL_HCNT    0x14U
#define DW_IC_SS_SCL_LCNT    0x18U
#define DW_IC_FS_SCL_HCNT    0x1CU
#define DW_IC_FS_SCL_LCNT    0x20U
#define DW_IC_RAW_INTR_STAT  0x34U
#define DW_IC_CLR_INTR       0x40U
#define DW_IC_CLR_TX_ABRT    0x54U
#define DW_IC_ENABLE         0x6CU
#define DW_IC_STATUS         0x70U
#define DW_IC_ENABLE_STATUS  0x9CU
#define DW_IC_COMP_TYPE      0xFCU

/* Bay Trail LPSS private clocks/resets at BAR0 + 0x800 */
#define LPSS_PRV_CLOCKS      0x800U
#define LPSS_PRV_RESETS      0x804U

#define DW_IC_COMP_MAGIC     0x44570140U
#define DW_CON_MASTER_400K   0x0065U /* Master, 400kHz Fast, 7-bit, Restart, Slave dis */
#define DW_STAT_TFE          (1U << 2)
#define DW_STAT_TFNF         (1U << 1)
#define DW_STAT_RFNE         (1U << 3)
#define DW_STAT_ACTIVITY     (1U << 0)

#define MAX_I2C_BUSES        7

typedef struct {
    volatile uint32_t *mmio;
    uint32_t phys;
    uint8_t  bus_num;
} i2c_bus_t;

static i2c_bus_t    g_buses[MAX_I2C_BUSES];
static touch_info_t g_ti;
static int          g_scr_w = 1024;
static int          g_scr_h = 768;
static uint32_t     g_last_poll_ms = 0;

static inline void dw_pause(void) {
    __asm__ volatile("pause");
}

static inline uint32_t dw_rd(volatile uint32_t *m, uint32_t off) {
    return m[off >> 2];
}

static inline void dw_wr(volatile uint32_t *m, uint32_t off, uint32_t val) {
    m[off >> 2] = val;
}

static bool dw_set_enable(volatile uint32_t *m, bool en) {
    uint32_t want = en ? 1U : 0U;
    dw_wr(m, DW_IC_ENABLE, want);
    for (int i = 0; i < 400; i++) {
        uint32_t es = dw_rd(m, DW_IC_ENABLE_STATUS);
        if (es == 0xFFFFFFFFU) return false;
        if ((es & 1U) == want) return true;
        dw_pause();
    }
    return false;
}

static bool dw_init_bus(volatile uint32_t *m) {
    uint32_t comp = dw_rd(m, DW_IC_COMP_TYPE);
    if (comp == 0xFFFFFFFFU) {
        /* Try waking Intel Bay Trail LPSS reset/clock gate once */
        dw_wr(m, LPSS_PRV_RESETS, 0x03U);
        dw_wr(m, LPSS_PRV_CLOCKS, 0x80010001U);
        comp = dw_rd(m, DW_IC_COMP_TYPE);
    }
    if (comp != DW_IC_COMP_MAGIC) return false;

    if (!dw_set_enable(m, false)) return false;
    dw_wr(m, DW_IC_CON, DW_CON_MASTER_400K);
    /* Standard Bay Trail 100MHz IC_CLK timings for 400 kHz / 100 kHz */
    dw_wr(m, DW_IC_SS_SCL_HCNT, 430U);
    dw_wr(m, DW_IC_SS_SCL_LCNT, 500U);
    dw_wr(m, DW_IC_FS_SCL_HCNT, 80U);
    dw_wr(m, DW_IC_FS_SCL_LCNT, 150U);
    return true;
}

static bool dw_i2c_xfer(int bus_idx, uint8_t addr7,
                        const uint8_t *tx, int tx_len,
                        uint8_t *rx, int rx_len) {
    if (bus_idx < 0 || bus_idx >= (int)g_ti.i2c_bus_count) return false;
    volatile uint32_t *m = g_buses[bus_idx].mmio;
    if (!m) return false;

    if (!dw_set_enable(m, false)) return false;
    dw_wr(m, DW_IC_TAR, (uint32_t)(addr7 & 0x7FU));
    (void)dw_rd(m, DW_IC_CLR_INTR);
    if (!dw_set_enable(m, true)) return false;

    /* Transmit phase */
    for (int i = 0; i < tx_len; i++) {
        int tmo = 0;
        while ((dw_rd(m, DW_IC_STATUS) & DW_STAT_TFNF) == 0U) {
            if (dw_rd(m, DW_IC_RAW_INTR_STAT) & (1U << 6)) {
                (void)dw_rd(m, DW_IC_CLR_TX_ABRT);
                dw_set_enable(m, false);
                return false;
            }
            if (++tmo > 2500) {
                dw_set_enable(m, false);
                return false;
            }
            dw_pause();
        }
        uint32_t cmd = tx[i];
        if (i == tx_len - 1 && rx_len == 0) cmd |= (1U << 9); /* STOP */
        dw_wr(m, DW_IC_DATA_CMD, cmd);
    }

    /* Receive phase with repeated-START */
    for (int i = 0; i < rx_len; i++) {
        int tmo = 0;
        while ((dw_rd(m, DW_IC_STATUS) & DW_STAT_TFNF) == 0U) {
            if (dw_rd(m, DW_IC_RAW_INTR_STAT) & (1U << 6)) {
                (void)dw_rd(m, DW_IC_CLR_TX_ABRT);
                dw_set_enable(m, false);
                return false;
            }
            if (++tmo > 2500) {
                dw_set_enable(m, false);
                return false;
            }
            dw_pause();
        }
        uint32_t cmd = (1U << 8); /* READ */
        if (i == 0 && tx_len > 0) cmd |= (1U << 10); /* RESTART */
        if (i == rx_len - 1)      cmd |= (1U << 9);  /* STOP */
        dw_wr(m, DW_IC_DATA_CMD, cmd);

        tmo = 0;
        while ((dw_rd(m, DW_IC_STATUS) & DW_STAT_RFNE) == 0U) {
            uint32_t intr = dw_rd(m, DW_IC_RAW_INTR_STAT);
            if (intr == 0xFFFFFFFFU || (intr & (1U << 6))) {
                (void)dw_rd(m, DW_IC_CLR_TX_ABRT);
                dw_set_enable(m, false);
                return false;
            }
            if (++tmo > 3000) {
                dw_set_enable(m, false);
                return false;
            }
            dw_pause();
        }
        rx[i] = (uint8_t)(dw_rd(m, DW_IC_DATA_CMD) & 0xFFU);
    }

    /* Wait for bus idle if pure write */
    if (rx_len == 0) {
        for (int tmo = 0; tmo < 2500; tmo++) {
            uint32_t st = dw_rd(m, DW_IC_STATUS);
            if (dw_rd(m, DW_IC_RAW_INTR_STAT) & (1U << 6)) {
                (void)dw_rd(m, DW_IC_CLR_TX_ABRT);
                dw_set_enable(m, false);
                return false;
            }
            if ((st & DW_STAT_TFE) && !(st & DW_STAT_ACTIVITY)) break;
            dw_pause();
        }
    }

    return true;
}

static bool i2c_write_reg8(int bus, uint8_t addr, uint8_t reg, const uint8_t *data, int len) {
    uint8_t buf[33];
    if (len < 0 || len > 32) return false;
    buf[0] = reg;
    for (int i = 0; i < len; i++) buf[1 + i] = data[i];
    return dw_i2c_xfer(bus, addr, buf, 1 + len, NULL, 0);
}

static bool i2c_read_reg8(int bus, uint8_t addr, uint8_t reg, uint8_t *rx, int len) {
    return dw_i2c_xfer(bus, addr, &reg, 1, rx, len);
}

static bool i2c_read_reg16be(int bus, uint8_t addr, uint16_t reg16, uint8_t *rx, int len) {
    uint8_t reg[2] = { (uint8_t)(reg16 >> 8), (uint8_t)(reg16 & 0xFFU) };
    return dw_i2c_xfer(bus, addr, reg, 2, rx, len);
}

static bool i2c_write_reg16be(int bus, uint8_t addr, uint16_t reg16, uint8_t val) {
    uint8_t tx[3] = { (uint8_t)(reg16 >> 8), (uint8_t)(reg16 & 0xFFU), val };
    return dw_i2c_xfer(bus, addr, tx, 3, NULL, 0);
}

/* -------------------------------------------------------------------------- */
/* Silead GSL1680 (0x40) Support (CCE TF74W)                                  */
/* -------------------------------------------------------------------------- */
static bool gsl1680_write_u8(int bus, uint8_t reg, uint8_t v) {
    return i2c_write_reg8(bus, 0x40U, reg, &v, 1);
}

static void gsl1680_reset_and_start(int bus) {
    gsl1680_write_u8(bus, 0xE0U, 0x88U);
    timer_sleep_ms(10);
    gsl1680_write_u8(bus, 0xE4U, 0x04U);
    timer_sleep_ms(5);
    gsl1680_write_u8(bus, 0xBCU, 0x00U);
    gsl1680_write_u8(bus, 0xBDU, 0x00U);
    gsl1680_write_u8(bus, 0xBEU, 0x00U);
    gsl1680_write_u8(bus, 0xBFU, 0x00U);
    timer_sleep_ms(5);
    gsl1680_write_u8(bus, 0xE0U, 0x00U);
    timer_sleep_ms(20);
}

static bool gsl1680_try_load_fw_fat32(int bus) {
    uint32_t max_fw = 96U * 1024U;
    uint8_t *buf = (uint8_t *)kmalloc(max_fw);
    if (!buf) return false;
    uint32_t sz = 0;
    bool ok = fat32_read_file("/SISTEMA/SILEAD.FW", buf, max_fw, &sz);
    if (!ok) ok = fat32_read_file("/SILEAD.FW", buf, max_fw, &sz);
    if (!ok || sz < 16U || (sz % 8U) != 0U) {
        kfree(buf);
        return false;
    }

    /* Reset chip before page streaming */
    gsl1680_write_u8(bus, 0xE0U, 0x88U);
    timer_sleep_ms(10);
    gsl1680_write_u8(bus, 0xE4U, 0x04U);
    timer_sleep_ms(5);

    /* Standard GSL firmware format: { uint32_t offset, uint32_t val } pairs */
    uint32_t count = sz / 8U;
    for (uint32_t i = 0; i < count; i++) {
        const uint8_t *rec = buf + i * 8U;
        uint32_t off = (uint32_t)rec[0] | ((uint32_t)rec[1] << 8) |
                       ((uint32_t)rec[2] << 16) | ((uint32_t)rec[3] << 24);
        if (off == 0xF0U) {
            uint8_t page[4] = { rec[4], rec[5], rec[6], rec[7] };
            i2c_write_reg8(bus, 0x40U, 0xF0U, page, 4);
        } else {
            uint8_t val[4] = { rec[4], rec[5], rec[6], rec[7] };
            i2c_write_reg8(bus, 0x40U, (uint8_t)(off & 0xFFU), val, 4);
        }
    }
    kfree(buf);
    gsl1680_reset_and_start(bus);
    return true;
}

static bool probe_gsl1680(int bus) {
    uint8_t id[4] = {0}, fw[4] = {0};
    if (!i2c_read_reg8(bus, 0x40U, 0xFCU, id, 4)) return false;

    uint32_t cid = (uint32_t)id[0] | ((uint32_t)id[1] << 8) |
                   ((uint32_t)id[2] << 16) | ((uint32_t)id[3] << 24);
    if (cid == 0xFFFFFFFFU) return false;

    g_ti.chip = TOUCH_GSL1680;
    g_ti.active_bus_idx = (uint8_t)bus;
    g_ti.i2c_addr7 = 0x40U;
    g_ti.chip_id = cid;
    g_ti.max_raw_x = 1920; /* GSL1680 7" / 10" typical logical range */
    g_ti.max_raw_y = 1280;

    if (i2c_read_reg8(bus, 0x40U, 0xB0U, fw, 4) &&
        fw[0] == 0x5AU && fw[1] == 0x5AU && fw[2] == 0x5AU && fw[3] == 0x5AU) {
        g_ti.fw_loaded = true;
        g_ti.ready = true;
        k_strcpy(g_ti.desc, "Silead GSL1680 (I2C 0x40, FW Ativo)");
    } else if (gsl1680_try_load_fw_fat32(bus)) {
        g_ti.fw_loaded = true;
        g_ti.ready = true;
        k_strcpy(g_ti.desc, "Silead GSL1680 (SILEAD.FW carregado)");
    } else {
        /* Try soft start in case BIOS partially armed controller */
        gsl1680_reset_and_start(bus);
        if (i2c_read_reg8(bus, 0x40U, 0xB0U, fw, 4) &&
            fw[0] == 0x5AU && fw[1] == 0x5AU && fw[2] == 0x5AU && fw[3] == 0x5AU) {
            g_ti.fw_loaded = true;
            g_ti.ready = true;
            k_strcpy(g_ti.desc, "Silead GSL1680 (I2C 0x40, Wake OK)");
        } else {
            g_ti.fw_loaded = false;
            g_ti.ready = false;
            k_strcpy(g_ti.desc, "Silead GSL1680 (falta /SILEAD.FW)");
        }
    }
    return true;
}

static bool probe_goodix(int bus, uint8_t addr) {
    uint8_t pid[4] = {0};
    if (!i2c_read_reg16be(bus, addr, 0x8140U, pid, 4)) return false;
    if (pid[0] < '0' || pid[0] > '9') return false;

    g_ti.chip = TOUCH_GOODIX911;
    g_ti.active_bus_idx = (uint8_t)bus;
    g_ti.i2c_addr7 = addr;
    g_ti.chip_id = ((uint32_t)pid[0] << 24) | ((uint32_t)pid[1] << 16) |
                   ((uint32_t)pid[2] << 8) | pid[3];
    g_ti.fw_loaded = true;
    g_ti.ready = true;
    uint8_t cfg[4] = {0};
    if (i2c_read_reg16be(bus, addr, 0x8048U, cfg, 4)) {
        int rx = (int)((uint16_t)cfg[0] | ((uint16_t)cfg[1] << 8));
        int ry = (int)((uint16_t)cfg[2] | ((uint16_t)cfg[3] << 8));
        if (rx >= 320 && rx <= 4096 && ry >= 240 && ry <= 4096) {
            g_ti.max_raw_x = rx;
            g_ti.max_raw_y = ry;
        }
    }
    if (g_ti.max_raw_x <= 0) { g_ti.max_raw_x = g_scr_w; g_ti.max_raw_y = g_scr_h; }
    k_strcpy(g_ti.desc, "Goodix GT911 Touch (I2C ATIVO)");
    return true;
}

static bool probe_focaltech(int bus) {
    uint8_t id = 0;
    if (!i2c_read_reg8(bus, 0x38U, 0xA3U, &id, 1)) return false;
    if (id == 0x00U || id == 0xFFU) return false;

    g_ti.chip = TOUCH_FOCALTECH;
    g_ti.active_bus_idx = (uint8_t)bus;
    g_ti.i2c_addr7 = 0x38U;
    g_ti.chip_id = id;
    g_ti.fw_loaded = true;
    g_ti.ready = true;
    g_ti.max_raw_x = g_scr_w;
    g_ti.max_raw_y = g_scr_h;
    k_strcpy(g_ti.desc, "FocalTech FT5x06 Touch (I2C ATIVO)");
    return true;
}

static void map_and_inject(int raw_x, int raw_y, bool touching) {
    g_ti.raw_x = raw_x;
    g_ti.raw_y = raw_y;
    int mx = g_ti.max_raw_x > 0 ? g_ti.max_raw_x : g_scr_w;
    int my = g_ti.max_raw_y > 0 ? g_ti.max_raw_y : g_scr_h;

    int tx = g_ti.swap_xy ? raw_y : raw_x;
    int ty = g_ti.swap_xy ? raw_x : raw_y;
    int maxx = g_ti.swap_xy ? my : mx;
    int maxy = g_ti.swap_xy ? mx : my;

    if (tx < 0) tx = 0;
    if (ty < 0) ty = 0;
    if (tx > maxx) tx = maxx;
    if (ty > maxy) ty = maxy;

    int sx = (tx * g_scr_w) / (maxx > 0 ? maxx : 1);
    int sy = (ty * g_scr_h) / (maxy > 0 ? maxy : 1);
    if (g_ti.inv_x) sx = (g_scr_w - 1) - sx;
    if (g_ti.inv_y) sy = (g_scr_h - 1) - sy;

    if (touching) g_ti.events_count++;
    g_ti.touching = touching;
    mouse_handle_touch_abs(sx, sy, touching);
}

void touch_set_bounds(int screen_w, int screen_h) {
    if (screen_w > 0) g_scr_w = screen_w;
    if (screen_h > 0) g_scr_h = screen_h;
}

void touch_init(int screen_w, int screen_h) {
    memset(&g_ti, 0, sizeof(g_ti));
    memset(g_buses, 0, sizeof(g_buses));
    touch_set_bounds(screen_w, screen_h);
    g_ti.max_raw_x = 1920;
    g_ti.max_raw_y = 1280;
    k_strcpy(g_ti.desc, "Sem I2C Bay Trail neste PC/VM");

    int n = pci_get_count();
    for (int i = 0; i < n && g_ti.i2c_bus_count < MAX_I2C_BUSES; i++) {
        const pci_device_t *d = pci_get_device(i);
        if (!d) continue;
        bool is_byt_i2c = (d->vendor_id == 0x8086U && d->device_id >= 0x0F41U && d->device_id <= 0x0F47U);
        bool is_lpss_i2c = (d->vendor_id == 0x8086U && d->class_code == 0x0CU && d->subclass == 0x80U);
        if (!is_byt_i2c && !is_lpss_i2c) continue;

        g_ti.i2c_ctrl_found = true;
        uint32_t raw_bar = d->bar[0];
        if (raw_bar & 1U) continue;
        uint32_t bar0 = raw_bar & ~0xFU;
        if (bar0 < 0x100000U || bar0 >= 0xFFF00000U) continue;

        /* Enable PCI Memory Space + Bus Master */
        uint16_t cmd = pci_cfg_read16(d->bus, d->slot, d->func, 0x04U);
        pci_cfg_write16(d->bus, d->slot, d->func, 0x04U, (uint16_t)(cmd | 0x06U));

        if (paging_is_enabled() && !paging_map_mmio(bar0, 0x2000U)) continue;
        volatile uint32_t *mmio = (volatile uint32_t *)(uintptr_t)bar0;
        if (!dw_init_bus(mmio)) continue;

        int bi = g_ti.i2c_bus_count++;
        g_buses[bi].mmio = mmio;
        g_buses[bi].phys = bar0;
        g_buses[bi].bus_num = (uint8_t)(d->device_id & 0x0FU);
    }

    if (g_ti.i2c_bus_count == 0) {
        if (g_ti.i2c_ctrl_found) {
            k_strcpy(g_ti.desc, "I2C Bay Trail em D3/ACPI (USB OK)");
        }
        return;
    }

    k_strcpy(g_ti.desc, "Bay Trail I2C OK (sem sensor I2C)");

    /* Scan all initialized I2C buses for Silead GSL1680, Goodix, FocalTech */
    for (int b = 0; b < (int)g_ti.i2c_bus_count; b++) {
        if (probe_gsl1680(b)) return;
        if (probe_goodix(b, 0x5DU)) return;
        if (probe_goodix(b, 0x14U)) return;
        if (probe_focaltech(b)) return;
    }
}

void touch_poll(void) {
    if (!g_ti.ready || g_ti.chip == TOUCH_NONE) return;
    uint32_t now = timer_get_ms();
    if ((now - g_last_poll_ms) < 12U) return;
    g_last_poll_ms = now;

    int b = (int)g_ti.active_bus_idx;
    if (g_ti.chip == TOUCH_GSL1680) {
        uint8_t buf[8] = {0};
        if (!i2c_read_reg8(b, 0x40U, 0x80U, buf, 8)) return;
        uint8_t fingers = buf[0] & 0x0FU;
        if (fingers > 0 && fingers <= 10) {
            uint16_t raw_y = (uint16_t)(((uint16_t)(buf[5] & 0x0FU) << 8) | buf[4]);
            uint16_t raw_x = (uint16_t)(((uint16_t)(buf[7] & 0x0FU) << 8) | buf[6]);
            map_and_inject((int)raw_x, (int)raw_y, true);
        } else if (g_ti.touching) {
            map_and_inject(g_ti.raw_x, g_ti.raw_y, false);
        }
    } else if (g_ti.chip == TOUCH_GOODIX911) {
        uint8_t st = 0;
        if (!i2c_read_reg16be(b, g_ti.i2c_addr7, 0x814EU, &st, 1)) return;
        if (st & 0x80U) {
            uint8_t cnt = st & 0x0FU;
            if (cnt > 0 && cnt <= 10) {
                uint8_t pt[6] = {0};
                if (i2c_read_reg16be(b, g_ti.i2c_addr7, 0x8150U, pt, 6)) {
                    int rx = (int)((uint16_t)pt[0] | ((uint16_t)pt[1] << 8));
                    int ry = (int)((uint16_t)pt[2] | ((uint16_t)pt[3] << 8));
                    map_and_inject(rx, ry, true);
                }
            } else if (g_ti.touching) {
                map_and_inject(g_ti.raw_x, g_ti.raw_y, false);
            }
            i2c_write_reg16be(b, g_ti.i2c_addr7, 0x814EU, 0x00U);
        }
    } else if (g_ti.chip == TOUCH_FOCALTECH) {
        uint8_t buf[7] = {0};
        if (!i2c_read_reg8(b, 0x38U, 0x00U, buf, 7)) return;
        uint8_t cnt = buf[2] & 0x0FU;
        if (cnt > 0 && cnt <= 10) {
            int rx = (int)(((uint16_t)(buf[3] & 0x0FU) << 8) | buf[4]);
            int ry = (int)(((uint16_t)(buf[5] & 0x0FU) << 8) | buf[6]);
            map_and_inject(rx, ry, true);
        } else if (g_ti.touching) {
            map_and_inject(g_ti.raw_x, g_ti.raw_y, false);
        }
    }
}

bool touch_is_ready(void)    { return g_ti.ready; }
bool touch_is_touching(void) { return g_ti.touching; }
const touch_info_t *touch_get_info(void) { return &g_ti; }
const char *touch_get_desc(void) { return g_ti.desc; }

void touch_set_calibration(bool swap_xy, bool inv_x, bool inv_y) {
    g_ti.swap_xy = swap_xy;
    g_ti.inv_x = inv_x;
    g_ti.inv_y = inv_y;
}
