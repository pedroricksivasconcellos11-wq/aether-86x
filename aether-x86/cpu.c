/*
 * Aether-x86 OS v2.0 - CPUID Detection & E820 Memory Map Implementation
 */
#include "cpu.h"
#include "io.h"
#include "timer.h"
#include "vga.h"
#include "string.h"

#define MEMMAP_COUNT_ADDR 0x04FC
#define MEMMAP_BUF_ADDR   0x0500

typedef struct PACKED {
    uint32_t base_lo;
    uint32_t base_hi;
    uint32_t len_lo;
    uint32_t len_hi;
    uint32_t type;
    uint32_t acpi;
} e820_entry_t;

static cpu_info_t g_cpu;

static void calibrate_mhz(void) {
    if (!(g_cpu.feat_edx & (1U << 4))) {
        g_cpu.est_mhz = 0;
        return;
    }
    uint32_t start_tick = timer_get_ticks();
    while (timer_get_ticks() == start_tick) cpu_pause();
    uint32_t t0 = timer_get_ticks();
    uint64_t c0 = cpu_rdtsc();
    /* Measure over 100 ms (PIT_HZ / 10 ticks) */
    uint32_t window = PIT_HZ / 10U;
    if (window == 0U) window = 1U;
    while ((timer_get_ticks() - t0) < window) cpu_pause();
    uint64_t c1 = cpu_rdtsc();
    uint32_t diff = (uint32_t)(c1 - c0);
    /* diff cycles in 100 ms => diff / 100000 = MHz */
    g_cpu.est_mhz = diff / 100000U;
}

