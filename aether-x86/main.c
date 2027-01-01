/*
 * Aether-x86 OS v2.5 (Compaq Presario C700 Desktop Edition) - Kernel Main
 * 100% Original Bare-Metal x86 C + Assembly. Zero external libraries.
 */
#include "types.h"
#include "io.h"
#include "vga.h"
#include "gfx.h"
#include "idt.h"
#include "timer.h"
#include "keyboard.h"
#include "mouse.h"
#include "cpu.h"
#include "paging.h"
#include "kheap.h"
#include "sched.h"
#include "pci.h"
#include "net.h"
#include "usb_net.h"
#include "ramfs.h"
#include "disk.h"
#include "fat32.h"
#include "power.h"
#include "hda.h"
#include "updater.h"
#include "desktop.h"
#include "touch.h"
#include "c700_drv.h"
#include "aex_loader.h"
#include "dyn_sym.h"
#include "syscall.h"
#include "gui.h"
#include "shell.h"

static volatile uint32_t g_sysmon_beats = 0;
static volatile bool     g_sysmon_heap_ok = true;

static void sys_monitor_task(void *arg) {
    (void)arg;
    for (;;) {
        g_sysmon_beats++;
        if ((g_sysmon_beats & 0x0FU) == 1U) {
            g_sysmon_heap_ok = kheap_check_integrity();
        }
        sched_sleep_ms(200);
    }
}

