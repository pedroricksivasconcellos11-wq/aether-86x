/*
 * Aether-x86 OS - Phase 3 POSIX / stdio File Layer Implementation over FAT32
 */
#include "posix_fs.h"
#include "fat32.h"
#include "kheap.h"
#include "string.h"

static AETHER_FILE g_fds[AETHER_MAX_FDS];

static bool mode_has(const char *mode, char ch) {
    if (!mode) return false;
    for (const char *p = mode; *p; p++) {
        if (*p == ch) return true;
    }
    return false;
}

AETHER_FILE *aether_fopen(const char *path, const char *mode) {
    if (!path || !path[0] || !fat32_is_mounted()) return NULL;

    int slot = -1;
    for (int i = 0; i < AETHER_MAX_FDS; i++) {
        if (!g_fds[i].used) { slot = i; break; }
    }
    if (slot < 0) return NULL;

    bool want_write  = mode_has(mode, 'w') || mode_has(mode, 'a') || mode_has(mode, '+');
    bool want_trunc  = mode_has(mode, 'w');
    bool want_append = mode_has(mode, 'a');

    AETHER_FILE *fp = &g_fds[slot];
    memset(fp, 0, sizeof(*fp));
    k_strncpy(fp->path, path, sizeof(fp->path) - 1U);
    fp->writable = want_write;

    if (want_trunc) {
        fp->cap = 4096U;
        fp->buf = (uint8_t *)kzalloc(fp->cap);
        if (!fp->buf) return NULL;
        fp->size = 0U;
        fp->pos = 0U;
        fp->dirty = true;
    } else {
        fat32_entry_t st;
        if (!fat32_stat(path, &st) || st.is_dir) {
            if (!want_write) return NULL;
            fp->cap = 4096U;
            fp->buf = (uint8_t *)kzalloc(fp->cap);
            if (!fp->buf) return NULL;
            fp->size = 0U;
            fp->pos = 0U;
            fp->dirty = true;
        } else {
            if (st.size > AETHER_MAX_FILE_BYTES) return NULL;
            fp->cap = (st.size < 64U) ? 64U : (st.size + (want_write ? 4096U : 0U));
            fp->buf = (uint8_t *)kzalloc(fp->cap);
            if (!fp->buf) return NULL;
            uint32_t got = 0U;
            if (!fat32_read_file(path, fp->buf, st.size, &got)) {
                kfree(fp->buf);
                fp->buf = NULL;
                return NULL;
            }
            fp->size = got;
            fp->pos = want_append ? got : 0U;
        }
    }

    fp->used = true;
    return fp;
}

size_t aether_fread(void *ptr, size_t size, size_t nmemb, AETHER_FILE *fp) {
    if (!ptr || !fp || !fp->used || size == 0U || nmemb == 0U) return 0U;
    uint32_t want = (uint32_t)(size * nmemb);
    if (fp->pos >= fp->size) {
        fp->eof = true;
        return 0U;
    }
    uint32_t avail = fp->size - fp->pos;
    if (want > avail) {
        want = avail;
        fp->eof = true;
    }
    memcpy(ptr, fp->buf + fp->pos, want);
    fp->pos += want;
    return want / (uint32_t)size;
}

size_t aether_fwrite(const void *ptr, size_t size, size_t nmemb, AETHER_FILE *fp) {
    if (!ptr || !fp || !fp->used || !fp->writable || size == 0U || nmemb == 0U) return 0U;
    uint32_t want = (uint32_t)(size * nmemb);
    uint32_t end = fp->pos + want;
    if (end < fp->pos || end > AETHER_MAX_FILE_BYTES) return 0U;
    if (end > fp->cap) {
        uint32_t new_cap = fp->cap * 2U;
        while (new_cap < end && new_cap < AETHER_MAX_FILE_BYTES) new_cap *= 2U;
        if (new_cap < end) new_cap = end;
        uint8_t *nb = (uint8_t *)kzalloc(new_cap);
        if (!nb) return 0U;
        if (fp->size > 0U) memcpy(nb, fp->buf, fp->size);
        kfree(fp->buf);
        fp->buf = nb;
        fp->cap = new_cap;
    }
    memcpy(fp->buf + fp->pos, ptr, want);
    fp->pos = end;
    if (end > fp->size) fp->size = end;
    fp->dirty = true;
    fp->eof = false;
    return nmemb;
}

int aether_fseek(AETHER_FILE *fp, long offset, int whence) {
    if (!fp || !fp->used) return -1;
    long base = 0;
    if (whence == AETHER_SEEK_SET) base = 0;
    else if (whence == AETHER_SEEK_CUR) base = (long)fp->pos;
    else if (whence == AETHER_SEEK_END) base = (long)fp->size;
    else return -1;
    long target = base + offset;
    if (target < 0 || (uint32_t)target > fp->size) return -1;
    fp->pos = (uint32_t)target;
    fp->eof = false;
    return 0;
}

long aether_ftell(AETHER_FILE *fp) {
    if (!fp || !fp->used) return -1L;
    return (long)fp->pos;
}

void aether_rewind(AETHER_FILE *fp) {
    if (!fp || !fp->used) return;
    fp->pos = 0U;
    fp->eof = false;
}

int aether_feof(AETHER_FILE *fp) {
    if (!fp || !fp->used) return 1;
    return (fp->eof || fp->pos >= fp->size) ? 1 : 0;
}

int aether_fgetc(AETHER_FILE *fp) {
    if (!fp || !fp->used || fp->pos >= fp->size) {
        if (fp) fp->eof = true;
        return -1;
    }
    return (int)fp->buf[fp->pos++];
}

char *aether_fgets(char *s, int n, AETHER_FILE *fp) {
    if (!s || n <= 1 || !fp || !fp->used || fp->pos >= fp->size) return NULL;
    int i = 0;
    while (i < n - 1) {
        int c = aether_fgetc(fp);
        if (c < 0) break;
        s[i++] = (char)c;
        if (c == '\n') break;
    }
    if (i == 0) return NULL;
    s[i] = '\0';
    return s;
}

int aether_fclose(AETHER_FILE *fp) {
    if (!fp || !fp->used) return -1;
    int rc = 0;
    if (fp->dirty && fp->writable) {
        if (!fat32_write_file(fp->path, fp->buf, fp->size)) {
            rc = -1;
        }
    }
    if (fp->buf) kfree(fp->buf);
    memset(fp, 0, sizeof(*fp));
    return rc;
}

int aether_open_fd_count(void) {
    int c = 0;
    for (int i = 0; i < AETHER_MAX_FDS; i++) {
        if (g_fds[i].used) c++;
    }
    return c;
}
