/*
 * Aether-x86 OS v3.14 - Dynamic .AEX Program Loader & BIOS APKG Bundle Support
 * Loads external programs from FAT32 (/APPS) or boot-time BIOS APKG RAM bundle
 * into isolated 4KB-paged RAM slots mapped at 0x10000000, with re-entrant
 * slot restoration so .AEX apps can safely call kernel/gui APIs back.
 */
#include "aex_loader.h"
#include "aex_abi.h"
#include "paging.h"
#include "kheap.h"
#include "fat32.h"
#include "disk.h"
#include "ata.h"
#include "ramfs.h"
#include "gfx.h"
#include "hda.h"
#include "keyboard.h"
#include "mouse.h"
#include "timer.h"
#include "cpu.h"
#include "c700_drv.h"
#include "sched.h"
#include "power.h"
#include "net.h"
#include "http_codec.h"
#include "tls.h"
#include "updater.h"
#include "gui.h"
#include "vga.h"
#include "string.h"

#define AEX_MAX_SLOTS 16

typedef struct {
    bool         used;
    char         name[16];
    char         title[32];
    char         source[20];
    uint16_t     win_w;
    uint16_t     win_h;
    uint32_t     file_size;
    uint32_t     map_size;
    uint8_t     *raw_alloc;
    uint32_t     phys_base;
    aex_entry_fn entry;
} aex_slot_t;

static aex_slot_t  g_slots[AEX_MAX_SLOTS];
static int         g_active_slot = -1;
static uint8_t    *g_apkg_buf    = NULL;
static uint32_t    g_apkg_len    = 0;
static int         g_apkg_cnt    = 0;
static char        g_status[72]  = "Carregador .AEX pronto.";

