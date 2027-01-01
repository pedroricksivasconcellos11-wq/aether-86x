/*
 * Aether-x86 OS v3.14 - Self-Contained Freestanding CRT for External .AEX Apps
 * Supplies memset/memcpy/memmove/memcmp so external .AEX binaries link cleanly
 * with -nostdlib and zero implicit undefined compiler symbols.
 */
#include "types.h"

typedef uint32_t __attribute__((__may_alias__)) aex_u32_ma_t;

void *memset(void *dst, int c, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    uint8_t v = (uint8_t)c;
    while (n > 0U && ((uintptr_t)d & 3U) != 0U) {
        *d++ = v;
        n--;
    }
    if (n >= 4U) {
        uint32_t w = (uint32_t)v * 0x01010101U;
        aex_u32_ma_t *wd = (aex_u32_ma_t *)d;
        while (n >= 16U) {
            wd[0] = w; wd[1] = w; wd[2] = w; wd[3] = w;
            wd += 4;
            n -= 16U;
        }
        while (n >= 4U) {
            *wd++ = w;
            n -= 4U;
        }
        d = (uint8_t *)wd;
    }
    while (n--) *d++ = v;
    return dst;
}

void *memcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if ((((uintptr_t)d ^ (uintptr_t)s) & 3U) == 0U && n >= 8U) {
        while (((uintptr_t)d & 3U) != 0U) {
            *d++ = *s++;
            n--;
        }
        aex_u32_ma_t *wd = (aex_u32_ma_t *)d;
        const aex_u32_ma_t *ws = (const aex_u32_ma_t *)s;
        while (n >= 16U) {
            wd[0] = ws[0]; wd[1] = ws[1]; wd[2] = ws[2]; wd[3] = ws[3];
            wd += 4; ws += 4;
            n -= 16U;
        }
        while (n >= 4U) {
            *wd++ = *ws++;
            n -= 4U;
        }
        d = (uint8_t *)wd;
        s = (const uint8_t *)ws;
    }
    while (n--) *d++ = *s++;
    return dst;
}

void *memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d < s) {
        while (n--) *d++ = *s++;
    } else if (d > s) {
        d += n;
        s += n;
        while (n--) *--d = *--s;
    }
    return dst;
}

int memcmp(const void *a, const void *b, size_t n) {
    const uint8_t *pa = (const uint8_t *)a;
    const uint8_t *pb = (const uint8_t *)b;
    while (n--) {
        if (*pa != *pb) return (*pa < *pb) ? -1 : 1;
        pa++;
        pb++;
    }
    return 0;
}
