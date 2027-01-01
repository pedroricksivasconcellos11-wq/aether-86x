/*
 * Aether-x86 OS v2.0 - Freestanding String & Memory Implementation
 */
#include "string.h"

typedef uint32_t __attribute__((__may_alias__)) u32_ma_t;

void *memset(void *dst, int c, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    uint8_t v = (uint8_t)c;
    while (n > 0U && ((uintptr_t)p & 3U) != 0U) {
        *p++ = v;
        n--;
    }
    if (n >= 4U) {
        uint32_t w = (uint32_t)v * 0x01010101U;
        u32_ma_t *wp = (u32_ma_t *)p;
        while (n >= 16U) {
            wp[0] = w; wp[1] = w; wp[2] = w; wp[3] = w;
            wp += 4;
            n -= 16U;
        }
        while (n >= 4U) {
            *wp++ = w;
            n -= 4U;
        }
        p = (uint8_t *)wp;
    }
    while (n--) *p++ = v;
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
        u32_ma_t *wd = (u32_ma_t *)d;
        const u32_ma_t *ws = (const u32_ma_t *)s;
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
    const uint8_t *x = (const uint8_t *)a;
    const uint8_t *y = (const uint8_t *)b;
    while (n--) {
        if (*x != *y) return (int)*x - (int)*y;
        x++;
        y++;
    }
    return 0;
}

int k_isspace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

int k_isdigit(char c) {
    return c >= '0' && c <= '9';
}

int k_isalpha(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

int k_isprint(char c) {
    return (uint8_t)c >= 32 && (uint8_t)c <= 126;
}

char k_tolower(char c) {
    if (c >= 'A' && c <= 'Z') return (char)(c + 32);
    return c;
}

char k_toupper(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 32);
    return c;
}

size_t k_strlen(const char *s) {
    size_t n = 0;
    if (!s) return 0;
    while (s[n]) n++;
    return n;
}

int k_strcmp(const char *a, const char *b) {
    while (*a && (*a == *b)) {
        a++;
        b++;
    }
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

int k_strcasecmp(const char *a, const char *b) {
    while (*a && (k_tolower(*a) == k_tolower(*b))) {
        a++;
        b++;
    }
    return (int)(uint8_t)k_tolower(*a) - (int)(uint8_t)k_tolower(*b);
}

int k_strncmp(const char *a, const char *b, size_t n) {
    while (n && *a && (*a == *b)) {
        a++;
        b++;
        n--;
    }
    if (!n) return 0;
    return (int)(uint8_t)*a - (int)(uint8_t)*b;
}

char *k_strcpy(char *dst, const char *src) {
    char *r = dst;
    while (*src) *dst++ = *src++;
    *dst = '\0';
    return r;
}

char *k_strncpy(char *dst, const char *src, size_t n) {
    size_t i = 0;
    if (n == 0) return dst;
    while (i < n - 1 && src[i]) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
    return dst;
}

char *k_strcat(char *dst, const char *src) {
    char *r = dst;
    while (*dst) dst++;
    while (*src) *dst++ = *src++;
    *dst = '\0';
    return r;
}

const char *k_strchr(const char *s, char c) {
    while (*s) {
        if (*s == c) return s;
        s++;
    }
    return (c == '\0') ? s : NULL;
}

const char *k_strstr(const char *hay, const char *needle) {
    if (!*needle) return hay;
    for (; *hay; hay++) {
        const char *h = hay;
        const char *n = needle;
        while (*h && *n && (k_tolower(*h) == k_tolower(*n))) {
            h++;
            n++;
        }
        if (!*n) return hay;
    }
    return NULL;
}

char *k_trim(char *s) {
    while (*s && k_isspace(*s)) s++;
    size_t len = k_strlen(s);
    while (len > 0 && k_isspace(s[len - 1])) {
        s[--len] = '\0';
    }
    return s;
}

int32_t k_atoi(const char *s) {
    int32_t sign = 1;
    int32_t val = 0;
    while (k_isspace(*s)) s++;
    if (*s == '-') { sign = -1; s++; }
    else if (*s == '+') { s++; }
    while (k_isdigit(*s)) {
        val = val * 10 + (*s - '0');
        s++;
    }
    return sign * val;
}

uint32_t k_atoh(const char *s) {
    uint32_t val = 0;
    while (k_isspace(*s)) s++;
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) s += 2;
    while (*s) {
        char c = *s++;
        if (c >= '0' && c <= '9') val = (val << 4) | (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') val = (val << 4) | (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') val = (val << 4) | (uint32_t)(c - 'A' + 10);
        else break;
    }
    return val;
}

