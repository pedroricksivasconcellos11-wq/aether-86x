/*
 * Aether-x86 OS - DOOM.AEX (Genuine id Software DOOM via Daivuk/PureDOOM)
 * Zero AI-written game engine: compiles the actual 1993 id Software C engine
 * against Aether-x86's freestanding aex_api_t and loads /DOOM/DOOM1.WAD from FAT32.
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

/* Minimal freestanding declarations expected by PureDOOM */
#ifndef NULL
#define NULL ((void *)0)
#endif
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2

/* Map PureDOOM's internal string/math names safely where needed */
#define DOOM_IMPLEMENTATION
#define DOOM_NO_STDLIB
#include "doom_src/PureDOOM.h"

static const aex_api_t *g_api = NULL;
static bool g_inited = false;
static bool g_doom_ready = false;
static bool g_doom_failed = false;
static bool g_doom_exited = false;
static char g_status[112] = "Iniciando DOOM real...";
static char g_err_msg[128] = "";
static char g_last_log[96] = "";
static char g_log_lines[8][96];
static int  g_log_cnt = 0;
static int  g_exit_code = 0;
static uint32_t g_alloc_fail_sz = 0;

/* Minimal freestanding i386 setjmp/longjmp so doom_exit() stops doom_init() immediately */
typedef uint32_t ae_jmp_buf[6]; /* ebx, esi, edi, ebp, esp, eip */
static ae_jmp_buf g_exit_jmp;
static bool g_jmp_active = false;

__attribute__((noinline))
static int ae_setjmp(ae_jmp_buf env) {
    int ret = 0;
    __asm__ __volatile__(
        "movl %%ebx, 0(%1)\n\t"
        "movl %%esi, 4(%1)\n\t"
        "movl %%edi, 8(%1)\n\t"
        "movl %%ebp, 12(%1)\n\t"
        "movl %%esp, 16(%1)\n\t"
        "movl $1f,   20(%1)\n\t"
        "xorl %%eax, %%eax\n\t"
        "1:\n\t"
        "movl %%eax, %0\n\t"
        : "=r"(ret)
        : "r"(env)
        : "eax", "memory", "cc"
    );
    return ret;
}

__attribute__((noinline, noreturn))
static void ae_longjmp(ae_jmp_buf env, int val) {
    if (val == 0) val = 1;
    __asm__ __volatile__(
        "movl 0(%0),  %%ebx\n\t"
        "movl 4(%0),  %%esi\n\t"
        "movl 8(%0),  %%edi\n\t"
        "movl 12(%0), %%ebp\n\t"
        "movl 16(%0), %%esp\n\t"
        "movl 20(%0), %%ecx\n\t"
        "movl %1,     %%eax\n\t"
        "jmp *%%ecx\n\t"
        :
        : "r"(env), "r"(val)
        : "eax", "ecx", "memory"
    );
    __builtin_unreachable();
}

static uint8_t *g_wad_buf = NULL;
static uint32_t g_wad_size = 0;

typedef struct {
    bool     used;
    uint32_t pos;
    uint32_t len;
    uint8_t *data;
    bool     writable;
} dfile_t;

#define MAX_DFILES 8
static dfile_t g_files[MAX_DFILES];
static int g_key_ttl[256];
static int g_mouse_fire_ttl = 0;
static uint32_t g_last_ms = 0;
static uint32_t g_snd_ms = 0;
static int g_last_mx = -1;
static int g_boot_stage = 0; /* 0 = pending paint, 1 = init next tick, 2 = done */
static bool g_ptr_lock = false;
static int g_vx = 0, g_vy = 0, g_vw = 640, g_vh = 400;

static void doom_set_lock(bool on) {
    g_ptr_lock = on;
    if (g_api && g_api->mouse_set_pointer_lock) {
        g_api->mouse_set_pointer_lock(on, g_vx + g_vw / 2, g_vy + g_vh / 2);
    }
    if (g_api && g_api->gfx_set_cursor_hidden) {
        g_api->gfx_set_cursor_hidden(on);
    }
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr);

