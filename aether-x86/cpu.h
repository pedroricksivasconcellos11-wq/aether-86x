/*
 * Aether-x86 OS v2.0 - CPUID Detection, RDTSC Speed & E820 Memory Map
 */
#ifndef AETHER_CPU_H
#define AETHER_CPU_H

#include "types.h"

typedef struct {
    char vendor[16];
    char brand[52];
    uint32_t family;
    uint32_t model;
    uint32_t stepping;
    uint32_t feat_edx;
    uint32_t feat_ecx;
    uint32_t est_mhz;
    uint32_t ram_total_kb;
    uint32_t ram_usable_kb;
    uint32_t ram_contig_mb;
    uint32_t e820_entries;
    bool     fpu_enabled;
    bool     sse_enabled;
    uint32_t max_ext_leaf;
    uint32_t ext_edx;
    bool     long_mode;
    bool     nx_bit;
    bool     pdpe1gb;
    bool     sse41;
    bool     sse42;
    bool     aesni;
    bool     avx;
} cpu_info_t;

void cpu_detect(void);
void cpu_enable_fpu(void);
const cpu_info_t *cpu_get_info(void);
void cpu_print_info(void);
void mem_print_map(void);

#endif
