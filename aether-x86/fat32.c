/*
 * Aether-x86 OS - Real FAT32 Filesystem (Stage 2)
 * Reads & writes real FAT32 partitions on ATA disks with LFN + 8.3 support,
 * folders, FSInfo tracking, and internal HDD write-confirmation enforcement.
 */
#include "fat32.h"
#include "disk.h"
#include "kheap.h"
#include "string.h"
#include "hda.h"
#include "timer.h"

#define FAT_ATTR_RO      0x01U
#define FAT_ATTR_HIDDEN  0x02U
#define FAT_ATTR_SYS     0x04U
#define FAT_ATTR_VOLID   0x08U
#define FAT_ATTR_DIR     0x10U
#define FAT_ATTR_ARCHIVE 0x20U
#define FAT_ATTR_LFN     0x0FU
#define FAT_EOC          0x0FFFFFF8U
#define FAT_EOC_MARK     0x0FFFFFFFU

typedef struct {
    bool     mounted;
    int      dev_idx;
    uint32_t part_lba;
    uint32_t part_sectors;
    uint32_t bytes_per_sec;
    uint32_t sec_per_clus;
    uint32_t bytes_per_clus;
    uint32_t reserved_secs;
    uint32_t num_fats;
    uint32_t fat_secs;
    uint32_t root_clus;
    uint32_t fsinfo_sec;
    uint32_t fat_start_lba;
    uint32_t data_start_lba;
    uint32_t total_clusters;
    uint32_t free_clusters;
    uint32_t next_free_hint;
    char     label[16];
} fat32_state_t;

static fat32_state_t g_vol;
static uint32_t      g_cwd_clus = 2;
static char          g_cwd_path[FAT32_MAX_PATH] = "/";
static char          g_err[96] = "";
static uint8_t       g_sec_buf[512];
static uint32_t      g_fat_cache_sec = 0xFFFFFFFFU;
static uint8_t       g_fat_cache_buf[512];

static inline uint16_t rd16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static inline void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void set_err(const char *msg) {
    k_strncpy(g_err, msg ? msg : "", sizeof(g_err) - 1U);
}

static uint32_t clus_to_lba(uint32_t clus) {
    return g_vol.data_start_lba + (clus - 2U) * g_vol.sec_per_clus;
}

static bool valid_clus(uint32_t clus) {
    return clus >= 2U && clus < (g_vol.total_clusters + 2U);
}

static bool read_clus_sec(uint32_t clus, uint32_t sec_off, void *buf) {
    if (!valid_clus(clus) || sec_off >= g_vol.sec_per_clus) return false;
    return disk_read(g_vol.dev_idx, clus_to_lba(clus) + sec_off, 1, buf);
}

static bool write_clus_sec(uint32_t clus, uint32_t sec_off, const void *buf) {
    if (!valid_clus(clus) || sec_off >= g_vol.sec_per_clus) return false;
    return disk_write(g_vol.dev_idx, clus_to_lba(clus) + sec_off, 1, buf);
}

static uint32_t fat_get(uint32_t clus) {
    if (!valid_clus(clus)) return FAT_EOC_MARK;
    uint32_t off = clus * 4U;
    uint32_t sec = g_vol.fat_start_lba + (off / 512U);
    uint32_t ent_off = off % 512U;
    if (g_fat_cache_sec != sec) {
        if (!disk_read(g_vol.dev_idx, sec, 1, g_fat_cache_buf)) {
            g_fat_cache_sec = 0xFFFFFFFFU;
            return FAT_EOC_MARK;
        }
        g_fat_cache_sec = sec;
    }
    return rd32(g_fat_cache_buf + ent_off) & 0x0FFFFFFFU;
}

static bool fat_set(uint32_t clus, uint32_t val) {
    if (!valid_clus(clus)) return false;
    uint32_t off = clus * 4U;
    uint32_t rel_sec = off / 512U;
    uint32_t ent_off = off % 512U;

    for (uint32_t f = 0; f < g_vol.num_fats; f++) {
        uint32_t sec = g_vol.fat_start_lba + f * g_vol.fat_secs + rel_sec;
        if (!disk_read(g_vol.dev_idx, sec, 1, g_sec_buf)) return false;
        uint32_t old = rd32(g_sec_buf + ent_off);
        uint32_t nv  = (old & 0xF0000000U) | (val & 0x0FFFFFFFU);
        wr32(g_sec_buf + ent_off, nv);
        if (!disk_write(g_vol.dev_idx, sec, 1, g_sec_buf)) return false;
        if (g_fat_cache_sec == sec) {
            memcpy(g_fat_cache_buf, g_sec_buf, 512);
        }
    }
    return true;
}

static void fsinfo_flush(void) {
    if (g_vol.fsinfo_sec == 0 || g_vol.fsinfo_sec >= g_vol.reserved_secs) return;
    if (!disk_can_write(g_vol.dev_idx)) return;
    uint32_t lba = g_vol.part_lba + g_vol.fsinfo_sec;
    if (!disk_read(g_vol.dev_idx, lba, 1, g_sec_buf)) return;
    if (rd32(g_sec_buf) == 0x41615252U && rd32(g_sec_buf + 484) == 0x61417272U) {
        wr32(g_sec_buf + 488, g_vol.free_clusters);
        wr32(g_sec_buf + 492, g_vol.next_free_hint);
        (void)disk_write(g_vol.dev_idx, lba, 1, g_sec_buf);
    }
}

static bool check_writable(void) {
    if (!g_vol.mounted) {
        set_err("Nenhum volume FAT32 montado.");
        return false;
    }
    if (!disk_can_write(g_vol.dev_idx)) {
        set_err("HD interno protegido! Confirme gravacao antes de escrever.");
        return false;
    }
    return true;
}