__attribute__((section(".aex_hdr"), used))
const aex_hdr_t g_aex_hdr = {
    .magic       = AEX_MAGIC,
    .abi_ver     = AEX_ABI_VER,
    .flags       = 0,
    .load_vaddr  = AEX_LOAD_VADDR,
    .entry_vaddr = (uint32_t)(uintptr_t)aex_main,
    .file_size   = 0,
    .bss_size    = 0x000A0000U,
    .win_w       = 640,
    .win_h       = 436,
    .title       = "DOOM (id Software - Real)",
    .reserved    = { 0, 0 },
};

/* ---------------- PureDOOM OS Callbacks ---------------- */
static void ae_doom_print(const char *str) {
    if (!str || !str[0]) return;
    const char *p = str;
    while (*p) {
        while (*p == '\r' || *p == '\n') p++;
        if (!*p) break;
        char line[96];
        int len = 0;
        while (p[len] && p[len] != '\r' && p[len] != '\n' && len < (int)sizeof(line) - 1) {
            line[len] = p[len];
            len++;
        }
        line[len] = '\0';
        p += len;
        if (len > 0) {
            g_api->k_strcpy(g_last_log, line);
            if (!g_err_msg[0] &&
                (g_api->k_strstr(line, "Error") || g_api->k_strstr(line, "ERROR") ||
                 g_api->k_strstr(line, "insuficiente") || g_api->k_strstr(line, "failed") ||
                 g_api->k_strstr(line, "not found") || g_api->k_strstr(line, "Couldn't"))) {
                g_api->k_strncpy(g_err_msg, line, sizeof(g_err_msg) - 1);
                g_err_msg[sizeof(g_err_msg) - 1] = '\0';
            }
            if (g_log_cnt < 8) {
                g_api->k_strcpy(g_log_lines[g_log_cnt++], line);
            } else {
                for (int i = 0; i < 7; i++) g_api->k_strcpy(g_log_lines[i], g_log_lines[i + 1]);
                g_api->k_strcpy(g_log_lines[7], line);
            }
        }
    }
}

static void *ae_doom_malloc(int size) {
    if (!g_api || !g_api->kmalloc || size <= 0) return NULL;
    void *p = g_api->kmalloc((size_t)size);
    if (!p && g_alloc_fail_sz == 0) {
        g_alloc_fail_sz = (uint32_t)size;
    }
    return p;
}

static void ae_doom_free(void *ptr) {
    if (g_api && g_api->kfree && ptr) g_api->kfree(ptr);
}

