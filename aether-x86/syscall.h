/*
 * Aether-x86 OS - Phase 5 Unified Syscall Dispatch ABI
 * Provides a numbered syscall interface backed by posix_fs, kheap,
 * timer, dyn_sym, and sdl_lite for native ELF32 programs.
 */
#ifndef AETHER_SYSCALL_H
#define AETHER_SYSCALL_H

#include "types.h"
#include "idt.h"

enum {
    SYS_EXIT            = 1,
    SYS_READ            = 3,
    SYS_WRITE           = 4,
    SYS_OPEN            = 5,
    SYS_CLOSE           = 6,
    SYS_LSEEK           = 19,
    SYS_BRK             = 45,
    SYS_GET_TICKS_MS    = 78,
    SYS_ALLOC           = 90,
    SYS_FREE            = 91,
    SYS_SYM_FIND        = 200,
    SYS_SDL_POLL        = 202,
    SYS_SDL_TICKS       = 201,
    SYS_FPU_INFO        = 210,
};

typedef int32_t (*syscall_fn_t)(uint32_t num, uint32_t a1, uint32_t a2, uint32_t a3);

void     syscall_init(void);
int32_t  aether_syscall(uint32_t num, uint32_t a1, uint32_t a2, uint32_t a3);
uint32_t syscall_get_count(void);
int      syscall_table_size(void);
void     syscall_int80_handler(int_frame_t *frame);
int32_t  aether_int80_call(uint32_t num, uint32_t a1, uint32_t a2, uint32_t a3);

#endif
