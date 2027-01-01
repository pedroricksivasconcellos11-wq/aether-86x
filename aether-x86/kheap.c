/*
 * Aether-x86 OS - Coalescing Free-List Kernel Heap Allocator (Stage 1)
 *
 * Placed safely at physical 0x00A00000 (10 MB), well above:
 *  - Kernel & .bss (< 0x00080000)
 *  - DMA / media buffers & stack (0x00100000..0x003FFFFF)
 *  - VBE backbuffer up to 1280x900x32bpp (0x00400000..0x008FFFFF)
 *  - Page Directory & Page Table Pool (0x00900000..0x0097FFFF)
 */
#include "kheap.h"
#include "cpu.h"
#include "io.h"
#include "string.h"

#define KHEAP_BASE_PHYS  0x00D00000U
#define KHEAP_MAGIC      0xAE74E801U
#define KHEAP_ALIGN      16U

typedef struct kheap_blk {
    uint32_t          magic;
    uint32_t          size;    /* Payload size in bytes (16-byte aligned) */
    uint32_t          is_free;
    struct kheap_blk *next;
} kheap_blk_t;

static kheap_blk_t *g_head        = NULL;
static uint32_t     g_base        = 0;
static uint32_t     g_total       = 0;
static uint32_t     g_alloc_count = 0;
static uint32_t     g_free_count  = 0;
static bool         g_corrupt     = false;

static size_t align_up(size_t n) {
    return (n + (KHEAP_ALIGN - 1U)) & ~(size_t)(KHEAP_ALIGN - 1U);
}

bool kheap_init(uint32_t usable_ram_kb) {
    uint32_t contig_mb = cpu_get_info()->ram_contig_mb;
    uint32_t heap_bytes = 2U * 1024U * 1024U;
    if (contig_mb >= 512U)            heap_bytes = 192U * 1024U * 1024U;
    else if (contig_mb >= 256U)       heap_bytes = 128U * 1024U * 1024U;
    else if (contig_mb >= 112U)       heap_bytes = 64U * 1024U * 1024U;
    else if (contig_mb >= 80U)        heap_bytes = 48U * 1024U * 1024U;
    else if (contig_mb >= 56U)        heap_bytes = 32U * 1024U * 1024U;
    else if (contig_mb >= 40U)        heap_bytes = 24U * 1024U * 1024U;
    else if (usable_ram_kb >= 65536U) heap_bytes = 24U * 1024U * 1024U;
    else if (usable_ram_kb >= 32768U) heap_bytes = 12U * 1024U * 1024U;
    else if (usable_ram_kb >= 16384U) heap_bytes = 4U * 1024U * 1024U;

    uint32_t irq = irq_save();
    g_base        = KHEAP_BASE_PHYS;
    g_total       = heap_bytes;
    g_alloc_count = 0;
    g_free_count  = 0;
    g_corrupt     = false;

    g_head          = (kheap_blk_t *)(uintptr_t)g_base;
    g_head->magic   = KHEAP_MAGIC;
    g_head->size    = g_total - (uint32_t)sizeof(kheap_blk_t);
    g_head->is_free = 1U;
    g_head->next    = NULL;

    irq_restore(irq);
    return true;
}

static void coalesce_locked(void) {
    kheap_blk_t *cur = g_head;
    while (cur && cur->next) {
        if (cur->magic != KHEAP_MAGIC || cur->next->magic != KHEAP_MAGIC) {
            g_corrupt = true;
            return;
        }
        if (cur->is_free && cur->next->is_free) {
            cur->size += (uint32_t)sizeof(kheap_blk_t) + cur->next->size;
            cur->next  = cur->next->next;
        } else {
            cur = cur->next;
        }
    }
}

void *kmalloc(size_t size) {
    if (size == 0 || !g_head) return NULL;
    size_t req = align_up(size);

    uint32_t irq = irq_save();
    kheap_blk_t *cur = g_head;
    while (cur) {
        if (cur->magic != KHEAP_MAGIC) {
            g_corrupt = true;
            irq_restore(irq);
            return NULL;
        }
        if (cur->is_free && cur->size >= req) {
            uint32_t min_split = (uint32_t)sizeof(kheap_blk_t) + KHEAP_ALIGN;
            if (cur->size >= req + min_split) {
                uint8_t *raw = (uint8_t *)cur;
                kheap_blk_t *rem = (kheap_blk_t *)(raw + sizeof(kheap_blk_t) + req);
                rem->magic   = KHEAP_MAGIC;
                rem->size    = cur->size - (uint32_t)req - (uint32_t)sizeof(kheap_blk_t);
                rem->is_free = 1U;
                rem->next    = cur->next;
                cur->size    = (uint32_t)req;
                cur->next    = rem;
            }
            cur->is_free = 0U;
            g_alloc_count++;
            void *ptr = (void *)((uint8_t *)cur + sizeof(kheap_blk_t));
            irq_restore(irq);
            return ptr;
        }
        cur = cur->next;
    }

    irq_restore(irq);
    return NULL;
}

void *kzalloc(size_t size) {
    void *p = kmalloc(size);
    if (p) memset(p, 0, size);
    return p;
}

void kfree(void *ptr) {
    if (!ptr || !g_head) return;
    uintptr_t addr = (uintptr_t)ptr;
    if (addr < g_base + sizeof(kheap_blk_t) || addr >= g_base + g_total) {
        return;
    }

    uint32_t irq = irq_save();
    kheap_blk_t *blk = (kheap_blk_t *)(addr - sizeof(kheap_blk_t));
    if (blk->magic != KHEAP_MAGIC) {
        g_corrupt = true;
        irq_restore(irq);
        return;
    }
    if (!blk->is_free) {
        blk->is_free = 1U;
        g_free_count++;
        coalesce_locked();
    }
    irq_restore(irq);
}

bool kheap_check_integrity(void) {
    if (!g_head) return false;
    uint32_t irq = irq_save();
    kheap_blk_t *cur = g_head;
    uint32_t steps = 0;
    uint32_t accounted = 0;
    bool ok = !g_corrupt;

    while (cur && ok) {
        if (cur->magic != KHEAP_MAGIC) { ok = false; break; }
        uintptr_t p = (uintptr_t)cur;
        if (p < g_base || p + sizeof(kheap_blk_t) > g_base + g_total) { ok = false; break; }
        accounted += (uint32_t)sizeof(kheap_blk_t) + cur->size;
        cur = cur->next;
        if (++steps > 65536U) { ok = false; break; }
    }
    if (accounted != g_total) ok = false;
    if (!ok) g_corrupt = true;
    irq_restore(irq);
    return ok;
}

void kheap_get_stats(kheap_stats_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    uint32_t irq = irq_save();
    out->base        = g_base;
    out->total_bytes = g_total;
    out->alloc_count = g_alloc_count;
    out->free_count  = g_free_count;
    out->corrupt     = g_corrupt;

    kheap_blk_t *cur = g_head;
    uint32_t steps = 0;
    while (cur && steps < 65536U) {
        if (cur->magic != KHEAP_MAGIC) {
            out->corrupt = true;
            g_corrupt = true;
            break;
        }
        out->block_count++;
        if (cur->is_free) out->free_bytes += cur->size;
        else              out->used_bytes += cur->size;
        cur = cur->next;
        steps++;
    }
    irq_restore(irq);
}