static bool zero_cluster(uint32_t clus) {
    memset(g_sec_buf, 0, 512);
    for (uint32_t s = 0; s < g_vol.sec_per_clus; s++) {
        if (!write_clus_sec(clus, s, g_sec_buf)) return false;
    }
    return true;
}

static uint32_t alloc_cluster(uint32_t prev_clus) {
    uint32_t total = g_vol.total_clusters;
    uint32_t start = g_vol.next_free_hint;
    if (!valid_clus(start)) start = 2U;

    for (uint32_t pass = 0; pass < total; pass++) {
        uint32_t c = 2U + ((start - 2U + pass) % total);
        if (fat_get(c) == 0U) {
            if (!fat_set(c, FAT_EOC_MARK)) return 0U;
            if (prev_clus >= 2U) {
                if (!fat_set(prev_clus, c)) return 0U;
            }
            if (g_vol.free_clusters > 0 && g_vol.free_clusters != 0xFFFFFFFFU) {
                g_vol.free_clusters--;
            }
            g_vol.next_free_hint = (c + 1U < total + 2U) ? (c + 1U) : 2U;
            fsinfo_flush();
            return c;
        }
    }
    set_err("Disco FAT32 sem espaco livre.");
    return 0U;
}

static void free_chain(uint32_t start_clus) {
    uint32_t c = start_clus;
    uint32_t guard = 0;
    while (valid_clus(c) && guard++ < g_vol.total_clusters) {
        uint32_t nxt = fat_get(c);
        (void)fat_set(c, 0U);
        if (g_vol.free_clusters != 0xFFFFFFFFU) g_vol.free_clusters++;
        if (c < g_vol.next_free_hint) g_vol.next_free_hint = c;
        if (nxt >= FAT_EOC || nxt < 2U) break;
        c = nxt;
    }
    fsinfo_flush();
}

static void decode_83_name(const uint8_t *de, char *out) {
    int p = 0;
    for (int i = 0; i < 8; i++) {
        if (de[i] != ' ') out[p++] = (char)de[i];
    }
    if (de[8] != ' ' || de[9] != ' ' || de[10] != ' ') {
        out[p++] = '.';
        for (int i = 8; i < 11; i++) {
            if (de[i] != ' ') out[p++] = (char)de[i];
        }
    }
    out[p] = '\0';
}

static void lfn_collect_chars(const uint8_t *de, char *chunk13) {
    static const uint8_t offs[13] = {1,3,5,7,9, 14,16,18,20,22,24, 28,30};
    for (int i = 0; i < 13; i++) {
        uint16_t wc = (uint16_t)de[offs[i]] | ((uint16_t)de[offs[i] + 1] << 8);
        if (wc == 0x0000U || wc == 0xFFFFU) {
            chunk13[i] = '\0';
        } else if (wc < 128U) {
            chunk13[i] = (char)wc;
        } else {
            chunk13[i] = '?';
        }
    }
}

static uint8_t lfn_checksum(const uint8_t sname[11]) {
    uint8_t sum = 0;
    for (int i = 0; i < 11; i++) {
        sum = (uint8_t)(((sum & 1U) ? 0x80U : 0U) + (sum >> 1) + sname[i]);
    }
    return sum;
}

static char to_upper_ascii(char c) {
    if (c >= 'a' && c <= 'z') return (char)(c - 32);
    return c;
}

static bool is_valid_83_char(char c) {
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return true;
    return c == '_' || c == '-' || c == '~' || c == '$' || c == '!';
}

static void build_83_name(const char *name, uint8_t out11[11], bool *need_lfn) {
    memset(out11, ' ', 11);
    *need_lfn = false;

    const char *dot = NULL;
    for (const char *p = name; *p; p++) {
        if (*p == '.') dot = p;
    }

    int base_len = dot ? (int)(dot - name) : (int)k_strlen(name);
    int ext_len  = dot ? (int)k_strlen(dot + 1) : 0;

    if (base_len == 0 || base_len > 8 || ext_len > 3) *need_lfn = true;

    int bi = 0;
    for (int i = 0; i < base_len && bi < 8; i++) {
        char raw = name[i];
        if (raw == ' ' || raw == '.') { *need_lfn = true; continue; }
        char up = to_upper_ascii(raw);
        if (up != raw) *need_lfn = true;
        out11[bi++] = is_valid_83_char(up) ? up : '_';
    }
    if (base_len > 8 && bi >= 6) {
        out11[6] = '~';
        out11[7] = '1';
    }
    if (bi == 0) out11[0] = 'F';

    if (dot) {
        int ei = 0;
        for (int i = 0; dot[1 + i] && ei < 3; i++) {
            char raw = dot[1 + i];
            char up = to_upper_ascii(raw);
            if (up != raw) *need_lfn = true;
            out11[8 + ei++] = is_valid_83_char(up) ? up : '_';
        }
    }
}

/* Directory iteration state */
typedef struct {
    uint32_t clus;
    uint32_t sec_idx;
    uint32_t ent_idx;
} dir_loc_t;

typedef bool (*dir_visit_cb)(const char *name, const uint8_t *de32,
                             dir_loc_t loc, int lfn_count, void *ctx);