static const aex_api_t g_aex_api = {
    .abi_ver                      = AEX_ABI_VER,
    .gfx_width                    = gfx_width,
    .gfx_height                   = gfx_height,
    .gfx_set_clip                 = gfx_set_clip,
    .gfx_reset_clip               = gfx_reset_clip,
    .gfx_putpixel                 = gfx_putpixel,
    .gfx_fill_rect                = gfx_fill_rect,
    .gfx_rect                     = gfx_rect,
    .gfx_fill_grad_v              = gfx_fill_grad_v,
    .gfx_fill_grad_v_alpha        = gfx_fill_grad_v_alpha,
    .gfx_fill_circle              = gfx_fill_circle,
    .gfx_fill_rounded_rect        = gfx_fill_rounded_rect,
    .gfx_line                     = gfx_line,
    .gfx_draw_text                = gfx_draw_text,
    .gfx_draw_text_bold           = gfx_draw_text_bold,
    .gfx_draw_text_scale          = gfx_draw_text_scale,
    .gfx_font_style_name          = gfx_font_style_name,
    .gfx_get_font_style           = gfx_get_font_style,
    .gfx_set_font_style           = gfx_set_font_style,

    .k_strlen                     = k_strlen,
    .k_strcpy                     = k_strcpy,
    .k_strncpy                    = k_strncpy,
    .k_strcat                     = k_strcat,
    .k_strcmp                     = k_strcmp,
    .k_strcasecmp                 = k_strcasecmp,
    .k_strncmp                    = k_strncmp,
    .k_strchr                     = k_strchr,
    .k_strstr                     = k_strstr,
    .k_trim                       = k_trim,
    .k_tolower                    = k_tolower,
    .k_isspace                    = k_isspace,
    .k_isdigit                    = k_isdigit,
    .k_isalpha                    = k_isalpha,
    .k_isprint                    = k_isprint,
    .k_atoi                       = k_atoi,
    .k_itoa                       = k_itoa,
    .k_utoa                       = k_utoa,
    .k_format_ip                  = k_format_ip,

    .kmalloc                      = kmalloc,
    .kzalloc                      = kzalloc,
    .kfree                        = kfree,
    .kheap_check_integrity        = kheap_check_integrity,
    .kheap_get_stats              = kheap_get_stats,

    .timer_get_ticks              = timer_get_ticks,
    .timer_get_ms                 = timer_get_ms,
    .timer_get_seconds            = timer_get_seconds,
    .rtc_read                     = rtc_read,
    .mouse_peek_state             = mouse_peek_state,
    .mouse_get_sensitivity_tenths = mouse_get_sensitivity_tenths,
    .mouse_set_sensitivity_tenths = mouse_set_sensitivity_tenths,
    .kbd_get_keymap               = kbd_get_keymap,
    .kbd_set_keymap               = kbd_set_keymap,

    .hda_play_sfx                 = hda_play_sfx,
    .hda_play_track               = hda_play_track,
    .hda_stop                     = hda_stop,
    .hda_play_test_tone           = hda_play_test_tone,
    .hda_get_mode                 = hda_get_mode,
    .hda_get_mode_name            = hda_get_mode_name,
    .hda_get_status               = hda_get_status,
    .hda_get_volume               = hda_get_volume,
    .hda_is_muted                 = hda_is_muted,
    .hda_is_playing               = hda_is_playing,
    .hda_is_running               = hda_is_running,
    .hda_set_mode                 = hda_set_mode,
    .hda_set_mute                 = hda_set_mute,
    .hda_set_volume               = hda_set_volume,

    .ata_drive_count              = ata_drive_count,
    .ata_read_sectors             = ata_read_sectors,
    .atapi_drive_count            = atapi_drive_count,
    .atapi_eject                  = atapi_eject,
    .disk_count                   = disk_count,
    .disk_get                     = disk_get,
    .disk_can_write               = disk_can_write,
    .disk_needs_confirmation      = disk_needs_confirmation,
    .disk_confirm_internal_write  = disk_confirm_internal_write,
    .fat32_is_mounted             = fat32_is_mounted,
    .fat32_getcwd                 = fat32_getcwd,
    .fat32_chdir                  = fat32_chdir,
    .fat32_list                   = fat32_list,
    .fat32_stat                   = fat32_stat,
    .fat32_read_file              = fat32_read_file,
    .fat32_write_file             = fat32_write_file,
    .fat32_delete                 = fat32_delete,
    .fat32_mkdir                  = fat32_mkdir,
    .fat32_rmdir                  = fat32_rmdir,
    .fat32_get_vol_info           = fat32_get_vol_info,
    .fat32_get_last_err           = fat32_get_last_err,
    .ramfs_find                   = ramfs_find,
    .ramfs_get                    = ramfs_get,
    .ramfs_write                  = ramfs_write,
    .ramfs_delete                 = ramfs_delete,

    .cpu_get_info                 = cpu_get_info,
    .c700_get_hw                  = c700_get_hw,
    .c700_refresh                 = c700_refresh,
    .c700_get_backlight           = c700_get_backlight,
    .c700_set_backlight           = c700_set_backlight,
    .paging_get_mapped_pages      = paging_get_mapped_pages,
    .paging_get_pt_used           = paging_get_pt_used,
    .sched_get_count              = sched_get_count,
    .sched_get_info               = sched_get_info,
    .sched_get_total_switches     = sched_get_total_switches,
    .power_get_hlt_count          = power_get_hlt_count,
    .power_reboot                 = power_reboot,
    .power_shutdown               = power_shutdown,

    .net_link_up                  = net_link_up,
    .net_get_config               = net_get_config,
    .net_dhcp_discover            = net_dhcp_discover,
    .net_try_usb_tether           = net_try_usb_tether,
    .net_tcp_probe_port           = net_tcp_probe_port,
    .net_http_download            = net_http_download,
    .http_parse_headers           = http_parse_headers,
    .http_resolve_url             = http_resolve_url,
    .tls_get_last_info            = tls_get_last_info,
    .updater_get_last             = updater_get_last,
    .updater_get_disk_status_msg  = updater_get_disk_status_msg,
    .updater_run                  = updater_run,
    .updater_set_url              = updater_set_url,

    .gui_open_app                 = gui_open_app,
    .gui_list_open_wins           = gui_list_open_wins,
    .gui_focus_win_idx            = gui_focus_win_idx,
    .gui_close_win_idx            = gui_close_win_idx,
    .gui_get_wallpaper_theme      = gui_get_wallpaper_theme,
    .gui_set_wallpaper_theme      = gui_set_wallpaper_theme,

    .net_dns_resolve              = net_dns_resolve,
    .net_tcp_open                 = net_tcp_open,
    .net_tcp_send                 = net_tcp_send,
    .net_tcp_recv                 = net_tcp_recv,
    .net_tcp_close_conn           = net_tcp_close_conn,
    .net_tcp_is_open              = net_tcp_is_open,
    .net_poll                     = net_poll,
    .net_get_last_tcp_err         = net_get_last_tcp_err,
};

