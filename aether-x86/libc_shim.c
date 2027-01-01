/*
 * Aether-x86 OS - Phase 9 Expanded Freestanding libc Shim Implementation
 */
#include "libc_shim.h"
#include "kheap.h"
#include "string.h"

static uint32_t g_rand_state = 1U;
static char    *g_strtok_save = NULL;

void *aether_memmove(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    if (d == s || n == 0U) return dst;
    if (d < s) {
        for (size_t i = 0; i < n; i++) d[i] = s[i];
    } else {
        for (size_t i = n; i > 0U; i--) d[i - 1U] = s[i - 1U];
    }
    return dst;
}

void *aether_memchr(const void *s, int c, size_t n) {
    const uint8_t *p = (const uint8_t *)s;
    uint8_t target = (uint8_t)c;
    for (size_t i = 0; i < n; i++) {
        if (p[i] == target) return (void *)(p + i);
    }
    return NULL;
}

char *aether_strchr(const char *s, int c) {
    if (!s) return NULL;
    char ch = (char)c;
    while (*s) {
        if (*s == ch) return (char *)s;
        s++;
    }
    return (ch == '\0') ? (char *)s : NULL;
}

char *aether_strrchr(const char *s, int c) {
    if (!s) return NULL;
    char ch = (char)c;
    const char *last = NULL;
    while (*s) {
        if (*s == ch) last = s;
        s++;
    }
    if (ch == '\0') return (char *)s;
    return (char *)last;
}

char *aether_strstr(const char *haystack, const char *needle) {
    if (!haystack || !needle) return NULL;
    if (!needle[0]) return (char *)haystack;
    size_t nlen = k_strlen(needle);
    for (const char *h = haystack; *h; h++) {
        if (*h == needle[0] && k_strncmp(h, needle, nlen) == 0) {
            return (char *)h;
        }
    }
    return NULL;
}

char *aether_strcat(char *dst, const char *src) {
    if (!dst || !src) return dst;
    char *d = dst;
    while (*d) d++;
    while ((*d++ = *src++) != '\0') {}
    return dst;
}

char *aether_strncat(char *dst, const char *src, size_t n) {
    if (!dst || !src) return dst;
    char *d = dst;
    while (*d) d++;
    size_t i = 0;
    while (i < n && src[i]) {
        d[i] = src[i];
        i++;
    }
    d[i] = '\0';
    return dst;
}

size_t aether_strspn(const char *s, const char *accept) {
    if (!s || !accept) return 0U;
    size_t count = 0U;
    while (s[count] && aether_strchr(accept, s[count])) count++;
    return count;
}

size_t aether_strcspn(const char *s, const char *reject) {
    if (!s || !reject) return 0U;
    size_t count = 0U;
    while (s[count] && !aether_strchr(reject, s[count])) count++;
    return count;
}

char *aether_strpbrk(const char *s, const char *accept) {
    if (!s || !accept) return NULL;
    while (*s) {
        if (aether_strchr(accept, *s)) return (char *)s;
        s++;
    }
    return NULL;
}

char *aether_strtok_r(char *str, const char *delim, char **saveptr) {
    if (!delim || !saveptr) return NULL;
    char *s = str ? str : *saveptr;
    if (!s) return NULL;
    s += aether_strspn(s, delim);
    if (*s == '\0') {
        *saveptr = NULL;
        return NULL;
    }
    char *tok = s;
    s += aether_strcspn(s, delim);
    if (*s != '\0') {
        *s = '\0';
        *saveptr = s + 1;
    } else {
        *saveptr = NULL;
    }
    return tok;
}

char *aether_strtok(char *str, const char *delim) {
    return aether_strtok_r(str, delim, &g_strtok_save);
}

int aether_isspace(int c) {
    return (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f');
}

int aether_isdigit(int c) {
    return (c >= '0' && c <= '9');
}

int aether_isxdigit(int c) {
    return aether_isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

int aether_islower(int c) {
    return (c >= 'a' && c <= 'z');
}

int aether_isupper(int c) {
    return (c >= 'A' && c <= 'Z');
}

int aether_isalpha(int c) {
    return aether_islower(c) || aether_isupper(c);
}

int aether_isalnum(int c) {
    return aether_isalpha(c) || aether_isdigit(c);
}

int aether_isprint(int c) {
    return (c >= 0x20 && c <= 0x7E);
}

int aether_iscntrl(int c) {
    return ((c >= 0 && c < 0x20) || c == 0x7F);
}

int aether_ispunct(int c) {
    return aether_isprint(c) && !aether_isalnum(c) && c != ' ';
}

int aether_tolower(int c) {
    return aether_isupper(c) ? (c + ('a' - 'A')) : c;
}

int aether_toupper(int c) {
    return aether_islower(c) ? (c - ('a' - 'A')) : c;
}

int aether_strcasecmp(const char *a, const char *b) {
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (*a && *b) {
        int ca = aether_tolower((unsigned char)*a);
        int cb = aether_tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++;
        b++;
    }
    return aether_tolower((unsigned char)*a) - aether_tolower((unsigned char)*b);
}

int aether_strncasecmp(const char *a, const char *b, size_t n) {
    if (n == 0U) return 0;
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    for (size_t i = 0; i < n; i++) {
        int ca = aether_tolower((unsigned char)a[i]);
        int cb = aether_tolower((unsigned char)b[i]);
        if (ca != cb || a[i] == '\0' || b[i] == '\0') return ca - cb;
    }
    return 0;
}

static int digit_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'Z') return 10 + (c - 'A');
    return -1;
}