static bool iterate_dir(uint32_t start_clus, dir_visit_cb cb, void *ctx) {
    uint32_t clus = start_clus;
    uint32_t guard = 0;
    char lfn_buf[FAT32_MAX_NAME];
    int lfn_count = 0;
    uint8_t lfn_cksum = 0;
    bool lfn_active = false;

    memset(lfn_buf, 0, sizeof(lfn_buf));

    while (valid_clus(clus) && guard++ < g_vol.total_clusters) {
        for (uint32_t s = 0; s < g_vol.sec_per_clus; s++) {
            if (!read_clus_sec(clus, s, g_sec_buf)) return false;
            for (uint32_t e = 0; e < 16U; e++) {
                const uint8_t *de = g_sec_buf + e * 32U;
                if (de[0] == 0x00U) return true; /* End of directory */
                if (de[0] == 0xE5U) {
                    lfn_active = false;
                    lfn_count = 0;
                    continue;
                }
                uint8_t attr = de[11];
                if ((attr & 0x3FU) == FAT_ATTR_LFN) {
                    uint8_t ord = de[0];
                    if (ord & 0x40U) {
                        memset(lfn_buf, 0, sizeof(lfn_buf));
                        lfn_count = 0;
                        lfn_cksum = de[13];
                        lfn_active = true;
                    }
                    if (lfn_active && de[13] == lfn_cksum) {
                        int seq = (int)(ord & 0x1FU);
                        if (seq >= 1 && seq <= 5) {
                            char ch13[13];
                            lfn_collect_chars(de, ch13);
                            int base = (seq - 1) * 13;
                            for (int k = 0; k < 13 && (base + k) < FAT32_MAX_NAME - 1; k++) {
                                lfn_buf[base + k] = ch13[k];
                            }
                            lfn_count++;
                        }
                    }
                    continue;
                }
                if (attr & FAT_ATTR_VOLID) {
                    lfn_active = false;
                    lfn_count = 0;
                    continue;
                }

                char name[FAT32_MAX_NAME];
                if (lfn_active && lfn_count > 0 && lfn_checksum(de) == lfn_cksum && lfn_buf[0]) {
                    k_strncpy(name, lfn_buf, sizeof(name) - 1U);
                } else {
                    decode_83_name(de, name);
                }
                int used_lfn = (lfn_active && lfn_checksum(de) == lfn_cksum) ? lfn_count : 0;
                lfn_active = false;
                lfn_count = 0;

                dir_loc_t loc = { clus, s, e };
                if (!cb(name, de, loc, used_lfn, ctx)) return true;
            }
        }
        uint32_t nxt = fat_get(clus);
        if (nxt >= FAT_EOC || nxt < 2U) break;
        clus = nxt;
    }
    return true;
}

typedef struct {
    const char *target;
    bool        found;
    fat32_entry_t entry;
    dir_loc_t   loc;
    int         lfn_count;
} find_ctx_t;

static bool find_cb(const char *name, const uint8_t *de, dir_loc_t loc, int lfn_count, void *ctx) {
    find_ctx_t *fc = (find_ctx_t *)ctx;
    char shortn[16];
    decode_83_name(de, shortn);
    if (k_strcasecmp(name, fc->target) == 0 || k_strcasecmp(shortn, fc->target) == 0) {
        fc->found = true;
        k_strncpy(fc->entry.name, name, FAT32_MAX_NAME - 1U);
        fc->entry.attr   = de[11];
        fc->entry.is_dir = (de[11] & FAT_ATTR_DIR) != 0;
        fc->entry.size   = rd32(de + 28);
        fc->entry.first_cluster = ((uint32_t)rd16(de + 20) << 16) | (uint32_t)rd16(de + 26);
        fc->loc       = loc;
        fc->lfn_count = lfn_count;
        return false;
    }
    return true;
}

static bool find_in_dir(uint32_t dir_clus, const char *name, find_ctx_t *out) {
    memset(out, 0, sizeof(*out));
    out->target = name;
    if (!iterate_dir(dir_clus, find_cb, out)) return false;
    return out->found;
}

static bool resolve_parent_and_leaf(const char *path, uint32_t *out_dir_clus, char *out_leaf, int leaf_cap) {
    if (!g_vol.mounted || !path || !path[0]) return false;

    uint32_t cur = (path[0] == '/') ? g_vol.root_clus : g_cwd_clus;
    char copy[FAT32_MAX_PATH];
    k_strncpy(copy, path, sizeof(copy) - 1U);

    char *parts[12];
    int nparts = 0;
    char *p = copy;
    while (*p) {
        while (*p == '/' || *p == '\\') p++;
        if (!*p) break;
        char *start = p;
        while (*p && *p != '/' && *p != '\\') p++;
        if (*p) *p++ = '\0';
        if (nparts < 12) parts[nparts++] = start;
    }

    if (nparts == 0) return false;

    for (int i = 0; i < nparts - 1; i++) {
        if (k_strcmp(parts[i], ".") == 0) continue;
        find_ctx_t fc;
        if (!find_in_dir(cur, parts[i], &fc) || !fc.entry.is_dir) {
            set_err("Pasta nao encontrada.");
            return false;
        }
        cur = fc.entry.first_cluster == 0 ? g_vol.root_clus : fc.entry.first_cluster;
    }

    k_strncpy(out_leaf, parts[nparts - 1], (size_t)leaf_cap - 1U);
    *out_dir_clus = cur;
    return true;
}