static uint32_t align_up_4k(uint32_t v) {
    return (v + 0xFFFU) & ~0xFFFU;
}

static void upper_name(const char *src, char *dst, int cap) {
    int i = 0;
    while (src[i] && i + 1 < cap) {
        char c = src[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        dst[i++] = c;
    }
    dst[i] = '\0';
}

static int find_slot(const char *uname) {
    for (int i = 0; i < AEX_MAX_SLOTS; i++) {
        if (g_slots[i].used && k_strcmp(g_slots[i].name, uname) == 0) return i;
    }
    return -1;
}

static bool activate_slot(int idx) {
    if (idx < 0 || idx >= AEX_MAX_SLOTS || !g_slots[idx].used) return false;
    if (g_active_slot == idx) return true;
    if (!paging_map_range(AEX_LOAD_VADDR, g_slots[idx].phys_base,
                          g_slots[idx].map_size, PAGE_PRESENT | PAGE_RW)) {
        return false;
    }
    g_active_slot = idx;
    return true;
}

void aex_loader_init(void) {
    memset(g_slots, 0, sizeof(g_slots));
    g_active_slot = -1;
    g_apkg_buf = NULL;
    g_apkg_len = 0;
    g_apkg_cnt = 0;

    const apkg_hdr_t *boot_hdr = (const apkg_hdr_t *)(uintptr_t)APKG_BOOT_ADDR;
    if (boot_hdr->magic == APKG_MAGIC &&
        boot_hdr->total_bytes >= sizeof(apkg_hdr_t) &&
        boot_hdr->total_bytes <= APKG_MAX_BYTES &&
        boot_hdr->count <= APKG_MAX_ENTRIES) {
        uint8_t *copy = (uint8_t *)kmalloc(boot_hdr->total_bytes);
        if (copy) {
            memcpy(copy, boot_hdr, boot_hdr->total_bytes);
            g_apkg_buf = copy;
            g_apkg_len = boot_hdr->total_bytes;
            g_apkg_cnt = (int)boot_hdr->count;
            k_strcpy(g_status, "Pacote APKG carregado na RAM via BIOS.");
            return;
        }
    }
    k_strcpy(g_status, "Sem pacote APKG boot; usando FAT32 /APPS.");
}

static const uint8_t *find_in_apkg(const char *uname, uint32_t *out_size) {
    if (!g_apkg_buf || g_apkg_len < sizeof(apkg_hdr_t)) return NULL;
    const apkg_hdr_t *hdr = (const apkg_hdr_t *)g_apkg_buf;
    if (hdr->magic != APKG_MAGIC) return NULL;
    uint32_t cnt = hdr->count;
    if (cnt > APKG_MAX_ENTRIES) cnt = APKG_MAX_ENTRIES;
    for (uint32_t i = 0; i < cnt; i++) {
        const apkg_entry_t *e = &hdr->entries[i];
        if (k_strcmp(e->name, uname) == 0 &&
            e->size >= sizeof(aex_hdr_t) &&
            e->offset <= g_apkg_len &&
            e->size <= g_apkg_len - e->offset) {
            *out_size = e->size;
            return g_apkg_buf + e->offset;
        }
    }
    return NULL;
}

bool aex_ensure_loaded(const char *name) {
    char uname[16];
    upper_name(name, uname, sizeof(uname));
    if (!uname[0]) return false;

    int existing = find_slot(uname);
    if (existing >= 0) return true;

    int free_idx = -1;
    for (int i = 0; i < AEX_MAX_SLOTS; i++) {
        if (!g_slots[i].used) { free_idx = i; break; }
    }
    if (free_idx < 0) return false;

    /* Source 1: FAT32 /APPS/<NAME> */
    uint8_t *tmp_read = NULL;
    const uint8_t *src_bytes = NULL;
    uint32_t src_len = 0;
    char src_label[20];
    k_strcpy(src_label, "NONE");

    if (fat32_is_mounted()) {
        char fpath[32];
        k_strcpy(fpath, "/APPS/");
        k_strcpy(fpath + 6, uname);
        uint32_t cap = 262144U;
        tmp_read = (uint8_t *)kmalloc(cap);
        if (tmp_read) {
            uint32_t got = 0;
            if (fat32_read_file(fpath, tmp_read, cap, &got) && got >= sizeof(aex_hdr_t)) {
                src_bytes = tmp_read;
                src_len   = got;
                k_strcpy(src_label, "FAT32 /APPS");
            }
        }
    }

    /* Source 2: Boot-time BIOS pendrive APKG RAM bundle */
    if (!src_bytes) {
        src_bytes = find_in_apkg(uname, &src_len);
        if (src_bytes) k_strcpy(src_label, "BIOS Pendrive APKG");
    }

    if (!src_bytes || src_len < sizeof(aex_hdr_t)) {
        if (tmp_read) kfree(tmp_read);
        k_strcpy(g_status, "Arquivo .AEX nao encontrado em /APPS ou APKG.");
        return false;
    }

    const aex_hdr_t *hdr = (const aex_hdr_t *)src_bytes;
    if (hdr->magic != AEX_MAGIC || hdr->abi_ver != AEX_ABI_VER ||
        hdr->load_vaddr != AEX_LOAD_VADDR ||
        hdr->entry_vaddr < AEX_LOAD_VADDR ||
        hdr->entry_vaddr >= AEX_LOAD_VADDR + src_len) {
        if (tmp_read) kfree(tmp_read);
        k_strcpy(g_status, "Cabecalho .AEX invalido ou versao ABI incompativel.");
        return false;
    }

    uint32_t bss_need = hdr->bss_size < AEX_BSS_PAD ? AEX_BSS_PAD : hdr->bss_size;
    uint32_t map_sz = align_up_4k(src_len + bss_need);
    uint8_t *raw = (uint8_t *)kmalloc(map_sz + 4096U);
    if (!raw) {
        if (tmp_read) kfree(tmp_read);
        k_strcpy(g_status, "Sem RAM disponivel para carregar .AEX.");
        return false;
    }

    uint32_t phys = align_up_4k((uint32_t)(uintptr_t)raw);
    uint8_t *dst  = (uint8_t *)(uintptr_t)phys;
    memcpy(dst, src_bytes, src_len);
    if (map_sz > src_len) memset(dst + src_len, 0, map_sz - src_len);

    if (tmp_read) kfree(tmp_read);

    aex_slot_t *s = &g_slots[free_idx];
    memset(s, 0, sizeof(*s));
    s->used      = true;
    k_strcpy(s->name, uname);
    k_strcpy(s->title, hdr->title[0] ? hdr->title : uname);
    k_strcpy(s->source, src_label);
    s->win_w     = hdr->win_w ? hdr->win_w : 320;
    s->win_h     = hdr->win_h ? hdr->win_h : 240;
    s->file_size = src_len;
    s->map_size  = map_sz;
    s->raw_alloc = raw;
    s->phys_base = phys;
    s->entry     = (aex_entry_fn)(uintptr_t)hdr->entry_vaddr;

    int prev_slot = g_active_slot;
    if (!activate_slot(free_idx)) {
        kfree(raw);
        memset(s, 0, sizeof(*s));
        k_strcpy(g_status, "Falha ao mapear pagina virtual 0x10000000.");
        return false;
    }

    s->entry(&g_aex_api, AEX_OP_INIT, 0, 0, 0, 0, NULL);
    if (prev_slot >= 0 && prev_slot != g_active_slot) activate_slot(prev_slot);

    k_strcpy(g_status, "Carregado externamente: ");
    int sl = (int)k_strlen(g_status);
    k_strcpy(g_status + sl, uname);
    return true;
}

static int prepare_slot(const char *name, int *out_prev) {
    char uname[16];
    upper_name(name, uname, sizeof(uname));
    if (!aex_ensure_loaded(uname)) return -1;
    int idx = find_slot(uname);
    if (idx < 0) return -1;
    *out_prev = g_active_slot;
    if (!activate_slot(idx)) return -1;
    return idx;
}

static void restore_slot(int prev) {
    if (prev >= 0 && prev != g_active_slot) activate_slot(prev);
}

bool aex_get_meta(const char *name, char *title, int *w, int *h) {
    char uname[16];
    upper_name(name, uname, sizeof(uname));
    if (!aex_ensure_loaded(uname)) return false;
    int idx = find_slot(uname);
    if (idx < 0) return false;
    if (title) k_strcpy(title, g_slots[idx].title);
    if (w) *w = g_slots[idx].win_w;
    if (h) *h = g_slots[idx].win_h;
    return true;
}

bool aex_draw(const char *name, int cx, int cy, int cw, int ch) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) {
        gfx_fill_rect(cx, cy, cw, ch, RGB(248, 250, 252));
        gfx_draw_text_bold(cx + 14, cy + 20, "Erro ao carregar programa externo:", RGB(185, 28, 28));
        gfx_draw_text(cx + 14, cy + 44, name, RGB(15, 23, 42));
        gfx_draw_text(cx + 14, cy + 68, g_status, RGB(71, 85, 105));
        return false;
    }
    g_slots[idx].entry(&g_aex_api, AEX_OP_DRAW, cx, cy, cw, ch, NULL);
    restore_slot(prev);
    return true;
}

