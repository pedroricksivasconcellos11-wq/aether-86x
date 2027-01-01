/*
 * Aether-x86 OS - 32-bit x86 4KB Paging Manager (Stage 1)
 *
 * Page Directory & Page Table Pool reside at physical 0x00900000..0x0097FFFF:
 *  - 0x00900000..0x00900FFF: Page Directory (1024 PDEs)
 *  - 0x00901000..0x0097FFFF: Pool of 127 Page Tables (each covers 4 MB -> 508 MB max)
 *
 * Identity-maps the first 32 MB (0x00000000..0x01FFFFFF) at boot, plus explicit
 * MMIO/LFB mappings via paging_map_mmio() / paging_map_range().
 */
#include "paging.h"
#include "cpu.h"
#include "io.h"
#include "string.h"

#define PAGE_DIR_PHYS      0x00900000U
#define PAGE_TABLES_PHYS   0x00901000U
#define PAGE_TABLE_POOL    127U
#define INITIAL_MAP_MB     32U
#define MAX_HIGH_MAP_MB    256U

static uint32_t *g_pd         = (uint32_t *)(uintptr_t)PAGE_DIR_PHYS;
static uint32_t  g_pt_used    = 0;
static uint32_t  g_mapped_pg  = 0;
static bool      g_enabled    = false;
static bool      g_pat_wc     = false;

static void init_pat_wc(void) {
    g_pat_wc = false;
    /* CPUID leaf 1 EDX bit 16 = PAT supported */
    if ((cpu_get_info()->feat_edx & (1U << 16)) == 0U) return;
    uint32_t lo = 0, hi = 0;
    cpu_rdmsr(0x277U, &lo, &hi);
    /* Set PA4 (bits 2:0 of hi = PTE PAT=1, PCD=0, PWT=0 -> PAGE_PAT) to 0x01 (WC) */
    hi = (hi & ~0x07U) | 0x01U;
    cpu_wrmsr(0x277U, lo, hi);
    g_pat_wc = true;
}

static uint32_t *alloc_pt(void) {
    if (g_pt_used >= PAGE_TABLE_POOL) return NULL;
    uint32_t phys = PAGE_TABLES_PHYS + g_pt_used * PAGE_SIZE;
    g_pt_used++;
    uint32_t *pt = (uint32_t *)(uintptr_t)phys;
    memset(pt, 0, PAGE_SIZE);
    return pt;
}

static bool map_page_locked(uint32_t virt, uint32_t phys, uint32_t flags) {
    uint32_t pdi = (virt >> 22) & 0x3FFU;
    uint32_t pti = (virt >> 12) & 0x3FFU;
    uint32_t *pt = NULL;

    if (g_pd[pdi] & PAGE_PRESENT) {
        pt = (uint32_t *)(uintptr_t)(g_pd[pdi] & 0xFFFFF000U);
    } else {
        pt = alloc_pt();
        if (!pt) return false;
        g_pd[pdi] = ((uint32_t)(uintptr_t)pt) | PAGE_PRESENT | PAGE_RW | (flags & PAGE_USER);
    }

    if ((pt[pti] & PAGE_PRESENT) == 0) {
        g_mapped_pg++;
    }
    pt[pti] = (phys & 0xFFFFF000U) | (flags & 0xFFFU) | PAGE_PRESENT;
    if (g_enabled) {
        cpu_invlpg(virt);
    }
    return true;
}

bool paging_init(void) {
    uint32_t irq = irq_save();
    memset(g_pd, 0, PAGE_SIZE);
    g_pt_used   = 0;
    g_mapped_pg = 0;
    g_enabled   = false;
    init_pat_wc();

    /* Identity-map contiguous low RAM up to 256 MB (leaves 63 page tables = 252 MB for MMIO/LFB) */
    uint32_t map_mb = cpu_get_info()->ram_contig_mb;
    if (map_mb < INITIAL_MAP_MB) map_mb = INITIAL_MAP_MB;
    if (map_mb > MAX_HIGH_MAP_MB) map_mb = MAX_HIGH_MAP_MB;
    uint32_t total_pages = (map_mb * 1024U * 1024U) / PAGE_SIZE;
    for (uint32_t i = 0; i < total_pages; i++) {
        uint32_t addr = i * PAGE_SIZE;
        if (!map_page_locked(addr, addr, PAGE_PRESENT | PAGE_RW)) {
            irq_restore(irq);
            return false;
        }
    }

    /* Enable paging: load CR3 and set CR0.PG (bit 31) */
    cpu_write_cr3(PAGE_DIR_PHYS);
    uint32_t cr0 = cpu_read_cr0();
    cr0 |= 0x80000000U;
    cpu_write_cr0(cr0);
    g_enabled = true;

    irq_restore(irq);
    return true;
}

bool paging_is_enabled(void) {
    return g_enabled;
}

bool paging_has_pat_wc(void) {
    return g_pat_wc;
}

bool paging_map_range(uint32_t virt, uint32_t phys, uint32_t size, uint32_t flags) {
    if (size == 0) return true;
    uint32_t irq = irq_save();

    uint32_t v_start = virt & 0xFFFFF000U;
    uint32_t p_start = phys & 0xFFFFF000U;
    uint32_t offset  = virt & 0xFFFU;
    uint64_t total   = (uint64_t)size + (uint64_t)offset;
    uint32_t pages   = (uint32_t)((total + PAGE_SIZE - 1U) / PAGE_SIZE);

    bool ok = true;
    for (uint32_t i = 0; i < pages; i++) {
        uint32_t v = v_start + i * PAGE_SIZE;
        uint32_t p = p_start + i * PAGE_SIZE;
        if (v < v_start || p < p_start) { ok = false; break; }
        if (!map_page_locked(v, p, flags)) { ok = false; break; }
    }

    irq_restore(irq);
    return ok;
}

bool paging_map_mmio(uint32_t phys, uint32_t size) {
    if (phys == 0 || size == 0) return false;
    return paging_map_range(phys, phys, size, PAGE_PRESENT | PAGE_RW | PAGE_PCD | PAGE_PWT);
}

bool paging_unmap_page(uint32_t virt) {
    uint32_t irq = irq_save();
    uint32_t pdi = (virt >> 22) & 0x3FFU;
    uint32_t pti = (virt >> 12) & 0x3FFU;
    if ((g_pd[pdi] & PAGE_PRESENT) == 0) {
        irq_restore(irq);
        return false;
    }
    uint32_t *pt = (uint32_t *)(uintptr_t)(g_pd[pdi] & 0xFFFFF000U);
    if ((pt[pti] & PAGE_PRESENT) == 0) {
        irq_restore(irq);
        return false;
    }
    pt[pti] = 0;
    if (g_mapped_pg > 0) g_mapped_pg--;
    if (g_enabled) cpu_invlpg(virt & 0xFFFFF000U);
    irq_restore(irq);
    return true;
}

uint32_t paging_get_cr3(void) {
    return g_enabled ? cpu_read_cr3() : 0U;
}

uint32_t paging_get_pt_used(void) {
    return g_pt_used;
}

uint32_t paging_get_pt_cap(void) {
    return PAGE_TABLE_POOL;
}

uint32_t paging_get_mapped_pages(void) {
    return g_mapped_pg;
}