unsigned long aether_strtoul(const char *s, char **endptr, int base) {
    if (!s) {
        if (endptr) *endptr = NULL;
        return 0UL;
    }
    const char *p = s;
    while (aether_isspace((unsigned char)*p)) p++;
    if (*p == '+') p++;

    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
        base = 16;
        p += 2;
    } else if (base == 0 && p[0] == '0') {
        base = 8;
        p++;
    } else if (base == 0) {
        base = 10;
    }
    if (base < 2 || base > 36) base = 10;

    unsigned long acc = 0UL;
    bool any = false;
    while (*p) {
        int dv = digit_val(*p);
        if (dv < 0 || dv >= base) break;
        acc = acc * (unsigned long)base + (unsigned long)dv;
        any = true;
        p++;
    }
    if (endptr) *endptr = (char *)(any ? p : s);
    return acc;
}

long aether_strtol(const char *s, char **endptr, int base) {
    if (!s) {
        if (endptr) *endptr = NULL;
        return 0L;
    }
    const char *p = s;
    while (aether_isspace((unsigned char)*p)) p++;
    bool neg = false;
    if (*p == '-') { neg = true; p++; }
    else if (*p == '+') { p++; }

    char *end = NULL;
    unsigned long mag = aether_strtoul(p, &end, base);
    if (endptr) *endptr = (end == p) ? (char *)s : end;
    return neg ? -(long)mag : (long)mag;
}

int aether_atoi(const char *s) {
    return (int)aether_strtol(s, NULL, 10);
}

int aether_abs(int x) {
    return (x < 0) ? -x : x;
}

long aether_labs(long x) {
    return (x < 0L) ? -x : x;
}

char *aether_utoa(uint32_t value, char *buf, int base) {
    if (!buf || base < 2 || base > 16) return buf;
    static const char digits[] = "0123456789abcdef";
    char tmp[34];
    int n = 0;
    if (value == 0U) {
        tmp[n++] = '0';
    } else {
        while (value > 0U && n < 33) {
            tmp[n++] = digits[value % (uint32_t)base];
            value /= (uint32_t)base;
        }
    }
    int i = 0;
    while (n > 0) buf[i++] = tmp[--n];
    buf[i] = '\0';
    return buf;
}

char *aether_itoa(int32_t value, char *buf, int base) {
    if (!buf || base < 2 || base > 16) return buf;
    if (value < 0 && base == 10) {
        buf[0] = '-';
        uint32_t u = (uint32_t)(-(value + 1)) + 1U;
        aether_utoa(u, buf + 1, base);
        return buf;
    }
    return aether_utoa((uint32_t)value, buf, base);
}

void aether_srand(uint32_t seed) {
    g_rand_state = seed ? seed : 1U;
}

int aether_rand(void) {
    g_rand_state = g_rand_state * 1103515245U + 12345U;
    return (int)((g_rand_state >> 16) & 0x7FFFU);
}

char *aether_strdup(const char *s) {
    if (!s) return NULL;
    size_t len = k_strlen(s) + 1U;
    char *copy = (char *)kmalloc(len);
    if (!copy) return NULL;
    memcpy(copy, s, len);
    return copy;
}

static void swap_bytes(uint8_t *a, uint8_t *b, size_t size) {
    for (size_t i = 0; i < size; i++) {
        uint8_t t = a[i];
        a[i] = b[i];
        b[i] = t;
    }
}