static bool resolve_dir_cluster(const char *path, uint32_t *out_clus) {
    if (!g_vol.mounted) return false;
    if (!path || !path[0]) { *out_clus = g_cwd_clus; return true; }
    if (k_strcmp(path, "/") == 0) { *out_clus = g_vol.root_clus; return true; }

    uint32_t cur = (path[0] == '/') ? g_vol.root_clus : g_cwd_clus;
    char copy[FAT32_MAX_PATH];
    k_strncpy(copy, path, sizeof(copy) - 1U);

    char *p = copy;
    while (*p) {
        while (*p == '/' || *p == '\\') p++;
        if (!*p) break;
        char *seg = p;
        while (*p && *p != '/' && *p != '\\') p++;
        if (*p) *p++ = '\0';
        if (k_strcmp(seg, ".") == 0) continue;

        find_ctx_t fc;
        if (!find_in_dir(cur, seg, &fc) || !fc.entry.is_dir) {
            set_err("Diretorio nao encontrado.");
            return false;
        }
        cur = fc.entry.first_cluster == 0 ? g_vol.root_clus : fc.entry.first_cluster;
    }
    *out_clus = cur;
    return true;
}

/* Allocate N contiguous directory entry slots in dir_clus */
static bool alloc_dir_slots(uint32_t dir_clus, int needed, dir_loc_t *out_locs) {
    uint32_t clus = dir_clus;
    uint32_t prev = 0;
    uint32_t guard = 0;
    int run = 0;

    while (valid_clus(clus) && guard++ < g_vol.total_clusters) {
        for (uint32_t s = 0; s < g_vol.sec_per_clus; s++) {
            if (!read_clus_sec(clus, s, g_sec_buf)) return false;
            for (uint32_t e = 0; e < 16U; e++) {
                uint8_t first = g_sec_buf[e * 32U];
                if (first == 0x00U || first == 0xE5U) {
                    out_locs[run].clus    = clus;
                    out_locs[run].sec_idx = s;
                    out_locs[run].ent_idx = e;
                    run++;
                    if (run == needed) return true;
                } else {
                    run = 0;
                }
            }
        }
        prev = clus;
        uint32_t nxt = fat_get(clus);
        if (nxt >= FAT_EOC || nxt < 2U) break;
        clus = nxt;
    }

    uint32_t new_clus = alloc_cluster(prev);
    if (new_clus == 0U || !zero_cluster(new_clus)) return false;
    for (int i = 0; i < needed; i++) {
        out_locs[i].clus    = new_clus;
        out_locs[i].sec_idx = (uint32_t)i / 16U;
        out_locs[i].ent_idx = (uint32_t)i % 16U;
    }
    return true;
}

static bool write_dir_entry_slot(dir_loc_t loc, const uint8_t raw32[32]) {
    if (!read_clus_sec(loc.clus, loc.sec_idx, g_sec_buf)) return false;
    memcpy(g_sec_buf + loc.ent_idx * 32U, raw32, 32);
    return write_clus_sec(loc.clus, loc.sec_idx, g_sec_buf);
}

static void fill_lfn_slot(uint8_t raw[32], uint8_t seq, bool is_last, uint8_t cksum, const char *name) {
    memset(raw, 0xFF, 32);
    raw[0]  = (uint8_t)(seq | (is_last ? 0x40U : 0x00U));
    raw[11] = FAT_ATTR_LFN;
    raw[12] = 0;
    raw[13] = cksum;
    raw[26] = 0;
    raw[27] = 0;

    static const uint8_t offs[13] = {1,3,5,7,9, 14,16,18,20,22,24, 28,30};
    int start = (int)(seq - 1U) * 13;
    int len   = (int)k_strlen(name);
    for (int i = 0; i < 13; i++) {
        int idx = start + i;
        uint16_t wc = 0xFFFFU;
        if (idx < len) wc = (uint8_t)name[idx];
        else if (idx == len) wc = 0x0000U;
        raw[offs[i]]     = (uint8_t)(wc & 0xFFU);
        raw[offs[i] + 1] = (uint8_t)((wc >> 8) & 0xFFU);
    }
}

static bool create_entry(uint32_t dir_clus, const char *name, uint8_t attr, uint32_t first_clus, uint32_t size) {
    uint8_t sname[11];
    bool need_lfn = false;
    build_83_name(name, sname, &need_lfn);

    int lfn_slots = 0;
    if (need_lfn) {
        int len = (int)k_strlen(name);
        lfn_slots = (len + 12) / 13;
        if (lfn_slots > 4) lfn_slots = 4;
    }

    dir_loc_t locs[6];
    if (!alloc_dir_slots(dir_clus, lfn_slots + 1, locs)) return false;

    if (lfn_slots > 0) {
        uint8_t cksum = lfn_checksum(sname);
        for (int i = 0; i < lfn_slots; i++) {
            uint8_t seq = (uint8_t)(lfn_slots - i);
            uint8_t raw[32];
            fill_lfn_slot(raw, seq, i == 0, cksum, name);
            if (!write_dir_entry_slot(locs[i], raw)) return false;
        }
    }

    uint8_t de[32];
    memset(de, 0, sizeof(de));
    memcpy(de, sname, 11);
    de[11] = attr;
    wr16(de + 20, (uint16_t)((first_clus >> 16) & 0xFFFFU));
    wr16(de + 26, (uint16_t)(first_clus & 0xFFFFU));
    wr32(de + 28, size);
    return write_dir_entry_slot(locs[lfn_slots], de);
}

static bool mark_deleted(dir_loc_t file_loc, int lfn_count, uint32_t dir_clus) {
    (void)lfn_count;
    (void)dir_clus;
    if (!read_clus_sec(file_loc.clus, file_loc.sec_idx, g_sec_buf)) return false;
    uint8_t cksum = lfn_checksum(g_sec_buf + file_loc.ent_idx * 32U);
    g_sec_buf[file_loc.ent_idx * 32U] = 0xE5U;

    /* Also clean preceding LFN entries in the same sector if they share checksum */
    for (int e = (int)file_loc.ent_idx - 1; e >= 0; e--) {
        uint8_t *de = g_sec_buf + (uint32_t)e * 32U;
        if (de[11] == FAT_ATTR_LFN && de[13] == cksum) {
            de[0] = 0xE5U;
        } else {
            break;
        }
    }
    return write_clus_sec(file_loc.clus, file_loc.sec_idx, g_sec_buf);
}