bool aex_mouse(const char *name, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_MOUSE, cx, cy, cw, ch, ms);
    restore_slot(prev);
    return r != 0;
}

bool aex_key(const char *name, uint8_t key) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_KEY, (int)key, 0, 0, 0, NULL);
    restore_slot(prev);
    return r != 0;
}

bool aex_tick(const char *name, uint32_t now_ms) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_TICK, (int)now_ms, 0, 0, 0, NULL);
    restore_slot(prev);
    return r != 0;
}

bool aex_press_label(const char *name, const char *lbl) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_LABEL, 0, 0, 0, 0, lbl);
    restore_slot(prev);
    return r != 0;
}

bool aex_sub_meta(const char *name, int id, char *title, int *w, int *h) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    aex_call_t call;
    memset(&call, 0, sizeof(call));
    call.id      = id;
    call.out_ptr = title;
    call.out_w   = w;
    call.out_h   = h;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_META, id, 0, 0, 0, &call);
    restore_slot(prev);
    return r != 0;
}

bool aex_sub_open(const char *name, int id, const void *arg) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    aex_call_t call;
    memset(&call, 0, sizeof(call));
    call.id  = id;
    call.ptr = arg;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_OPEN, id, 0, 0, 0, &call);
    restore_slot(prev);
    return r != 0;
}