void aether_qsort(void *base, size_t nmemb, size_t size,
                  int (*compar)(const void *, const void *)) {
    if (!base || !compar || nmemb < 2U || size == 0U) return;
    uint8_t *arr = (uint8_t *)base;

    size_t lo_stack[64];
    size_t hi_stack[64];
    int sp = 0;
    lo_stack[sp] = 0U;
    hi_stack[sp] = nmemb - 1U;
    sp++;

    while (sp > 0) {
        sp--;
        size_t lo = lo_stack[sp];
        size_t hi = hi_stack[sp];
        if (lo >= hi) continue;

        if (hi - lo <= 8U) {
            for (size_t i = lo + 1U; i <= hi; i++) {
                size_t j = i;
                while (j > lo && compar(arr + (j - 1U) * size, arr + j * size) > 0) {
                    swap_bytes(arr + (j - 1U) * size, arr + j * size, size);
                    j--;
                }
            }
            continue;
        }

        size_t pivot_idx = lo + (hi - lo) / 2U;
        swap_bytes(arr + pivot_idx * size, arr + hi * size, size);
        size_t store = lo;
        for (size_t i = lo; i < hi; i++) {
            if (compar(arr + i * size, arr + hi * size) < 0) {
                swap_bytes(arr + store * size, arr + i * size, size);
                store++;
            }
        }
        swap_bytes(arr + store * size, arr + hi * size, size);

        if (store > lo && sp < 64) {
            lo_stack[sp] = lo;
            hi_stack[sp] = store - 1U;
            sp++;
        }
        if (store + 1U < hi && sp < 64) {
            lo_stack[sp] = store + 1U;
            hi_stack[sp] = hi;
            sp++;
        }
    }
}

void *aether_bsearch(const void *key, const void *base, size_t nmemb, size_t size,
                     int (*compar)(const void *, const void *)) {
    if (!key || !base || !compar || nmemb == 0U || size == 0U) return NULL;
    const uint8_t *arr = (const uint8_t *)base;
    size_t lo = 0U, hi = nmemb;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2U;
        const void *elem = arr + mid * size;
        int cmp = compar(key, elem);
        if (cmp == 0) return (void *)elem;
        if (cmp < 0) hi = mid;
        else lo = mid + 1U;
    }
    return NULL;
}

static void sn_putc(char *out, size_t cap, size_t *pos, char c) {
    if (out && cap > 0U && *pos + 1U < cap) {
        out[*pos] = c;
    }
    (*pos)++;
}

static void sn_put_uint(char *out, size_t cap, size_t *pos, uint32_t val,
                        uint32_t base, bool upper, int width, char pad) {
    static const char d_lo[] = "0123456789abcdef";
    static const char d_hi[] = "0123456789ABCDEF";
    const char *digs = upper ? d_hi : d_lo;
    char tmp[16];
    int n = 0;
    if (val == 0U) {
        tmp[n++] = '0';
    } else {
        while (val > 0U && n < 16) {
            tmp[n++] = digs[val % base];
            val /= base;
        }
    }
    while (n < width) {
        sn_putc(out, cap, pos, pad);
        width--;
    }
    while (n > 0) {
        sn_putc(out, cap, pos, tmp[--n]);
    }
}

int aether_snprintf(char *out, size_t cap, const char *fmt, ...) {
    if (!fmt) return 0;
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    size_t pos = 0U;

    for (const char *p = fmt; *p; p++) {
        if (*p != '%') {
            sn_putc(out, cap, &pos, *p);
            continue;
        }
        p++;
        if (*p == '\0') break;
        if (*p == '%') {
            sn_putc(out, cap, &pos, '%');
            continue;
        }
        char pad = ' ';
        int width = 0;
        if (*p == '0') { pad = '0'; p++; }
        while (*p >= '0' && *p <= '9') {
            width = width * 10 + (*p - '0');
            p++;
        }
        if (*p == 's') {
            const char *s = __builtin_va_arg(ap, const char *);
            if (!s) s = "(null)";
            while (*s) sn_putc(out, cap, &pos, *s++);
        } else if (*p == 'c') {
            char c = (char)__builtin_va_arg(ap, int);
            sn_putc(out, cap, &pos, c);
        } else if (*p == 'd' || *p == 'i') {
            int v = __builtin_va_arg(ap, int);
            uint32_t u;
            if (v < 0) {
                sn_putc(out, cap, &pos, '-');
                if (width > 0) width--;
                u = (uint32_t)(-(v + 1)) + 1U;
            } else {
                u = (uint32_t)v;
            }
            sn_put_uint(out, cap, &pos, u, 10U, false, width, pad);
        } else if (*p == 'u') {
            uint32_t u = __builtin_va_arg(ap, uint32_t);
            sn_put_uint(out, cap, &pos, u, 10U, false, width, pad);
        } else if (*p == 'x' || *p == 'X') {
            uint32_t u = __builtin_va_arg(ap, uint32_t);
            sn_put_uint(out, cap, &pos, u, 16U, (*p == 'X'), width, pad);
        } else if (*p == 'p') {
            uint32_t u = (uint32_t)(uintptr_t)__builtin_va_arg(ap, void *);
            sn_putc(out, cap, &pos, '0');
            sn_putc(out, cap, &pos, 'x');
            sn_put_uint(out, cap, &pos, u, 16U, false, 8, '0');
        } else {
            sn_putc(out, cap, &pos, '%');
            sn_putc(out, cap, &pos, *p);
        }
    }
    __builtin_va_end(ap);
    if (out && cap > 0U) {
        out[(pos < cap) ? pos : (cap - 1U)] = '\0';
    }
    return (int)pos;
}