bool fat32_mount(int dev_idx) {
    memset(&g_vol, 0, sizeof(g_vol));
    g_cwd_clus = 2;
    k_strcpy(g_cwd_path, "/");
    set_err("");

    const disk_dev_t *d = disk_get(dev_idx);
    if (!d || !d->has_fat32) {
        set_err("Particao FAT32 nao encontrada nesta unidade.");
        return false;
    }

    if (!disk_read(dev_idx, d->fat32_lba, 1, g_sec_buf)) {
        set_err(disk_get_last_err());
        return false;
    }

    uint16_t bps = rd16(g_sec_buf + 11);
    uint8_t  spc = g_sec_buf[13];
    uint16_t rsv = rd16(g_sec_buf + 14);
    uint8_t  nfat = g_sec_buf[16];
    uint32_t fsz  = rd32(g_sec_buf + 36);
    uint32_t root = rd32(g_sec_buf + 44);
    uint16_t fsi  = rd16(g_sec_buf + 48);
    uint32_t tot  = rd32(g_sec_buf + 32);

    if (bps != 512U || spc == 0 || nfat == 0 || fsz == 0 || root < 2U) {
        set_err("BPB FAT32 invalido.");
        return false;
    }
    if (tot == 0) tot = d->fat32_sectors;

    g_vol.mounted        = true;
    g_vol.dev_idx        = dev_idx;
    g_vol.part_lba       = d->fat32_lba;
    g_vol.part_sectors   = tot;
    g_vol.bytes_per_sec  = bps;
    g_vol.sec_per_clus   = spc;
    g_vol.bytes_per_clus = (uint32_t)bps * (uint32_t)spc;
    g_vol.reserved_secs  = rsv;
    g_vol.num_fats       = nfat;
    g_vol.fat_secs       = fsz;
    g_vol.root_clus      = root;
    g_vol.fsinfo_sec     = fsi;
    g_vol.fat_start_lba  = d->fat32_lba + rsv;
    g_vol.data_start_lba = g_vol.fat_start_lba + (uint32_t)nfat * fsz;

    uint32_t meta_secs = rsv + (uint32_t)nfat * fsz;
    if (tot <= meta_secs) {
        g_vol.mounted = false;
        set_err("Geometria FAT32 inconsistente.");
        return false;
    }
    g_vol.total_clusters = (tot - meta_secs) / spc;
    g_vol.free_clusters  = g_vol.total_clusters;
    g_vol.next_free_hint = 2U;

    memcpy(g_vol.label, g_sec_buf + 71, 11);
    g_vol.label[11] = '\0';
    for (int i = 10; i >= 0 && g_vol.label[i] == ' '; i--) g_vol.label[i] = '\0';
    if (!g_vol.label[0]) k_strcpy(g_vol.label, "AETHER_FAT");

    if (fsi > 0 && fsi < rsv && disk_read(dev_idx, d->fat32_lba + fsi, 1, g_sec_buf)) {
        if (rd32(g_sec_buf) == 0x41615252U && rd32(g_sec_buf + 484) == 0x61417272U) {
            uint32_t fc = rd32(g_sec_buf + 488);
            uint32_t nf = rd32(g_sec_buf + 492);
            if (fc <= g_vol.total_clusters) g_vol.free_clusters = fc;
            if (valid_clus(nf)) g_vol.next_free_hint = nf;
        }
    }

    g_fat_cache_sec = 0xFFFFFFFFU;
    g_cwd_clus = root;
    k_strcpy(g_cwd_path, "/");
    return true;
}

bool fat32_init(void) {
    memset(&g_vol, 0, sizeof(g_vol));
    g_fat_cache_sec = 0xFFFFFFFFU;
    int n = disk_count();
    /* Pass 1: prefer genuine Aether-x86 media */
    for (int i = 0; i < n; i++) {
        const disk_dev_t *d = disk_get(i);
        if (d && d->kind == DISK_KIND_AETHER_IMG && d->has_fat32) {
            if (fat32_mount(i)) return true;
        }
    }
    /* Pass 2: mount any FAT32 disk READ-ONLY if it's an internal HDD */
    for (int i = 0; i < n; i++) {
        const disk_dev_t *d = disk_get(i);
        if (d && d->has_fat32) {
            if (fat32_mount(i)) return true;
        }
    }
    return false;
}

void fat32_unmount(void) {
    memset(&g_vol, 0, sizeof(g_vol));
    g_fat_cache_sec = 0xFFFFFFFFU;
    g_cwd_clus = 2;
    k_strcpy(g_cwd_path, "/");
}

bool fat32_is_mounted(void) {
    return g_vol.mounted;
}

void fat32_get_vol_info(fat32_vol_info_t *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!g_vol.mounted) return;
    const disk_dev_t *d = disk_get(g_vol.dev_idx);
    out->mounted           = true;
    out->dev_idx           = g_vol.dev_idx;
    if (d) k_strncpy(out->dev_name, d->name, sizeof(out->dev_name));
    k_strncpy(out->label, g_vol.label, sizeof(out->label));
    out->read_only         = !disk_can_write(g_vol.dev_idx);
    out->total_clusters    = g_vol.total_clusters;
    out->free_clusters     = g_vol.free_clusters;
    out->bytes_per_cluster = g_vol.bytes_per_clus;
    out->total_kb          = (uint32_t)(((uint64_t)g_vol.total_clusters * g_vol.bytes_per_clus) / 1024U);
    out->free_kb           = (uint32_t)(((uint64_t)g_vol.free_clusters * g_vol.bytes_per_clus) / 1024U);
}

