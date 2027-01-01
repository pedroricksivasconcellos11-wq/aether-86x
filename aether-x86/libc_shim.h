/*
 * Aether-x86 OS - Phase 9 Expanded Freestanding libc Shim
 * Provides core standard C helpers needed by larger native C codebases & games.
 */
#ifndef AETHER_LIBC_SHIM_H
#define AETHER_LIBC_SHIM_H

#include "types.h"

/* Memory & string core */
void *aether_memmove(void *dst, const void *src, size_t n);
void *aether_memchr(const void *s, int c, size_t n);
char *aether_strchr(const char *s, int c);
char *aether_strrchr(const char *s, int c);
char *aether_strstr(const char *haystack, const char *needle);
char *aether_strcat(char *dst, const char *src);
char *aether_strncat(char *dst, const char *src, size_t n);
size_t aether_strspn(const char *s, const char *accept);
size_t aether_strcspn(const char *s, const char *reject);
char *aether_strpbrk(const char *s, const char *accept);
char *aether_strtok_r(char *str, const char *delim, char **saveptr);
char *aether_strtok(char *str, const char *delim);
int   aether_strcasecmp(const char *a, const char *b);
int   aether_strncasecmp(const char *a, const char *b, size_t n);
char *aether_strdup(const char *s);

/* Numeric & stdlib */
int   aether_atoi(const char *s);
long  aether_strtol(const char *s, char **endptr, int base);
unsigned long aether_strtoul(const char *s, char **endptr, int base);
int   aether_abs(int x);
long  aether_labs(long x);
char *aether_utoa(uint32_t value, char *buf, int base);
char *aether_itoa(int32_t value, char *buf, int base);
void  aether_srand(uint32_t seed);
int   aether_rand(void);

/* ctype */
int   aether_isspace(int c);
int   aether_isdigit(int c);
int   aether_isxdigit(int c);
int   aether_isalpha(int c);
int   aether_isalnum(int c);
int   aether_islower(int c);
int   aether_isupper(int c);
int   aether_isprint(int c);
int   aether_iscntrl(int c);
int   aether_ispunct(int c);
int   aether_tolower(int c);
int   aether_toupper(int c);

/* Sorting, searching & formatting */
void  aether_qsort(void *base, size_t nmemb, size_t size,
                   int (*compar)(const void *, const void *));
void *aether_bsearch(const void *key, const void *base, size_t nmemb, size_t size,
                     int (*compar)(const void *, const void *));
int   aether_snprintf(char *out, size_t cap, const char *fmt, ...);

#endif