void kmain(void) {
    /* 1. Initialize VGA console shadow & interrupts */
    vga_init();
    idt_init();
    cpu_sti();

    /* 2. Timer 100 Hz (PIT) & PS/2 Keyboard */
    timer_init();
    kbd_init();

    /* 3. Real CPUID + E820 Memory Map (needed before paging/heap/backbuffer) */
    cpu_detect();
    cpu_enable_fpu();

    /* 3b. Stage-1 Core: 4KB Paging, Kernel Heap & Multitasking Scheduler */
    bool pg_ok = paging_init();
    bool hp_ok = kheap_init(cpu_get_info()->ram_usable_kb);
    syscall_init();
    dyn_sym_init();
    aex_loader_init();
    sched_init();
    if (hp_ok) {
        sched_spawn("sys_monitor", sys_monitor_task, NULL, 8192);
    }

    /* 4. Activate True-Color VESA Framebuffer & PS/2 Mouse if available */
    if (gfx_init()) {
        vga_set_gfx_mirror(true);
        vga_clear();
        mouse_init(gfx_width(), gfx_height());
    }

    vga_puts_color("[BOOT] Inicializando Aether-x86 OS v" AETHER_VERSION_STR " (Presario C700 / UEFI GPT)...\n", VGA_LIGHT_CYAN);
    uintptr_t uefi_info_p = 0x0920U;
    __asm__ volatile("" : "+r"(uefi_info_p));
    bool uefi_boot = (*(volatile uint32_t *)uefi_info_p == 0x55454649U);
    uint32_t uefi_arch = *(volatile uint32_t *)(uefi_info_p + 8U);
    vga_puts("[OK] Firmware: ");
    if (uefi_boot) {
        vga_puts(uefi_arch == 64U ? "UEFI 64-bit (GPT + GOP)\n" : "UEFI 32-bit IA32 (GPT + GOP)\n");
    } else {
        vga_puts("BIOS Legacy (MBR + VBE)\n");
    }
    vga_puts("[OK] CPU: "); vga_puts(cpu_get_info()->brand);
    vga_puts(" | RAM: "); vga_print_dec(cpu_get_info()->ram_usable_kb / 1024U);
    vga_puts(" MB\n");
    if (pg_ok) {
        vga_puts("[OK] Paginacao 4KB ativa (CR3=0x");
        vga_print_hex(paging_get_cr3(), 8);
        vga_puts(", ");
        vga_print_dec(paging_get_mapped_pages());
        vga_puts(" paginas)\n");
    }
    if (hp_ok) {
        kheap_stats_t hs;
        kheap_get_stats(&hs);
        vga_puts("[OK] Heap Kernel: ");
        vga_print_dec(hs.total_bytes / (1024U * 1024U));
        vga_puts(" MB em 0x");
        vga_print_hex(hs.base, 8);
        vga_puts(" | Tarefas: ");
        vga_print_dec((uint32_t)sched_get_count());
        vga_putc('\n');
    }
    if (aex_bundle_count() > 0) {
        vga_puts("[OK] Carregador .AEX: ");
        vga_print_dec((uint32_t)aex_bundle_count());
        vga_puts(uefi_boot ? " programa(s) externo(s) no pacote APKG\n"
                           : " programa(s) externo(s) no pacote BIOS APKG\n");
    }
    if (gfx_is_active()) {
        vga_puts_color(uefi_boot ? "[OK] Video UEFI GOP LFB: " : "[OK] Video VESA VBE LFB: ", VGA_LIGHT_GREEN);
        vga_print_dec((uint32_t)gfx_width()); vga_putc('x');
        vga_print_dec((uint32_t)gfx_height()); vga_putc('x');
        vga_print_dec((uint32_t)gfx_bpp()); vga_puts("bpp + HID/PS2\n");
    } else {
        vga_puts("[OK] Video: VGA 80x25 Text Fallback\n");
    }

    /* 5. Scan PCI Bus & Initialize Intel HDA Audio */
    pci_scan();
    vga_puts("[OK] PCI: "); vga_print_dec((uint32_t)pci_get_count());
    vga_puts(" dispositivos encontrados\n");
    hda_init();
    hda_print_info();

    /* 6. In-memory Filesystem, Real ATA/FAT32 Disk (with HDD write-lock) & OTA Config */
    ramfs_init();
    disk_init();
    bool fat_ok = fat32_init();
    if (fat_ok && usb_wifi_get_info()->present && !usb_wifi_get_info()->fw_ready) {
        (void)usb_wifi_bringup_and_scan();
    }
    updater_init();
    vga_puts("[OK] RAMFS (heap) + Atualizador OTA prontos\n");
    if (disk_count() > 0) {
        for (int di = 0; di < disk_count(); di++) {
            const disk_dev_t *dd = disk_get(di);
            if (!dd) continue;
            vga_puts("[DISK] "); vga_puts(dd->name);
            vga_puts(" ("); vga_puts(dd->model); vga_puts(", ");
            vga_print_dec(dd->total_mb); vga_puts("MB) ");
            if (dd->kind == DISK_KIND_AETHER_IMG) {
                vga_puts_color("[AETHER R/W]\n", VGA_LIGHT_GREEN);
            } else {
                vga_puts_color("[HD INTERNO PROTEGIDO - SOMENTE LEITURA]\n", VGA_YELLOW);
            }
        }
    }
    if (fat_ok) {
        fat32_vol_info_t vi;
        fat32_get_vol_info(&vi);
        vga_puts_color("[OK] FAT32 montado em ", VGA_LIGHT_GREEN);
        vga_puts(vi.dev_name);
        vga_puts(" ("); vga_puts(vi.label);
        vga_puts(vi.read_only ? ", SOMENTE LEITURA)\n" : ", LEITURA+ESCRITA REAL)\n");
    } else {
        vga_puts_color("[DISK] Nenhuma particao FAT32 ATA montada (usando RAMFS).\n", VGA_YELLOW);
    }

    /* 6b. CCE TF74W / Bay Trail I2C Touchscreen Driver (GSL1680 / Goodix / FocalTech) */
    if (gfx_is_active()) {
        touch_init(gfx_width(), gfx_height());
        if (touch_get_info()->i2c_ctrl_found || touch_is_ready()) {
            vga_puts("[TOUCH] ");
            vga_puts(touch_get_desc());
            vga_putc('\n');
        }
    }

    /* 7. Networking (Realtek RTL8139 / RTL8101E / RTL8136 / RTL8168 / Android USB) */
    net_init();
    const net_config_t *nc = net_get_config();
    if (nc->nic_present) {
        for (int w = 0; w < 25 && !net_link_up(); w++) {
            timer_sleep_ms(100);
        }
        if (!net_link_up()) {
            net_try_usb_tether(false);
            nc = net_get_config();
        }
        vga_puts("[NET] "); vga_puts(nc->nic_name);
        vga_puts(" | MAC "); vga_print_mac(nc->mac);
        if (net_link_up()) {
            vga_puts_color(" [LINK UP]\n", VGA_LIGHT_GREEN);
            vga_puts("[NET] Conectando via DHCP automatico...\n");
            vga_flush_gfx();
            if (net_dhcp_discover(false) && net_get_config()->ip != 0) {
                vga_puts("[NET] IP "); vga_print_ip(net_get_config()->ip); vga_putc('\n');
                updater_boot_autocheck();
            }
        } else {
            vga_puts_color(" [SEM CABO / SEM USB]\n", VGA_YELLOW);
        }
    } else {
        vga_puts("[NET] "); vga_puts(nc->nic_name);
        vga_puts(" (nao encontrada)\n");
    }

    /* 8. Compaq Presario C700 Complete Notebook Drivers Suite */
    c700_init();
    kbd_refresh_typematic();
    const c700_hw_t *chw = c700_get_hw();
    vga_puts("[DRV] Presario C700: ");
    vga_print_dec((uint32_t)chw->active_drivers);
    vga_puts(" drivers ativos | ACPI=");
    vga_puts(chw->acpi_ok ? chw->oem_id : "FB");
    vga_puts(" | UHCI="); vga_print_dec(chw->uhci_count);
    vga_puts(" EHCI="); vga_print_dec(chw->ehci_count);
    if (chw->wifi_ok) { vga_puts(" | Wi-Fi="); vga_puts(chw->wifi_rf_on ? "ON" : "OFF"); }
    vga_putc('\n');

    vga_flush_gfx();
    speaker_boot_chime();
    timer_sleep_ms(500);

    /* Flat loop switching cleanly between Windows-style GUI Desktop & Terminal */
    for (;;) {
        if (gfx_is_active()) {
            gui_run();
        } else {
            desktop_run();
        }
        vga_set_gfx_mirror(true);
        vga_clear();
        shell_init();
        shell_run();
    }
}
