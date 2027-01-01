/*
 * Aether-x86 OS - Real Freestanding ELF64 (x86-64 / AMD64) Sample Binary
 * Compiled with `gcc -m64` and bundled into FAT32 /BIN/HELLO64.ELF
 * so the OS inspector (`elf64 /BIN/HELLO64.ELF`) and UEFI x64 toolchain
 * can verify real 64-bit Long Mode binaries.
 */
typedef unsigned long uint64_t;
typedef long          int64_t;

#define SYS64_WRITE 1UL
#define SYS64_EXIT  60UL

static inline int64_t sys64_call(uint64_t num, uint64_t a1, uint64_t a2, uint64_t a3) {
    int64_t ret;
    __asm__ volatile (
        "syscall"
        : "=a"(ret)
        : "a"(num), "D"(a1), "S"(a2), "d"(a3)
        : "rcx", "r11", "memory"
    );
    return ret;
}

void _start(void) {
    const char msg[] = "Aether-x86 64-bit (x86-64 ELF64) ativo!\n";
    sys64_call(SYS64_WRITE, 1UL, (uint64_t)msg, (uint64_t)(sizeof(msg) - 1UL));
    sys64_call(SYS64_EXIT, 0UL, 0UL, 0UL);
    for (;;) {
        __asm__ volatile ("hlt");
    }
}