void cpu_detect(void) {
    memset(&g_cpu, 0, sizeof(g_cpu));

    uint32_t a, b, c, d;
    cpu_cpuid(0, &a, &b, &c, &d);
    uint32_t max_leaf = a;
    memcpy(g_cpu.vendor + 0, &b, 4);
    memcpy(g_cpu.vendor + 4, &d, 4);
    memcpy(g_cpu.vendor + 8, &c, 4);
    g_cpu.vendor[12] = '\0';

    if (max_leaf >= 1) {
        cpu_cpuid(1, &a, &b, &c, &d);
        g_cpu.stepping = a & 0xF;
        g_cpu.model    = (a >> 4) & 0xF;
        g_cpu.family   = (a >> 8) & 0xF;
        if (g_cpu.family == 0xF) g_cpu.family += (a >> 20) & 0xFF;
        if (g_cpu.family == 0x6 || g_cpu.family == 0xF) {
            g_cpu.model += ((a >> 16) & 0xF) << 4;
        }
        g_cpu.feat_ecx = c;
        g_cpu.feat_edx = d;
    }

    /* Extended CPUID leaf & 64-bit Long Mode detection */
    cpu_cpuid(0x80000000, &a, &b, &c, &d);
    g_cpu.max_ext_leaf = a;
    if (g_cpu.max_ext_leaf >= 0x80000001U) {
        uint32_t ea, eb, ec, ed;
        cpu_cpuid(0x80000001U, &ea, &eb, &ec, &ed);
        g_cpu.ext_edx   = ed;
        g_cpu.long_mode = (ed & (1U << 29)) != 0; /* x86-64 / AMD64 / Intel 64 */
        g_cpu.nx_bit    = (ed & (1U << 20)) != 0;
        g_cpu.pdpe1gb   = (ed & (1U << 26)) != 0;
    }
    g_cpu.sse41 = (g_cpu.feat_ecx & (1U << 19)) != 0;
    g_cpu.sse42 = (g_cpu.feat_ecx & (1U << 20)) != 0;
    g_cpu.aesni = (g_cpu.feat_ecx & (1U << 25)) != 0;
    g_cpu.avx   = (g_cpu.feat_ecx & (1U << 28)) != 0;

    if (g_cpu.max_ext_leaf >= 0x80000004U) {
        uint32_t *bp = (uint32_t *)g_cpu.brand;
        cpu_cpuid(0x80000002, &bp[0], &bp[1], &bp[2],  &bp[3]);
        cpu_cpuid(0x80000003, &bp[4], &bp[5], &bp[6],  &bp[7]);
        cpu_cpuid(0x80000004, &bp[8], &bp[9], &bp[10], &bp[11]);
        g_cpu.brand[48] = '\0';
        char *trimmed = k_trim(g_cpu.brand);
        char clean[49];
        int ci = 0;
        bool prev_sp = false;
        for (int i = 0; trimmed[i] && ci < 48; i++) {
            if (trimmed[i] == ' ') {
                if (!prev_sp) clean[ci++] = ' ';
                prev_sp = true;
            } else {
                clean[ci++] = trimmed[i];
                prev_sp = false;
            }
        }
        clean[ci] = '\0';
        k_strcpy(g_cpu.brand, clean);
    }
    if (g_cpu.brand[0] == '\0') {
        if (g_cpu.vendor[0] != '\0') {
            k_strcpy(g_cpu.brand, g_cpu.vendor);
            k_strcat(g_cpu.brand, " x86");
        } else {
            k_strcpy(g_cpu.brand, "x86 Compatible CPU");
        }
    }

    /* Parse E820 RAM map stored by bootloader */
    uintptr_t count_addr = MEMMAP_COUNT_ADDR;
    uint32_t count = 0;
    __asm__ volatile("movl (%1), %0" : "=r"(count) : "r"(count_addr) : "memory");
    if (count > 32) count = 32;
    g_cpu.e820_entries = count;
    uintptr_t buf_addr = MEMMAP_BUF_ADDR;

    uint32_t usable_kb = 0;
    uint32_t total_kb = 0;
    uint64_t contig_top = 0x00100000ULL;
    for (uint32_t i = 0; i < count; i++) {
        e820_entry_t ent;
        memcpy(&ent, (const void *)(buf_addr + i * sizeof(e820_entry_t)), sizeof(ent));
        uint64_t base = ((uint64_t)ent.base_hi << 32) | ent.base_lo;
        uint64_t len  = ((uint64_t)ent.len_hi << 32) | ent.len_lo;
        uint32_t len_kb = (uint32_t)(len >> 10);
        if (len_kb > 0) {
            total_kb += len_kb;
            if (ent.type == 1) usable_kb += len_kb;
        }
        if (ent.type == 1 && base <= 0x00100000ULL && (base + len) > contig_top) {
            contig_top = base + len;
        }
    }
    g_cpu.ram_total_kb  = total_kb;
    g_cpu.ram_usable_kb = usable_kb;
    g_cpu.ram_contig_mb = (uint32_t)(contig_top >> 20);

    calibrate_mhz();
}

const cpu_info_t *cpu_get_info(void) {
    return &g_cpu;
}

void cpu_print_info(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== INFORMACOES DO PROCESSADOR (CPUID) ===\n", t->accent);
    vga_puts("Fabricante: "); vga_puts(g_cpu.vendor); vga_putc('\n');
    vga_puts("Modelo:     "); vga_puts(g_cpu.brand); vga_putc('\n');
    vga_puts("Familia/Mod/Step: ");
    vga_print_dec(g_cpu.family); vga_putc('/');
    vga_print_dec(g_cpu.model); vga_putc('/');
    vga_print_dec(g_cpu.stepping); vga_putc('\n');
    if (g_cpu.est_mhz > 0) {
        vga_puts("Clock estimado: ~");
        vga_print_dec(g_cpu.est_mhz);
        vga_puts(" MHz\n");
    }
    vga_puts("Recursos: ");
    if (g_cpu.feat_edx & (1U << 0))  vga_puts("FPU ");
    if (g_cpu.feat_edx & (1U << 4))  vga_puts("TSC ");
    if (g_cpu.feat_edx & (1U << 5))  vga_puts("MSR ");
    if (g_cpu.feat_edx & (1U << 6))  vga_puts("PAE ");
    if (g_cpu.feat_edx & (1U << 9))  vga_puts("APIC ");
    if (g_cpu.feat_edx & (1U << 23)) vga_puts("MMX ");
    if (g_cpu.feat_edx & (1U << 25)) vga_puts("SSE ");
    if (g_cpu.feat_edx & (1U << 26)) vga_puts("SSE2 ");
    if (g_cpu.feat_ecx & (1U << 0))  vga_puts("SSE3 ");
    if (g_cpu.feat_edx & (1U << 28)) vga_puts("HTT ");
    if (g_cpu.sse41)                 vga_puts("SSE4.1 ");
    if (g_cpu.sse42)                 vga_puts("SSE4.2 ");
    if (g_cpu.aesni)                 vga_puts("AES ");
    if (g_cpu.avx)                   vga_puts("AVX ");
    if (g_cpu.nx_bit)                vga_puts("NX ");
    if (g_cpu.pdpe1gb)               vga_puts("1GB ");
    if (g_cpu.long_mode)             vga_puts_color("LM(64-bit)", VGA_LIGHT_GREEN);
    vga_putc('\n');
    vga_puts("Arquitetura: ");
    vga_puts(g_cpu.long_mode
             ? "x86-64 (64-bit pronto via BOOTX64.EFI / ELF64)\n"
             : "x86 32-bit (IA32)\n");
}

