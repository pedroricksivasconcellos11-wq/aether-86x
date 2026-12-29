/*
 * Aether-x86 OS - Kernel Heap Allocator (Stage 1)
 */
#ifndef AETHER_KHEAP_H
#define AETHER_KHEAP_H

#include "types.h"

typedef struct {
    uint32_t base;
    uint32_t total_bytes;
    uint32_t used_bytes;
    uint32_t free_bytes;
    uint32_t block_count;
    uint32_t alloc_count;
    uint32_t free_count;
    bool     corrupt;
} kheap_stats_t;

bool  kheap_init(uint32_t usable_ram_kb);
void *kmalloc(size_t size);
void *kzalloc(size_t size);
void  kfree(void *ptr);
bool  kheap_check_integrity(void);
void  kheap_get_stats(kheap_stats_t *out);

#endif
