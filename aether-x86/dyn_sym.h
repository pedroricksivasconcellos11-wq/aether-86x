/*
 * Aether-x86 OS - Phase 4 Dynamic Symbol Table & Resolver
 * Exports core kernel runtime symbols (libc_shim, libm_fpu, posix_fs, kheap,
 * and SDL-lite) so dynamically loaded ELF32 modules can resolve imports by name.
 */
#ifndef AETHER_DYN_SYM_H
#define AETHER_DYN_SYM_H

#include "types.h"

typedef struct {
    const char *name;
    uint32_t    addr;
} dyn_sym_t;

void        dyn_sym_init(void);
void       *dyn_sym_find(const char *name);
int         dyn_sym_count(void);
const dyn_sym_t *dyn_sym_get(int idx);

#endif