static void *ae_doom_open(const char *filename, const char *mode) {
    if (!filename) return NULL;
    /* Extract basename after last '/' or '\\' */
    const char *base = filename;
    for (const char *p = filename; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    bool want_write = (mode && (mode[0] == 'w' || mode[0] == 'a'));

    /* Only serve DOOM1.WAD (or DOOM.WAD / FREEDOOM1.WAD) from RAM */
    if (!want_write && g_wad_buf && g_wad_size > 0) {
        if (g_api->k_strcasecmp(base, "doom1.wad") == 0 ||
            g_api->k_strcasecmp(base, "doom.wad") == 0 ||
            g_api->k_strcasecmp(base, "freedoom1.wad") == 0) {
            for (int i = 0; i < MAX_DFILES; i++) {
                if (!g_files[i].used) {
                    g_files[i].used = true;
                    g_files[i].pos = 0;
                    g_files[i].len = g_wad_size;
                    g_files[i].data = g_wad_buf;
                    g_files[i].writable = false;
                    return &g_files[i];
                }
            }
        }
    }
    return NULL;
}

static void ae_doom_close(void *handle) {
    if (!handle) return;
    dfile_t *f = (dfile_t *)handle;
    f->used = false;
}

static int ae_doom_read(void *handle, void *buf, int count) {
    if (!handle || !buf || count <= 0) return 0;
    dfile_t *f = (dfile_t *)handle;
    if (!f->used || !f->data || f->pos >= f->len) return 0;
    uint32_t rem = f->len - f->pos;
    uint32_t n = ((uint32_t)count < rem) ? (uint32_t)count : rem;
    memcpy(buf, f->data + f->pos, n);
    f->pos += n;
    return (int)n;
}

static int ae_doom_write(void *handle, const void *buf, int count) {
    (void)handle; (void)buf; (void)count;
    return 0;
}

static int ae_doom_seek(void *handle, int offset, doom_seek_t origin) {
    if (!handle) return -1;
    dfile_t *f = (dfile_t *)handle;
    int32_t np = (int32_t)f->pos;
    if (origin == DOOM_SEEK_SET) np = offset;
    else if (origin == DOOM_SEEK_CUR) np += offset;
    else if (origin == DOOM_SEEK_END) np = (int32_t)f->len + offset;
    if (np < 0) np = 0;
    if ((uint32_t)np > f->len) np = (int32_t)f->len;
    f->pos = (uint32_t)np;
    return 0;
}

static int ae_doom_tell(void *handle) {
    if (!handle) return -1;
    return (int)((dfile_t *)handle)->pos;
}

static int ae_doom_eof(void *handle) {
    if (!handle) return 1;
    dfile_t *f = (dfile_t *)handle;
    return f->pos >= f->len ? 1 : 0;
}

static void ae_doom_gettime(int *sec, int *usec) {
    uint32_t ms = (g_api && g_api->timer_get_ms) ? g_api->timer_get_ms() : 0U;
    if (sec)  *sec  = (int)(ms / 1000U);
    if (usec) *usec = (int)((ms % 1000U) * 1000U);
}

static void ae_doom_exit(int code) {
    g_exit_code = code;
    g_doom_exited = true;
    g_doom_ready = false;
    if (!g_err_msg[0] && g_alloc_fail_sz > 0) {
        char sb[20];
        g_api->k_utoa(g_alloc_fail_sz, sb, 10);
        g_api->k_strcpy(g_err_msg, "Sem RAM no heap para ");
        g_api->k_strcat(g_err_msg, sb);
        g_api->k_strcat(g_err_msg, " bytes");
    } else if (!g_err_msg[0] && g_last_log[0]) {
        g_api->k_strcpy(g_err_msg, g_last_log);
    }
    char cb[16];
    g_api->k_itoa(code, cb);
    g_api->k_strcpy(g_status, "DOOM encerrado (code=");
    g_api->k_strcat(g_status, cb);
    g_api->k_strcat(g_status, "). Clique Tentar Nov.");
    if (g_jmp_active) {
        g_jmp_active = false;
        ae_longjmp(g_exit_jmp, 1);
    }
}

static char *ae_doom_getenv(const char *var) {
    if (!var || !g_api) return NULL;
    if (g_api->k_strcmp(var, "DOOMWADDIR") == 0) return "/DOOM";
    if (g_api->k_strcmp(var, "HOME") == 0) return "/DOOM";
    return NULL;
}

static bool load_wad_from_fat32(void) {
    if (!g_api->fat32_is_mounted || !g_api->fat32_is_mounted()) {
        g_api->k_strcpy(g_status, "FAT32 nao montado! Nao foi possivel ler /DOOM/DOOM1.WAD.");
        return false;
    }
    static const char *paths[3] = { "/DOOM/DOOM1.WAD", "/DOOM/DOOM.WAD", "/DOOM1.WAD" };
    fat32_entry_t st;
    const char *found = NULL;
    for (int i = 0; i < 3; i++) {
        if (g_api->fat32_stat(paths[i], &st) && !st.is_dir && st.size >= 100000U) {
            found = paths[i];
            break;
        }
    }
    if (!found) {
        g_api->k_strcpy(g_status, "DOOM1.WAD nao encontrado em /DOOM/DOOM1.WAD!");
        return false;
    }
    uint8_t *buf = (uint8_t *)g_api->kmalloc(st.size + 16U);
    if (!buf) {
        g_api->k_strcpy(g_status, "RAM insuficiente para carregar DOOM1.WAD (4.1 MB).");
        return false;
    }
    uint32_t got = 0;
    if (!g_api->fat32_read_file(found, buf, st.size, &got) || got < 100000U) {
        g_api->kfree(buf);
        g_api->k_strcpy(g_status, "Erro ao ler DOOM1.WAD do disco FAT32.");
        return false;
    }
    g_wad_buf = buf;
    g_wad_size = got;
    return true;
}

static void init_real_doom(void) {
    g_doom_ready = false;
    g_doom_failed = false;
    g_doom_exited = false;
    g_log_cnt = 0;
    g_alloc_fail_sz = 0;
    g_err_msg[0] = '\0';
    g_last_log[0] = '\0';
    memset(g_log_lines, 0, sizeof(g_log_lines));
    memset(g_files, 0, sizeof(g_files));
    memset(g_key_ttl, 0, sizeof(g_key_ttl));

    if (!g_wad_buf && !load_wad_from_fat32()) {
        g_doom_failed = true;
        return;
    }

    doom_set_print(ae_doom_print);
    doom_set_malloc(ae_doom_malloc, ae_doom_free);
    doom_set_file_io(ae_doom_open, ae_doom_close, ae_doom_read, ae_doom_write,
                     ae_doom_seek, ae_doom_tell, ae_doom_eof);
    doom_set_gettime(ae_doom_gettime);
    doom_set_exit(ae_doom_exit);
    doom_set_getenv(ae_doom_getenv);

    doom_set_resolution(320, 200);
    doom_set_default_int("sfx_volume", 14);
    doom_set_default_int("music_volume", 12);
    doom_set_default_int("key_up", DOOM_KEY_W);
    doom_set_default_int("key_down", DOOM_KEY_S);
    doom_set_default_int("key_strafeleft", DOOM_KEY_A);
    doom_set_default_int("key_straferight", DOOM_KEY_D);
    doom_set_default_int("key_use", DOOM_KEY_E);
    doom_set_default_int("key_fire", DOOM_KEY_CTRL);

    static char arg0[] = "doom";
    static char arg1[] = "-iwad";
    static char arg2[] = "DOOM1.WAD";
    char *argv[3] = { arg0, arg1, arg2 };

    g_jmp_active = true;
    if (ae_setjmp(g_exit_jmp) == 0) {
        doom_init(3, argv, DOOM_FLAG_HIDE_MUSIC_OPTIONS);
    }
    g_jmp_active = false;

    if (g_doom_exited) {
        g_doom_failed = true;
        doom_set_lock(false);
        return;
    }
    g_doom_ready = true;
    g_last_ms = (g_api && g_api->timer_get_ms) ? g_api->timer_get_ms() : 0U;
    g_snd_ms = g_last_ms;
    g_api->k_strcpy(g_status, "DOOM 1993 | Enter=Menu | WASD+Setas | [L] Trava Mouse | Espaco/Clique=Atirar");
}

static doom_key_t map_key(uint8_t k) {
    if (k >= 'A' && k <= 'Z') k = (uint8_t)(k + 32);
    switch (k) {
        case '\n': case '\r': return DOOM_KEY_ENTER;
        case KEY_ESC:         return DOOM_KEY_ESCAPE;
        case '\t':            return DOOM_KEY_TAB;
        case '\b': case 127:  return DOOM_KEY_BACKSPACE;
        case ' ':             return DOOM_KEY_CTRL; /* Fire! */
        case 'f':             return DOOM_KEY_E;    /* Open doors */
        case 'e':             return DOOM_KEY_E;
        case KEY_UP:          return DOOM_KEY_UP_ARROW;
        case KEY_DOWN:        return DOOM_KEY_DOWN_ARROW;
        case KEY_LEFT:        return DOOM_KEY_LEFT_ARROW;
        case KEY_RIGHT:       return DOOM_KEY_RIGHT_ARROW;
        case 'q':             return DOOM_KEY_LEFT_ARROW;
        case 'w':             return DOOM_KEY_W;
        case 's':             return DOOM_KEY_S;
        case 'a':             return DOOM_KEY_A;
        case 'd':             return DOOM_KEY_D;
        case 'y':             return DOOM_KEY_Y;
        case 'n':             return DOOM_KEY_N;
        case '1': return DOOM_KEY_1; case '2': return DOOM_KEY_2;
        case '3': return DOOM_KEY_3; case '4': return DOOM_KEY_4;
        case '5': return DOOM_KEY_5; case '6': return DOOM_KEY_6;
        case '7': return DOOM_KEY_7;
        case '-': return DOOM_KEY_MINUS;
        case '=': return DOOM_KEY_EQUALS;
        default:
            if (k >= 'a' && k <= 'z') return (doom_key_t)k;
            return DOOM_KEY_UNKNOWN;
    }
}

static void draw_doom(int cx, int cy, int cw, int ch) {
    g_vx = cx; g_vy = cy; g_vw = cw; g_vh = ch > 28 ? (ch - 28) : ch;
    if (g_api && g_api->mouse_is_pointer_lock) {
        g_ptr_lock = g_api->mouse_is_pointer_lock();
    }
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(8, 10, 14));
    if (g_doom_ready) {
        const uint8_t *fb = doom_get_framebuffer(4);
        if (fb && g_api->gfx_blit_rgba32_2x) {
            int ox = cx + (cw - 640) / 2;
            int oy = cy;
            if (ox < cx) ox = cx;
            g_api->gfx_blit_rgba32_2x(ox, oy, fb, 320, 200);
        }
    } else {
        g_api->gfx_draw_text_bold(cx + 24, cy + 36, "DOOM (id Software - PureDOOM)", RGB(239, 68, 68));
        g_api->gfx_draw_text(cx + 24, cy + 62, g_status, RGB(250, 204, 21));
        if (g_err_msg[0]) {
            g_api->gfx_draw_text_bold(cx + 24, cy + 84, g_err_msg, RGB(248, 113, 113));
        }
        for (int i = 0; i < g_log_cnt; i++) {
            g_api->gfx_draw_text(cx + 24, cy + 110 + i * 16, g_log_lines[i], RGB(148, 163, 184));
        }
        if (g_api->kheap_get_stats) {
            kheap_stats_t hs;
            g_api->kheap_get_stats(&hs);
            char diag[96], nb[16];
            g_api->k_strcpy(diag, "Diag: WAD=");
            g_api->k_utoa(g_wad_size, nb, 10); g_api->k_strcat(diag, nb);
            g_api->k_strcat(diag, "B | Heap livre=");
            g_api->k_utoa(hs.free_bytes / (1024U * 1024U), nb, 10); g_api->k_strcat(diag, nb);
            g_api->k_strcat(diag, "MB/");
            g_api->k_utoa(hs.total_bytes / (1024U * 1024U), nb, 10); g_api->k_strcat(diag, nb);
            g_api->k_strcat(diag, "MB");
            g_api->gfx_draw_text(cx + 24, cy + 246, diag, RGB(100, 116, 139));
        }
        g_api->gfx_fill_rounded_rect(cx + 24, cy + 272, 130, 30, 4, RGB(220, 38, 38));
        g_api->gfx_draw_text_bold(cx + 46, cy + 280, "Tentar Nov.", RGB(255, 255, 255));
    }
    int hy = cy + ch - 28;
    g_api->gfx_fill_rect(cx, hy, cw, 28, RGB(20, 24, 34));
    g_api->gfx_line(cx, hy, cx + cw, hy, RGB(220, 38, 38));
    g_api->gfx_draw_text(cx + 10, hy + 7,
                         g_doom_ready ? g_status : (g_err_msg[0] ? g_err_msg : g_last_log),
                         RGB(226, 232, 240));
    if (g_doom_ready) {
        g_api->gfx_fill_rounded_rect(cx + cw - 110, hy + 4, 102, 20, 4,
                                     g_ptr_lock ? RGB(22, 163, 74) : RGB(51, 65, 85));
        g_api->gfx_draw_text_bold(cx + cw - 102, hy + 7,
                                  g_ptr_lock ? "Lock:ON [L]" : "Travar [L]", RGB(255, 255, 255));
    }
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    if (!g_inited) {
        g_inited = true;
    }

    switch (op) {
        case AEX_OP_INIT:
            g_inited = true;
            return 1;

        case AEX_OP_DRAW:
            if (g_boot_stage == 0) {
                g_api->k_strcpy(g_status, "Carregando /DOOM/DOOM1.WAD (aguarde)...");
                g_boot_stage = 1;
            }
            draw_doom(a, b, c, d);
            return 1;

        case AEX_OP_MOUSE: {
            const mouse_state_t *ms = (const mouse_state_t *)ptr;
            if (!ms) return 0;
            g_vx = a; g_vy = b; g_vw = c; g_vh = d > 28 ? (d - 28) : d;
            if (!g_doom_ready) {
                if (ms->left_pressed && ms->x >= a + 24 && ms->x < a + 154 && ms->y >= b + 272 && ms->y < b + 302) {
                    init_real_doom();
                    return 1;
                }
                return 0;
            }
            int hy = b + d - 28;
            if (ms->left_pressed && ms->y >= hy && ms->x >= a + c - 110) {
                doom_set_lock(!g_ptr_lock);
                return 1;
            }
            if (g_api->mouse_is_pointer_lock) g_ptr_lock = g_api->mouse_is_pointer_lock();
            if (!g_ptr_lock && ms->left_pressed && ms->y < hy) {
                doom_set_lock(true);
            }
            if (ms->locked || g_ptr_lock) {
                if (ms->dx != 0) doom_mouse_move(ms->dx * 5, 0);
            } else {
                if (g_last_mx >= 0 && ms->left_down) {
                    int dx = ms->x - g_last_mx;
                    if (dx != 0) doom_mouse_move(dx * 6, 0);
                }
                g_last_mx = ms->x;
            }
            if (ms->left_pressed && ms->y < hy) {
                doom_button_down(DOOM_LEFT_BUTTON);
                g_mouse_fire_ttl = 4;
                return 1;
            }
            return 0;
        }

        case AEX_OP_KEY: {
            if (!g_doom_ready) return 0;
            uint8_t k = (uint8_t)a;
            if (k == 'l' || k == 'L') {
                doom_set_lock(!g_ptr_lock);
                return 1;
            }
            doom_key_t dk = map_key(k);
            if (dk == DOOM_KEY_UNKNOWN) return 0;
            int idx = ((int)dk) & 255;
            if (g_key_ttl[idx] == 0) doom_key_down(dk);
            g_key_ttl[idx] = 6;
            return 1;
        }

        case AEX_OP_TICK: {
            if (g_boot_stage == 1 && !g_doom_ready && !g_doom_failed && !g_doom_exited) {
                g_boot_stage = 2;
                init_real_doom();
                return 1;
            }
            if (!g_doom_ready) return 0;
            uint32_t now = (uint32_t)a;
            /* Completion-based cooldown prevents 100% CPU lockup if a frame takes >34ms */
            if ((now - g_last_ms) < 34U) return 0;
            for (int i = 0; i < 256; i++) {
                if (g_key_ttl[i] > 0) {
                    g_key_ttl[i]--;
                    if (g_key_ttl[i] == 0) doom_key_up((doom_key_t)i);
                }
            }
            if (g_mouse_fire_ttl > 0) {
                g_mouse_fire_ttl--;
                if (g_mouse_fire_ttl == 0) doom_button_up(DOOM_LEFT_BUTTON);
            }
            doom_update();
            uint32_t after = (g_api && g_api->timer_get_ms) ? g_api->timer_get_ms() : now;
            if (g_api->hda_mix_pcm_11k) {
                if ((after - g_snd_ms) > 138U) g_snd_ms = after - 46U;
                int chunks = 0;
                while ((after - g_snd_ms) >= 46U && chunks < 2) {
                    g_snd_ms += 46U;
                    const short *sb = doom_get_sound_buffer();
                    if (sb) g_api->hda_mix_pcm_11k((const int16_t *)sb, 512U);
                    chunks++;
                }
            }
            g_last_ms = after;
            return 1;
        }

        default: return 0;
    }
}
