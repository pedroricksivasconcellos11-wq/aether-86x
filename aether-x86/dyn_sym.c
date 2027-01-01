/*
 * Aether-x86 OS - Phase 4 Dynamic Symbol Table Implementation
 */
#include "dyn_sym.h"
#include "libc_shim.h"
#include "libm_fpu.h"
#include "posix_fs.h"
#include "kheap.h"
#include "sdl_lite.h"
#include "syscall.h"
#include "wifi_pci.h"
#include "string.h"

#define EXP(fn) { #fn, (uint32_t)(uintptr_t)(fn) }

static dyn_sym_t g_syms[] = {
    /* Memory & Heap */
    EXP(kmalloc),
    EXP(kzalloc),
    EXP(kfree),
    EXP(kheap_check_integrity),
    EXP(kheap_get_stats),
    /* libc_shim */
    EXP(aether_memmove),
    EXP(aether_memchr),
    EXP(aether_strchr),
    EXP(aether_strrchr),
    EXP(aether_strstr),
    EXP(aether_strcat),
    EXP(aether_strncat),
    EXP(aether_strspn),
    EXP(aether_strcspn),
    EXP(aether_strpbrk),
    EXP(aether_strtok_r),
    EXP(aether_strtok),
    EXP(aether_strcasecmp),
    EXP(aether_strncasecmp),
    EXP(aether_atoi),
    EXP(aether_strtol),
    EXP(aether_strtoul),
    EXP(aether_abs),
    EXP(aether_labs),
    EXP(aether_utoa),
    EXP(aether_itoa),
    EXP(aether_srand),
    EXP(aether_rand),
    EXP(aether_strdup),
    EXP(aether_isspace),
    EXP(aether_isdigit),
    EXP(aether_isxdigit),
    EXP(aether_isalpha),
    EXP(aether_isalnum),
    EXP(aether_islower),
    EXP(aether_isupper),
    EXP(aether_isprint),
    EXP(aether_iscntrl),
    EXP(aether_ispunct),
    EXP(aether_tolower),
    EXP(aether_toupper),
    EXP(aether_qsort),
    EXP(aether_bsearch),
    EXP(aether_snprintf),
    /* libm_fpu (x87 hardware) */
    EXP(aether_fabs),
    EXP(aether_sqrt),
    EXP(aether_sin),
    EXP(aether_cos),
    EXP(aether_tan),
    EXP(aether_atan2),
    EXP(aether_atan),
    EXP(aether_asin),
    EXP(aether_acos),
    EXP(aether_hypot),
    EXP(aether_floor),
    EXP(aether_ceil),
    EXP(aether_fmod),
    /* posix_fs (stdio over FAT32) */
    EXP(aether_fopen),
    EXP(aether_fread),
    EXP(aether_fwrite),
    EXP(aether_fseek),
    EXP(aether_ftell),
    EXP(aether_rewind),
    EXP(aether_feof),
    EXP(aether_fgetc),
    EXP(aether_fgets),
    EXP(aether_fclose),
    /* sdl_lite */
    EXP(asdl_create_surface),
    EXP(asdl_free_surface),
    EXP(asdl_clear_surface),
    EXP(asdl_present_2x),
    EXP(asdl_get_ticks),
    EXP(asdl_poll_event),
    /* syscall ABI & Wi-Fi PCI */
    EXP(aether_syscall),
    EXP(wifi_pci_count),
    EXP(wifi_pci_get_ops),
};

#define SYM_COUNT ((int)(sizeof(g_syms) / sizeof(g_syms[0])))
static bool g_sorted = false;

static int cmp_sym(const void *a, const void *b) {
    const dyn_sym_t *sa = (const dyn_sym_t *)a;
    const dyn_sym_t *sb = (const dyn_sym_t *)b;
    return k_strcmp(sa->name, sb->name);
}

static int cmp_key_sym(const void *key, const void *elem) {
    const char *k = (const char *)key;
    const dyn_sym_t *s = (const dyn_sym_t *)elem;
    return k_strcmp(k, s->name);
}

void dyn_sym_init(void) {
    if (g_sorted) return;
    aether_qsort(g_syms, (size_t)SYM_COUNT, sizeof(dyn_sym_t), cmp_sym);
    g_sorted = true;
}

void *dyn_sym_find(const char *name) {
    if (!name || !name[0]) return NULL;
    if (!g_sorted) dyn_sym_init();
    const dyn_sym_t *found = (const dyn_sym_t *)aether_bsearch(
        name, g_syms, (size_t)SYM_COUNT, sizeof(dyn_sym_t), cmp_key_sym);
    return found ? (void *)(uintptr_t)found->addr : NULL;
}

int dyn_sym_count(void) {
    return SYM_COUNT;
}

const dyn_sym_t *dyn_sym_get(int idx) {
    if (!g_sorted) dyn_sym_init();
    if (idx < 0 || idx >= SYM_COUNT) return NULL;
    return &g_syms[idx];
}
