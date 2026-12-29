/*
 * Aether-x86 OS - Real FAT32 Filesystem (Stage 2)
 * Supports reading/writing files, subdirectories, LFN reading/writing, and
 * strict internal-HDD write confirmation via disk.h.
 */
#ifndef AETHER_FAT32_H
#define AETHER_FAT32_H

#include "types.h"

#define FAT32_MAX_NAME 64
#define FAT32_MAX_PATH 160

typedef struct {
    char     name[FAT32_MAX_NAME];
    bool     is_dir;
    uint32_t size;
    uint32_t first_cluster;
    uint8_t  attr;
} fat32_entry_t;

typedef struct {
    bool     mounted;
    int      dev_idx;
    char     dev_name[8];
    char     label[16];
    bool     read_only;         /* True if internal HDD not yet confirmed by user */
    uint32_t total_clusters;
    uint32_t free_clusters;
    uint32_t bytes_per_cluster;
    uint32_t total_kb;
    uint32_t free_kb;
} fat32_vol_info_t;

bool        fat32_init(void);
bool        fat32_mount(int dev_idx);
void        fat32_unmount(void);
bool        fat32_is_mounted(void);
void        fat32_get_vol_info(fat32_vol_info_t *out);
const char *fat32_get_last_err(void);

const char *fat32_getcwd(void);
bool        fat32_chdir(const char *path);
int         fat32_list(const char *path, fat32_entry_t *out, int max_entries);
bool        fat32_stat(const char *path, fat32_entry_t *out);
bool        fat32_read_file(const char *path, void *buf, uint32_t max_bytes, uint32_t *out_bytes);
bool        fat32_write_file(const char *path, const void *data, uint32_t size);
bool        fat32_delete(const char *path);
bool        fat32_mkdir(const char *path);
bool        fat32_rmdir(const char *path);
bool        fat32_rename(const char *old_path, const char *new_name);
bool        fat32_copy(const char *src_path, const char *dst_path);

#endif