bool aex_sub_draw(const char *name, int id, int cx, int cy, int cw, int ch, int flags) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) {
        gfx_fill_rect(cx, cy, cw, ch, RGB(248, 250, 252));
        gfx_draw_text_bold(cx + 14, cy + 20, "Erro ao carregar modulo .AEX:", RGB(185, 28, 28));
        gfx_draw_text(cx + 14, cy + 44, name, RGB(15, 23, 42));
        gfx_draw_text(cx + 14, cy + 68, g_status, RGB(71, 85, 105));
        return false;
    }
    aex_call_t call;
    memset(&call, 0, sizeof(call));
    call.id = id;
    call.a  = flags;
    g_slots[idx].entry(&g_aex_api, AEX_OP_DRAW, cx, cy, cw, ch, &call);
    restore_slot(prev);
    return true;
}

bool aex_sub_mouse(const char *name, int id, int cx, int cy, int cw, int ch,
                   const mouse_state_t *ms, cursor_style_t *out_cursor) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    aex_call_t call;
    memset(&call, 0, sizeof(call));
    call.id      = id;
    call.ptr     = ms;
    call.out_ptr = out_cursor;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_MOUSE, cx, cy, cw, ch, &call);
    restore_slot(prev);
    return r != 0;
}

bool aex_sub_key(const char *name, int id, uint8_t key) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    aex_call_t call;
    memset(&call, 0, sizeof(call));
    call.id = id;
    call.a  = (int)key;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_KEY, (int)key, id, 0, 0, &call);
    restore_slot(prev);
    return r != 0;
}