const char *fat32_get_last_err(void) {
    return g_err;
}

const char *fat32_getcwd(void) {
    return g_cwd_path;
}

typedef struct {
    fat32_entry_t *out;
    int            max;
    int            count;
} list_ctx_t;

static bool list_cb(const char *name, const uint8_t *de, dir_loc_t loc, int lfn_count, void *ctx) {
    (void)loc;
    (void)lfn_count;
    list_ctx_t *lc = (list_ctx_t *)ctx;
    if (k_strcmp(name, ".") == 0) return true;
    if (lc->count >= lc->max) return false;
    fat32_entry_t *ent = &lc->out[lc->count++];
    k_strncpy(ent->name, name, FAT32_MAX_NAME - 1U);
    ent->attr          = de[11];
    ent->is_dir        = (de[11] & FAT_ATTR_DIR) != 0;
    ent->size          = rd32(de + 28);
    ent->first_cluster = ((uint32_t)rd16(de + 20) << 16) | (uint32_t)rd16(de + 26);
    return true;
}

int fat32_list(const char *path, fat32_entry_t *out, int max_entries) {
    if (!g_vol.mounted || !out || max_entries <= 0) return 0;
    uint32_t clus = g_cwd_clus;
    if (path && path[0]) {
        if (!resolve_dir_cluster(path, &clus)) return 0;
    }
    list_ctx_t lc = { out, max_entries, 0 };
    (void)iterate_dir(clus, list_cb, &lc);
    return lc.count;
}

static void push_cwd_segment(const char *seg) {
    if (k_strcmp(seg, ".") == 0) return;
    if (k_strcmp(seg, "..") == 0) {
        int len = (int)k_strlen(g_cwd_path);
        if (len <= 1) return;
        for (int i = len - 1; i >= 0; i--) {
            if (g_cwd_path[i] == '/') {
                g_cwd_path[i == 0 ? 1 : i] = '\0';
                break;
            }
        }
        return;
    }
    int cur_len = (int)k_strlen(g_cwd_path);
    int seg_len = (int)k_strlen(seg);
    if (cur_len + seg_len + 2 < FAT32_MAX_PATH) {
        if (cur_len > 1) k_strcat(g_cwd_path, "/");
        k_strcat(g_cwd_path, seg);
    }
}

bool fat32_chdir(const char *path) {
    if (!g_vol.mounted || !path || !path[0]) return false;
    if (k_strcmp(path, "/") == 0) {
        g_cwd_clus = g_vol.root_clus;
        k_strcpy(g_cwd_path, "/");
        return true;
    }

    uint32_t save_clus = g_cwd_clus;
    char save_path[FAT32_MAX_PATH];
    k_strcpy(save_path, g_cwd_path);

    if (path[0] == '/') {
        g_cwd_clus = g_vol.root_clus;
        k_strcpy(g_cwd_path, "/");
    }

    char copy[FAT32_MAX_PATH];
    k_strncpy(copy, path, sizeof(copy) - 1U);
    char *p = copy;
    while (*p) {
        while (*p == '/' || *p == '\\') p++;
        if (!*p) break;
        char *seg = p;
        while (*p && *p != '/' && *p != '\\') p++;
        if (*p) *p++ = '\0';
        if (k_strcmp(seg, ".") == 0) continue;

        find_ctx_t fc;
        if (!find_in_dir(g_cwd_clus, seg, &fc) || !fc.entry.is_dir) {
            g_cwd_clus = save_clus;
            k_strcpy(g_cwd_path, save_path);
            set_err("Pasta nao encontrada.");
            return false;
        }
        g_cwd_clus = (fc.entry.first_cluster == 0) ? g_vol.root_clus : fc.entry.first_cluster;
        push_cwd_segment(k_strcmp(seg, "..") == 0 ? ".." : fc.entry.name);
    }
    return true;
}

bool fat32_stat(const char *path, fat32_entry_t *out) {
    if (!g_vol.mounted || !path || !out) return false;
    if (k_strcmp(path, "/") == 0) {
        memset(out, 0, sizeof(*out));
        k_strcpy(out->name, "/");
        out->is_dir = true;
        out->first_cluster = g_vol.root_clus;
        return true;
    }
    uint32_t dir_c = 0;
    char leaf[FAT32_MAX_NAME];
    if (!resolve_parent_and_leaf(path, &dir_c, leaf, sizeof(leaf))) return false;
    find_ctx_t fc;
    if (!find_in_dir(dir_c, leaf, &fc)) return false;
    *out = fc.entry;
    return true;
}

