/*
 * Aether-x86 OS v2.0 - Power Management & PC Speaker Implementation
 */
#include "power.h"
#include "io.h"
#include "timer.h"
#include "vga.h"
#include "c700_drv.h"

static uint32_t g_hlt_count = 0;

void power_idle_hlt(void) {
    g_hlt_count++;
    cpu_hlt();
}

uint32_t power_get_hlt_count(void) {
    return g_hlt_count;
}

void power_reboot(void) {
    vga_puts("\nReiniciando computador...\n");
    timer_sleep_ms(200);
    cpu_cli();
    /* Method 1: PS/2 keyboard controller CPU reset line */
    uint8_t good = 0x02;
    while (good & 0x02) good = inb(0x64);
    outb(0x64, 0xFE);
    /* Method 2: Fast reset port 0x92 */
    io_wait();
    outb(0x92, (uint8_t)(inb(0x92) | 0x01));
    /* Method 3: Force triple fault */
    struct PACKED { uint16_t lim; uint32_t base; } null_idt = {0, 0};
    __asm__ volatile ("lidt %0; int $0x03" : : "m"(null_idt));
    for (;;) cpu_hlt();
}

void power_shutdown(void) {
    vga_puts("\nDesligando Aether-x86 OS...\n");
    /* 1. Real ACPI FADT S5 poweroff (Compaq Presario C700 & modern BIOS) */
    (void)c700_acpi_poweroff();
    /* 2. QEMU / Bochs / VirtualBox ACPI poweroff fallbacks */
    outw(0x604, 0x2000);
    outw(0xB004, 0x2000);
    outw(0x4004, 0x3400);
    /* Real hardware without full AML parser fallback */
    vga_puts_color("Em hardware real (Compaq C700): pode segurar o botao Power agora.\n", VGA_YELLOW);
    vga_puts("CPU colocada em repouso profundo (CLI + HLT).\n");
    cpu_cli();
    for (;;) cpu_hlt();
}

void speaker_tone_on(uint32_t freq_hz) {
    if (freq_hz < 20) freq_hz = 20;
    uint32_t div = 1193180U / freq_hz;
    outb(0x43, 0xB6);
    outb(0x42, (uint8_t)(div & 0xFF));
    outb(0x42, (uint8_t)((div >> 8) & 0xFF));
    uint8_t tmp = inb(0x61);
    if ((tmp & 3) != 3) outb(0x61, (uint8_t)(tmp | 3));
}

void speaker_tone_off(void) {
    uint8_t tmp = (uint8_t)(inb(0x61) & 0xFC);
    outb(0x61, tmp);
}

void speaker_beep(uint32_t freq_hz, uint32_t duration_ms) {
    speaker_tone_on(freq_hz);
    timer_sleep_ms(duration_ms);
    speaker_tone_off();
}

void speaker_boot_chime(void) {
    speaker_beep(523, 60); /* C5 */
    speaker_beep(659, 60); /* E5 */
    speaker_beep(784, 90); /* G5 */
}