bool aex_sub_tick(const char *name, int id, uint32_t now_ms) {
    int prev = -1;
    int idx = prepare_slot(name, &prev);
    if (idx < 0) return false;
    aex_call_t call;
    memset(&call, 0, sizeof(call));
    call.id = id;
    call.a  = (int)now_ms;
    int r = g_slots[idx].entry(&g_aex_api, AEX_OP_TICK, (int)now_ms, id, 0, 0, &call);
    restore_slot(prev);
    return r != 0;
}

int aex_loaded_count(void) {
    int c = 0;
    for (int i = 0; i < AEX_MAX_SLOTS; i++) if (g_slots[i].used) c++;
    return c;
}

int aex_bundle_count(void) {
    return g_apkg_cnt;
}

const char *aex_get_status_msg(void) {
    return g_status;
}

void aex_print_status(void) {
    vga_puts_color("=== CARREGADOR EXTERNO .AEX (FORA DO KERNEL) ===\n", VGA_LIGHT_CYAN);
    vga_puts("Status: "); vga_puts(g_status); vga_putc('\n');
    vga_puts("Pacote APKG (BIOS Boot): "); vga_print_dec((uint32_t)g_apkg_cnt);
    vga_puts(" programas ("); vga_print_dec(g_apkg_len); vga_puts(" bytes)\n");

    if (g_apkg_buf && g_apkg_cnt > 0) {
        const apkg_hdr_t *hdr = (const apkg_hdr_t *)g_apkg_buf;
        for (int i = 0; i < g_apkg_cnt && i < APKG_MAX_ENTRIES; i++) {
            vga_puts("  [APKG] "); vga_puts(hdr->entries[i].name);
            vga_puts(" ("); vga_print_dec(hdr->entries[i].size); vga_puts(" B)\n");
        }
    }

    int lc = aex_loaded_count();
    vga_puts("Programas ativos mapeados em 0x10000000: "); vga_print_dec((uint32_t)lc); vga_putc('\n');
    for (int i = 0; i < AEX_MAX_SLOTS; i++) {
        if (!g_slots[i].used) continue;
        vga_puts("  [RAM] "); vga_puts(g_slots[i].name);
        vga_puts(" -> "); vga_puts(g_slots[i].source);
        vga_puts(" (phys 0x"); vga_print_hex(g_slots[i].phys_base, 8);
        vga_puts(", "); vga_print_dec(g_slots[i].file_size); vga_puts(" B)\n");
    }
}