bool fat32_read_file(const char *path, void *buf, uint32_t max_bytes, uint32_t *out_bytes) {
    if (out_bytes) *out_bytes = 0;
    if (!g_vol.mounted || !buf) return false;

    uint32_t dir_c = 0;
    char leaf[FAT32_MAX_NAME];
    if (!resolve_parent_and_leaf(path, &dir_c, leaf, sizeof(leaf))) return false;

    find_ctx_t fc;
    if (!find_in_dir(dir_c, leaf, &fc) || fc.entry.is_dir) {
        set_err("Arquivo nao encontrado.");
        return false;
    }

    uint32_t to_read = fc.entry.size;
    if (to_read > max_bytes) to_read = max_bytes;
    uint32_t done = 0;
    uint32_t clus = fc.entry.first_cluster;
    uint32_t guard = 0;
    uint8_t *dst = (uint8_t *)buf;

    const disk_dev_t *fdev = disk_get(g_vol.dev_idx);
    uint32_t max_batch = (fdev && fdev->usb_idx < 0) ? 64U : 8U;
    uint32_t pump_ctr = 0;
    while (done < to_read && valid_clus(clus) && guard < g_vol.total_clusters) {
        uint32_t rem = to_read - done;
        if (rem >= 512U) {
            /* Coalesce contiguous clusters into fast multi-sector reads */
            uint32_t max_full_secs = rem / 512U;
            uint32_t batch_cap = (max_full_secs < max_batch) ? max_full_secs : max_batch;
            uint32_t run_lba = clus_to_lba(clus);
            uint32_t run_secs = 0;
            uint32_t cur = clus;

            while (run_secs + g_vol.sec_per_clus <= batch_cap && valid_clus(cur) && guard < g_vol.total_clusters) {
                run_secs += g_vol.sec_per_clus;
                guard++;
                uint32_t nxt = fat_get(cur);
                if (nxt == cur + 1U && nxt < FAT_EOC && valid_clus(nxt)) {
                    cur = nxt;
                } else {
                    cur = nxt;
                    break;
                }
            }

            if (run_secs > 0) {
                if (!disk_read(g_vol.dev_idx, run_lba, (uint8_t)run_secs, dst + done)) {
                    set_err("Erro de leitura do arquivo.");
                    return false;
                }
                done += run_secs * 512U;
                clus = cur;
                pump_ctr += run_secs;
                if (pump_ctr >= 32U) {
                    pump_ctr = 0;
                    hda_tick(timer_get_ms());
                }
                continue;
            }
        }

        /* Partial sector tail or single-cluster non-aligned end */
        guard++;
        for (uint32_t s = 0; s < g_vol.sec_per_clus && done < to_read; s++) {
            if (!read_clus_sec(clus, s, g_sec_buf)) {
                set_err("Erro de leitura do arquivo.");
                return false;
            }
            uint32_t chunk = to_read - done;
            if (chunk > 512U) chunk = 512U;
            memcpy(dst + done, g_sec_buf, chunk);
            done += chunk;
        }
        clus = fat_get(clus);
        if (clus >= FAT_EOC || clus < 2U) break;
    }

    if (out_bytes) *out_bytes = done;
    return true;
}

bool fat32_write_file(const char *path, const void *data, uint32_t size) {
    if (!check_writable()) return false;

    uint32_t dir_c = 0;
    char leaf[FAT32_MAX_NAME];
    if (!resolve_parent_and_leaf(path, &dir_c, leaf, sizeof(leaf))) return false;
    if (!leaf[0] || k_strcmp(leaf, ".") == 0 || k_strcmp(leaf, "..") == 0) {
        set_err("Nome de arquivo invalido.");
        return false;
    }

    find_ctx_t fc;
    bool exists = find_in_dir(dir_c, leaf, &fc);
    if (exists && fc.entry.is_dir) {
        set_err("Ja existe uma pasta com esse nome.");
        return false;
    }

    uint32_t first_clus = 0;
    if (size > 0 && data) {
        uint32_t clus_needed = (size + g_vol.bytes_per_clus - 1U) / g_vol.bytes_per_clus;
        uint32_t prev = 0;
        const uint8_t *src = (const uint8_t *)data;
        uint32_t written = 0;

        for (uint32_t ci = 0; ci < clus_needed; ci++) {
            uint32_t nc = alloc_cluster(prev);
            if (nc == 0U) {
                if (first_clus != 0U) free_chain(first_clus);
                return false;
            }
            if (first_clus == 0U) first_clus = nc;
            prev = nc;

            for (uint32_t s = 0; s < g_vol.sec_per_clus; s++) {
                memset(g_sec_buf, 0, 512);
                if (written < size) {
                    uint32_t chunk = size - written;
                    if (chunk > 512U) chunk = 512U;
                    memcpy(g_sec_buf, src + written, chunk);
                    written += chunk;
                }
                if (!write_clus_sec(nc, s, g_sec_buf)) {
                    free_chain(first_clus);
                    set_err("Erro de gravacao no disco.");
                    return false;
                }
            }
        }
    }

    if (exists) {
        if (!read_clus_sec(fc.loc.clus, fc.loc.sec_idx, g_sec_buf)) {
            if (first_clus != 0U) free_chain(first_clus);
            return false;
        }
        uint8_t *de = g_sec_buf + fc.loc.ent_idx * 32U;
        uint32_t old_clus = fc.entry.first_cluster;
        de[11] |= FAT_ATTR_ARCHIVE;
        wr16(de + 20, (uint16_t)((first_clus >> 16) & 0xFFFFU));
        wr16(de + 26, (uint16_t)(first_clus & 0xFFFFU));
        wr32(de + 28, size);
        if (!write_clus_sec(fc.loc.clus, fc.loc.sec_idx, g_sec_buf)) {
            if (first_clus != 0U) free_chain(first_clus);
            return false;
        }
        if (old_clus >= 2U) free_chain(old_clus);
        return true;
    }

    if (!create_entry(dir_c, leaf, FAT_ATTR_ARCHIVE, first_clus, size)) {
        if (first_clus != 0U) free_chain(first_clus);
        return false;
    }
    return true;
}

