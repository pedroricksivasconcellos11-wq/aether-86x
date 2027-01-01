/*
 * Aether-x86 OS - Phase 3 POSIX / stdio File Layer over FAT32
 * Provides fopen/fread/fwrite/fseek/ftell/fclose/feof/fgets over FAT32.
 */
#ifndef AETHER_POSIX_FS_H
#define AETHER_POSIX_FS_H

#include "types.h"

#define AETHER_SEEK_SET 0
#define AETHER_SEEK_CUR 1
#define AETHER_SEEK_END 2
#define AETHER_MAX_FDS  16
#define AETHER_MAX_FILE_BYTES (2U * 1024U * 1024U)

typedef struct {
    bool     used;
    bool     writable;
    bool     dirty;
    bool     eof;
    char     path[96];
    uint8_t *buf;
    uint32_t size;
    uint32_t cap;
    uint32_t pos;
} AETHER_FILE;

AETHER_FILE *aether_fopen(const char *path, const char *mode);
size_t       aether_fread(void *ptr, size_t size, size_t nmemb, AETHER_FILE *fp);
size_t       aether_fwrite(const void *ptr, size_t size, size_t nmemb, AETHER_FILE *fp);
int          aether_fseek(AETHER_FILE *fp, long offset, int whence);
long         aether_ftell(AETHER_FILE *fp);
void         aether_rewind(AETHER_FILE *fp);
int          aether_feof(AETHER_FILE *fp);
int          aether_fgetc(AETHER_FILE *fp);
char        *aether_fgets(char *s, int n, AETHER_FILE *fp);
int          aether_fclose(AETHER_FILE *fp);
int          aether_open_fd_count(void);

#endif
