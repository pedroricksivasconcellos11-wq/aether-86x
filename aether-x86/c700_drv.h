/*
 * Aether-x86 OS v3.12 - Compaq Presario C700 Complete Notebook Hardware Suite
 * Real bare-metal drivers (freestanding 32-bit x86, zero external libs):
 *   - ACPI RSDP/RSDT/FADT parser & S5 hardware poweroff
 *   - Embedded Controller (0x62/0x66) Battery / AC Adapter reader
 *   - Intel CPU Digital Thermal Sensor (CPUID.06H + MSR 0x19C/0x1A2)
 *   - Intel ICH8M SMBus (8086:283E) DDR2 SPD & thermal probe
 *   - Intel GMA X3100 (8086:2A02) LCD Backlight PWM (BLC_PWM_CTL)
 *   - USB 1.1 UHCI / OHCI / xHCI companion controller port scanner
 *   - Ricoh / Generic SDHCI SD/MMC Card Reader (0x08/0x05)
 *   - Ricoh IEEE 1394 FireWire (0x0C/0x00) & CardBus/MS/xD detection
 *   - Atheros AR242x / Broadcom BCM4311/4312 Wi-Fi MMIO & RF-kill probe
 *   - ATAPI CD/DVD-RW tray eject & Synaptics PS/2 Touchpad status
 *   - Device Manager GUI window (WIN_DEVMGR)
 */
#ifndef AETHER_C700_DRV_H
#define AETHER_C700_DRV_H

#include "types.h"
#include "gui.h"
#include "mouse.h"

typedef struct {
    /* ACPI */
    bool     acpi_ok;
    uint8_t  acpi_rev;
    uint16_t acpi_sci_irq;
    uint32_t pm1a_cnt;
    uint32_t pm1b_cnt;
    uint32_t pm_tmr;
    uint32_t smi_cmd;
    uint8_t  acpi_enable;
    uint8_t  slp_typa;
    uint8_t  slp_typb;
    bool     has_mcfg;
    bool     has_apic;
    bool     has_hpet;
    char     oem_id[8];

    /* Battery / EC */
    bool     ec_present;
    bool     ac_online;
    bool     batt_present;
    uint8_t  batt_pct;
    char     power_desc[40];

    /* CPU Thermal (DTS) */
    bool     dts_ok;
    int      cpu_temp_c;
    int      tjmax_c;

    /* Intel ICH8M SMBus */
    bool     smbus_ok;
    uint16_t smbus_io;
    uint8_t  dimm_mask;    /* bit 0 = 0x50, bit 1 = 0x51 */
    bool     smbus_therm;  /* 0x4C sensor present */

    /* Intel GMA X3100 LCD Backlight */
    bool     gpu_intel_ok;
    uint16_t gpu_did;
    uint32_t gpu_mmio;
    uint32_t blc_max;
    uint32_t blc_cur;
    int      backlight_pct;

    /* USB Companion Controllers (UHCI/OHCI/xHCI) */
    uint8_t  uhci_count;
    uint8_t  ohci_count;
    uint8_t  ehci_count;
    uint8_t  xhci_count;
    uint8_t  usb_ls_fs_devs; /* Connected devices on UHCI/OHCI */

    /* SDHCI Card Reader */
    bool     sdhci_ok;
    uint8_t  sdhci_ver;
    bool     sd_card_in;
    bool     sd_wp;
    uint16_t sdhci_vid;
    uint16_t sdhci_did;

    /* FireWire & CardBus */
    bool     fw_ok;
    uint16_t fw_vid;
    uint16_t fw_did;
    bool     cardbus_ok;

    /* Wi-Fi Hardware (Atheros / Broadcom) */
    bool     wifi_ok;
    uint16_t wifi_vid;
    uint16_t wifi_did;
    uint32_t wifi_chip_rev;
    bool     wifi_rf_on;
    char     wifi_name[36];

    /* SATA AHCI / IDE */
    bool     ahci_ok;
    uint16_t ahci_vid;
    uint16_t ahci_did;

    /* Intel Bay Trail-T / CCE TF74W Tablet Profile (Atom Z3735G) */
    bool     baytrail_soc;
    bool     is_tf74w;
    bool     sst_audio_ok;
    uint8_t  i2c_count;
    uint8_t  sdio_count;

    /* NVIDIA GeForce GTX 550 Ti (Fermi GF116, 10DE:1244) & Desktop Profile */
    bool     gpu_nv_ok;
    bool     nv_hdmi_audio;
    bool     clarkdale_pc;
    uint16_t nv_did;
    uint32_t nv_bar0;
    uint32_t nv_bar1;
    uint32_t nv_boot0;
    uint32_t nv_vram_mb;
    uint32_t nv_temp_c;
    char     nv_name[36];

    /* Firmware mode (UEFI GPT 32/64-bit vs BIOS Legacy) */
    bool     uefi_boot;
    uint8_t  uefi_arch;

    /* Summary */
    int      active_drivers;
    char     last_msg[64];
} c700_hw_t;

void c700_init(void);
void c700_refresh(void);
const c700_hw_t *c700_get_hw(void);

bool c700_acpi_poweroff(void);
int  c700_get_backlight(void);
void c700_set_backlight(int pct);

void c700_print_drivers(void);
void c700_print_acpi(void);
void c700_print_battery(void);

/* Device Manager GUI window handlers */
void devmgr_get_meta(char *title, int *w, int *h);
void devmgr_set_tab(int tab);
void devmgr_draw(int cx, int cy, int cw, int ch);
bool devmgr_handle_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms);
bool devmgr_handle_key(uint8_t key);

/* Wi-Fi Center GUI window handlers (WIN_WIFI) */
void wifi_gui_get_meta(char *title, int *w, int *h);
void wifi_gui_draw(int cx, int cy, int cw, int ch);
bool wifi_gui_handle_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms);
bool wifi_gui_handle_key(uint8_t key);

#endif
