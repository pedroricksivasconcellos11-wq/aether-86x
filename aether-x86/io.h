/*
 * Aether-x86 OS v2.0 - Low-level x86 Port I/O & CPU Primitives
 */
#ifndef AETHER_IO_H
#define AETHER_IO_H

#include "types.h"

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port) : "memory");
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outw(uint16_t port, uint16_t val) {
    __asm__ volatile ("outw %0, %1" : : "a"(val), "Nd"(port) : "memory");
}

static inline uint16_t inw(uint16_t port) {
    uint16_t ret;
    __asm__ volatile ("inw %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void outl(uint16_t port, uint32_t val) {
    __asm__ volatile ("outl %0, %1" : : "a"(val), "Nd"(port) : "memory");
}

static inline uint32_t inl(uint16_t port) {
    uint32_t ret;
    __asm__ volatile ("inl %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

static inline void io_wait(void) {
    outb(0x80, 0);
}

static inline void cpu_cli(void) {
    __asm__ volatile ("cli");
}

static inline void cpu_sti(void) {
    __asm__ volatile ("sti");
}

static inline void cpu_hlt(void) {
    __asm__ volatile ("hlt");
}

static inline void cpu_pause(void) {
    __asm__ volatile ("pause");
}

static inline uint64_t cpu_rdtsc(void) {
    uint32_t lo, hi;
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static inline void cpu_cpuid(uint32_t leaf, uint32_t *a, uint32_t *b, uint32_t *c, uint32_t *d) {
    __asm__ volatile ("cpuid"
                      : "=a"(*a), "=b"(*b), "=c"(*c), "=d"(*d)
                      : "a"(leaf), "c"(0));
}

static inline uint32_t irq_save(void) {
    uint32_t flags;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void irq_restore(uint32_t flags) {
    __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
}

static inline uint32_t cpu_read_cr0(void) {
    uint32_t v;
    __asm__ volatile ("movl %%cr0, %0" : "=r"(v));
    return v;
}

static inline void cpu_write_cr0(uint32_t v) {
    __asm__ volatile ("movl %0, %%cr0" : : "r"(v) : "memory");
}

static inline uint32_t cpu_read_cr2(void) {
    uint32_t v;
    __asm__ volatile ("movl %%cr2, %0" : "=r"(v));
    return v;
}

static inline uint32_t cpu_read_cr3(void) {
    uint32_t v;
    __asm__ volatile ("movl %%cr3, %0" : "=r"(v));
    return v;
}

static inline void cpu_write_cr3(uint32_t v) {
    __asm__ volatile ("movl %0, %%cr3" : : "r"(v) : "memory");
}

static inline void cpu_invlpg(uint32_t addr) {
    __asm__ volatile ("invlpg (%0)" : : "r"(addr) : "memory");
}

static inline void cpu_rdmsr(uint32_t msr, uint32_t *lo, uint32_t *hi) {
    uint32_t l, h;
    __asm__ volatile ("rdmsr" : "=a"(l), "=d"(h) : "c"(msr));
    if (lo) *lo = l;
    if (hi) *hi = h;
}

static inline void cpu_wrmsr(uint32_t msr, uint32_t lo, uint32_t hi) {
    __asm__ volatile ("wrmsr" : : "c"(msr), "a"(lo), "d"(hi) : "memory");
}

#endif