bool fat32_delete(const char *path) {
    if (!check_writable()) return false;
    uint32_t dir_c = 0;
    char leaf[FAT32_MAX_NAME];
    if (!resolve_parent_and_leaf(path, &dir_c, leaf, sizeof(leaf))) return false;
    find_ctx_t fc;
    if (!find_in_dir(dir_c, leaf, &fc)) {
        set_err("Arquivo nao encontrado.");
        return false;
    }
    if (fc.entry.is_dir) {
        set_err("Use rmdir para apagar pastas.");
        return false;
    }
    if (!mark_deleted(fc.loc, fc.lfn_count, dir_c)) return false;
    if (fc.entry.first_cluster >= 2U) free_chain(fc.entry.first_cluster);
    return true;
}

bool fat32_mkdir(const char *path) {
    if (!check_writable()) return false;
    uint32_t dir_c = 0;
    char leaf[FAT32_MAX_NAME];
    if (!resolve_parent_and_leaf(path, &dir_c, leaf, sizeof(leaf))) return false;
    if (!leaf[0] || k_strcmp(leaf, ".") == 0 || k_strcmp(leaf, "..") == 0) {
        set_err("Nome de pasta invalido.");
        return false;
    }
    find_ctx_t fc;
    if (find_in_dir(dir_c, leaf, &fc)) {
        set_err("Ja existe arquivo ou pasta com esse nome.");
        return false;
    }

    uint32_t nc = alloc_cluster(0U);
    if (nc == 0U) return false;
    if (!zero_cluster(nc)) {
        free_chain(nc);
        return false;
    }

    /* Populate "." and ".." entries */
    memset(g_sec_buf, 0, 512);
    uint8_t *dot = g_sec_buf;
    memset(dot, ' ', 11);
    dot[0]  = '.';
    dot[11] = FAT_ATTR_DIR;
    wr16(dot + 20, (uint16_t)((nc >> 16) & 0xFFFFU));
    wr16(dot + 26, (uint16_t)(nc & 0xFFFFU));

    uint8_t *dotdot = g_sec_buf + 32;
    memset(dotdot, ' ', 11);
    dotdot[0]  = '.';
    dotdot[1]  = '.';
    dotdot[11] = FAT_ATTR_DIR;
    uint32_t parent_dotdot = (dir_c == g_vol.root_clus) ? 0U : dir_c;
    wr16(dotdot + 20, (uint16_t)((parent_dotdot >> 16) & 0xFFFFU));
    wr16(dotdot + 26, (uint16_t)(parent_dotdot & 0xFFFFU));

    if (!write_clus_sec(nc, 0, g_sec_buf)) {
        free_chain(nc);
        return false;
    }

    if (!create_entry(dir_c, leaf, FAT_ATTR_DIR, nc, 0U)) {
        free_chain(nc);
        return false;
    }
    return true;
}

static bool dir_empty_cb(const char *name, const uint8_t *de, dir_loc_t loc, int lfn_count, void *ctx) {
    (void)de; (void)loc; (void)lfn_count;
    if (k_strcmp(name, ".") == 0 || k_strcmp(name, "..") == 0) return true;
    *(bool *)ctx = false;
    return false;
}

bool fat32_rmdir(const char *path) {
    if (!check_writable()) return false;
    uint32_t dir_c = 0;
    char leaf[FAT32_MAX_NAME];
    if (!resolve_parent_and_leaf(path, &dir_c, leaf, sizeof(leaf))) return false;
    find_ctx_t fc;
    if (!find_in_dir(dir_c, leaf, &fc) || !fc.entry.is_dir) {
        set_err("Pasta nao encontrada.");
        return false;
    }
    if (fc.entry.first_cluster < 2U || fc.entry.first_cluster == g_cwd_clus) {
        set_err("Pasta em uso ou invalida.");
        return false;
    }
    bool empty = true;
    (void)iterate_dir(fc.entry.first_cluster, dir_empty_cb, &empty);
    if (!empty) {
        set_err("A pasta nao esta vazia.");
        return false;
    }
    if (!mark_deleted(fc.loc, fc.lfn_count, dir_c)) return false;
    free_chain(fc.entry.first_cluster);
    return true;
}

bool fat32_rename(const char *old_path, const char *new_name) {
    if (!check_writable() || !new_name || !new_name[0]) return false;
    uint32_t dir_c = 0;
    char leaf[FAT32_MAX_NAME];
    if (!resolve_parent_and_leaf(old_path, &dir_c, leaf, sizeof(leaf))) return false;
    find_ctx_t fc;
    if (!find_in_dir(dir_c, leaf, &fc)) {
        set_err("Origem nao encontrada.");
        return false;
    }
    find_ctx_t chk;
    if (find_in_dir(dir_c, new_name, &chk)) {
        set_err("Destino ja existe.");
        return false;
    }
    if (!create_entry(dir_c, new_name, fc.entry.attr, fc.entry.first_cluster, fc.entry.size)) return false;
    return mark_deleted(fc.loc, fc.lfn_count, dir_c);
}

bool fat32_copy(const char *src_path, const char *dst_path) {
    if (!check_writable()) return false;
    fat32_entry_t st;
    if (!fat32_stat(src_path, &st) || st.is_dir) {
        set_err("Arquivo de origem invalido.");
        return false;
    }
    if (st.size > 65536U) {
        set_err("Arquivo > 64KB para copia.");
        return false;
    }
    uint8_t *tmp = st.size > 0 ? (uint8_t *)kmalloc(st.size) : NULL;
    if (st.size > 0 && !tmp) return false;
    uint32_t got = 0;
    bool ok = fat32_read_file(src_path, tmp ? (void *)tmp : (void *)&got, st.size, &got);
    if (ok) ok = fat32_write_file(dst_path, tmp, got);
    if (tmp) kfree(tmp);
    return ok;
}
