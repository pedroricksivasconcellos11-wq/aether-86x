/*
 * Aether-x86 OS v2.0 - Freestanding String & Memory Library
 */
#ifndef AETHER_STRING_H
#define AETHER_STRING_H

#include "types.h"

/* Compiler-expected freestanding symbols */
void *memset(void *dst, int c, size_t n);
void *memcpy(void *dst, const void *src, size_t n);
void *memmove(void *dst, const void *src, size_t n);
int   memcmp(const void *a, const void *b, size_t n);

size_t k_strlen(const char *s);
int    k_strcmp(const char *a, const char *b);
int    k_strcasecmp(const char *a, const char *b);
int    k_strncmp(const char *a, const char *b, size_t n);
char  *k_strcpy(char *dst, const char *src);
char  *k_strncpy(char *dst, const char *src, size_t n);
char  *k_strcat(char *dst, const char *src);
const char *k_strchr(const char *s, char c);
const char *k_strstr(const char *hay, const char *needle);
char  *k_trim(char *s);
int    k_isspace(char c);
int    k_isdigit(char c);
int    k_isalpha(char c);
int    k_isprint(char c);
char   k_tolower(char c);
char   k_toupper(char c);
int32_t  k_atoi(const char *s);
uint32_t k_atoh(const char *s);
void     k_utoa(uint32_t val, char *buf, int base);
void     k_itoa(int32_t val, char *buf);
bool     k_parse_ip(const char *s, uint32_t *out_ip);
void     k_format_ip(uint32_t ip, char *buf);
void     k_format_mac(const uint8_t mac[6], char *buf);
int      k_split_args(char *line, char **argv, int max_args);
uint32_t k_fnv1a(const void *data, size_t len);
uint32_t k_crc32(const void *data, size_t len);

#endif