void mem_print_map(void) {
    const vga_theme_t *t = vga_get_theme();
    vga_puts_color("=== MAPA DE MEMORIA FISICA (BIOS E820) ===\n", t->accent);
    vga_puts("RAM Utilizavel: ");
    vga_print_dec(g_cpu.ram_usable_kb / 1024U);
    vga_puts(" MB (");
    vga_print_dec(g_cpu.ram_usable_kb);
    vga_puts(" KB)\n\n");

    uintptr_t buf_addr = MEMMAP_BUF_ADDR;
    vga_puts("BASE               TAMANHO (KB)   TIPO\n");
    for (uint32_t i = 0; i < g_cpu.e820_entries; i++) {
        e820_entry_t ent;
        memcpy(&ent, (const void *)(buf_addr + i * sizeof(e820_entry_t)), sizeof(ent));
        vga_puts("0x"); vga_print_hex(ent.base_hi, 8);
        vga_print_hex(ent.base_lo, 8);
        vga_puts(" ");
        vga_print_dec(ent.len_lo >> 10);
        vga_puts(" KB        ");
        switch (ent.type) {
            case 1: vga_puts_color("LIVRE (RAM)", t->prompt); break;
            case 2: vga_puts_color("RESERVADA", t->warn); break;
            case 3: vga_puts("ACPI Reclaim"); break;
            case 4: vga_puts("ACPI NVS"); break;
            default: vga_puts("OUTRO"); break;
        }
        vga_putc('\n');
    }
}

void cpu_enable_fpu(void) {
    /* Enable x87 FPU when reported by CPUID.EDX bit 0 */
    if (g_cpu.feat_edx & (1U << 0)) {
        uint32_t cr0 = 0;
        __asm__ volatile ("mov %%cr0, %0" : "=r"(cr0));
        cr0 &= ~(1U << 2);  /* Clear EM (Emulation) */
        cr0 &= ~(1U << 3);  /* Clear TS (Task Switched) */
        cr0 |=  (1U << 1);  /* Set MP (Monitor Co-processor) */
        cr0 |=  (1U << 5);  /* Set NE (Native FPU Error) */
        __asm__ volatile ("mov %0, %%cr0" :: "r"(cr0));
        __asm__ volatile ("fninit");
        g_cpu.fpu_enabled = true;
    }

    /* Enable SSE/SSE2 FXSAVE/FXRSTOR when reported by CPUID.EDX bit 25 */
    if (g_cpu.feat_edx & (1U << 25)) {
        uint32_t cr4 = 0;
        __asm__ volatile ("mov %%cr4, %0" : "=r"(cr4));
        cr4 |= (1U << 9);   /* OSFXSR */
        cr4 |= (1U << 10);  /* OSXMMEXCPT */
        __asm__ volatile ("mov %0, %%cr4" :: "r"(cr4));
        g_cpu.sse_enabled = true;
    }
}