void k_utoa(uint32_t val, char *buf, int base) {
    const char *digits = "0123456789ABCDEF";
    char tmp[36];
    int i = 0;
    if (base < 2 || base > 16) base = 10;
    if (val == 0) {
        buf[0] = '0';
        buf[1] = '\0';
        return;
    }
    while (val > 0) {
        tmp[i++] = digits[val % (uint32_t)base];
        val /= (uint32_t)base;
    }
    int j = 0;
    while (i > 0) buf[j++] = tmp[--i];
    buf[j] = '\0';
}

void k_itoa(int32_t val, char *buf) {
    if (val < 0) {
        *buf++ = '-';
        k_utoa((uint32_t)(-val), buf, 10);
    } else {
        k_utoa((uint32_t)val, buf, 10);
    }
}

/* IP stored in network byte order (big-endian bytes in uint32_t memory) */
bool k_parse_ip(const char *s, uint32_t *out_ip) {
    uint8_t oct[4];
    int idx = 0;
    while (*s && idx < 4) {
        if (!k_isdigit(*s)) return false;
        uint32_t v = 0;
        while (k_isdigit(*s)) {
            v = v * 10 + (uint32_t)(*s - '0');
            if (v > 255) return false;
            s++;
        }
        oct[idx++] = (uint8_t)v;
        if (idx < 4) {
            if (*s != '.') return false;
            s++;
        }
    }
    if (idx != 4 || (*s != '\0' && *s != ' ' && *s != '\t')) return false;
    uint8_t *p = (uint8_t *)out_ip;
    p[0] = oct[0]; p[1] = oct[1]; p[2] = oct[2]; p[3] = oct[3];
    return true;
}

void k_format_ip(uint32_t ip, char *buf) {
    const uint8_t *p = (const uint8_t *)&ip;
    char tmp[8];
    buf[0] = '\0';
    for (int i = 0; i < 4; i++) {
        k_utoa(p[i], tmp, 10);
        k_strcat(buf, tmp);
        if (i < 3) k_strcat(buf, ".");
    }
}

void k_format_mac(const uint8_t mac[6], char *buf) {
    const char *hex = "0123456789ABCDEF";
    int k = 0;
    for (int i = 0; i < 6; i++) {
        buf[k++] = hex[(mac[i] >> 4) & 0xF];
        buf[k++] = hex[mac[i] & 0xF];
        if (i < 5) buf[k++] = ':';
    }
    buf[k] = '\0';
}

int k_split_args(char *line, char **argv, int max_args) {
    int argc = 0;
    char *p = line;
    while (*p && argc < max_args) {
        while (*p && k_isspace(*p)) p++;
        if (!*p) break;
        if (*p == '"') {
            p++;
            argv[argc++] = p;
            while (*p && *p != '"') p++;
            if (*p == '"') *p++ = '\0';
        } else {
            argv[argc++] = p;
            while (*p && !k_isspace(*p)) p++;
            if (*p) *p++ = '\0';
        }
    }
    return argc;
}

uint32_t k_fnv1a(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t h = 2166136261U;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619U;
    }
    return h;
}

uint32_t k_crc32(const void *data, size_t len) {
    const uint8_t *p = (const uint8_t *)data;
    uint32_t crc = 0xFFFFFFFFU;
    for (size_t i = 0; i < len; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            uint32_t mask = (uint32_t)-(int32_t)(crc & 1U);
            crc = (crc >> 1) ^ (0xEDB88320U & mask);
        }
    }
    return ~crc;
}
