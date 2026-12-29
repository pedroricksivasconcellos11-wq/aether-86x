/*
 * Aether-x86 OS v2.0 - In-Memory Virtual Filesystem (RAMFS)
 */
#ifndef AETHER_RAMFS_H
#define AETHER_RAMFS_H

#include "types.h"

#define RAMFS_MAX_FILES    24
#define RAMFS_MAX_NAME     28
#define RAMFS_MAX_CONTENT  2048

typedef struct {
    bool     used;
    char     name[RAMFS_MAX_NAME];
    uint8_t  data[RAMFS_MAX_CONTENT];
    uint32_t size;
    uint32_t created_sec;
} ramfs_file_t;

void ramfs_init(void);
int  ramfs_find(const char *name);
bool ramfs_write(const char *name, const void *data, uint32_t size, bool append);
bool ramfs_delete(const char *name);
bool ramfs_copy(const char *src, const char *dst);
bool ramfs_rename(const char *src, const char *dst);
const ramfs_file_t *ramfs_get(int idx);
void ramfs_list(void);
void ramfs_df(void);
void ramfs_cat(const char *name);
void ramfs_head(const char *name, int lines);
void ramfs_wc(const char *name);
void ramfs_grep(const char *pattern, const char *name);
void ramfs_hexdump(const char *name);

#endif
