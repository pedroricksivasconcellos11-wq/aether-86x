/*
 * Aether-x86 OS - Phase 9 Real Freestanding ELF32 Sample Executable
 * Compiled position-independently using stack strings + int $0x80 syscalls
 * so it can execute directly from any heap address via `runelf /BIN/HELLO.ELF`.
 */
typedef unsigned int uint32_t;
typedef int          int32_t;

#define SYS_WRITE     4U
#define SYS_SDL_TICKS 201U
#define SYS_FPU_INFO  210U

static inline int32_t sys_call(uint32_t num, uint32_t a1, uint32_t a2, uint32_t a3) {
    int32_t ret;
    __asm__ volatile (
        "int $0x80"
        : "=a"(ret)
        : "a"(num), "b"(a1), "c"(a2), "d"(a3)
        : "memory"
    );
    return ret;
}

int _start(void) {
    /* Stack string avoids any absolute .rodata relocation at arbitrary heap base */
    char msg[] = "Ola do ELF32 nativo via int 0x80!\n";
    uint32_t len = (uint32_t)(sizeof(msg) - 1U);
    sys_call(SYS_WRITE, 1U, (uint32_t)msg, len);

    int32_t fpu   = sys_call(SYS_FPU_INFO, 0U, 0U, 0U);
    int32_t ticks = sys_call(SYS_SDL_TICKS, 0U, 0U, 0U);

    if (fpu >= 0 && ticks >= 0) {
        return 42;
    }
    return 1;
}
