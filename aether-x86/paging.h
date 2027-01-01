/*
 * Aether-x86 OS - 32-bit x86 4KB Paging Manager (Stage 1)
 */
#ifndef AETHER_PAGING_H
#define AETHER_PAGING_H

#include "types.h"

#define PAGE_SIZE        4096U
#define PAGE_PRESENT     0x001U
#define PAGE_RW          0x002U
#define PAGE_USER        0x004U
#define PAGE_PWT         0x008U
#define PAGE_PCD         0x010U
#define PAGE_PAT         0x080U

bool     paging_init(void);
bool     paging_is_enabled(void);
bool     paging_has_pat_wc(void);
bool     paging_map_range(uint32_t virt, uint32_t phys, uint32_t size, uint32_t flags);
bool     paging_map_mmio(uint32_t phys, uint32_t size);
bool     paging_unmap_page(uint32_t virt);
uint32_t paging_get_cr3(void);
uint32_t paging_get_pt_used(void);
uint32_t paging_get_pt_cap(void);
uint32_t paging_get_mapped_pages(void);

#endif
