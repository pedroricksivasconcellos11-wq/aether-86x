/*
 * Aether-x86 OS v3.14 - External Program Binary ABI (.AEX) & Boot Package (APKG)
 * Allows programs to live outside kernel.bin (on FAT32 /APPS or BIOS boot bundle)
 * and execute dynamically in high RAM mapped via 4KB paging at 0x10000000.
 */
#ifndef AETHER_AEX_ABI_H
#define AETHER_AEX_ABI_H

#include "types.h"
#include "gfx.h"
#include "mouse.h"
#include "fat32.h"
#include "disk.h"
#include "ata.h"
#include "ramfs.h"
#include "net.h"
#include "http_codec.h"
#include "tls.h"
#include "updater.h"
#include "c700_drv.h"
#include "sched.h"
#include "timer.h"
#include "cpu.h"
#include "kheap.h"
#include "hda.h"
#include "usb_net.h"
#include "gui.h"

#define AEX_MAGIC        0x31584541U /* "AEX1" */
#define AEX_ABI_VER      2U
#define AEX_LOAD_VADDR   0x10000000U /* 256 MB virtual slot for active .AEX app */
#define AEX_BSS_PAD      0x00010000U /* 64 KB zero-cleared .bss/stack headroom */

#define APKG_MAGIC       0x474B5041U /* "APKG" */
#define APKG_BOOT_LBA    1600U        /* LBA 800..1823 (up to 512 KB before VBE LBA 1900) */
#define APKG_BOOT_ADDR   0x00880000U /* 8.5 MB physical staging (below PageDir 0x00900000) */
#define APKG_MAX_BYTES   0x00080000U /* 512 KB cap for BIOS boot bundle */
#define APKG_MAX_ENTRIES 32
#define APKG_FLAG_DEFLATE 1U

typedef struct __attribute__((packed)) {
    uint32_t magic;       /* AEX_MAGIC */
    uint16_t abi_ver;     /* AEX_ABI_VER */
    uint16_t flags;       /* 0 */
    uint32_t load_vaddr;  /* AEX_LOAD_VADDR */
    uint32_t entry_vaddr; /* Entry function VA */
    uint32_t file_size;   /* Total bytes in .AEX file (hdr + code + rodata + data) */
    uint32_t bss_size;    /* Zero-filled bytes after file_size */
    uint16_t win_w;       /* Preferred window width */
    uint16_t win_h;       /* Preferred window height */
    char     title[32];   /* Window title */
    uint32_t reserved[2];
} aex_hdr_t;

typedef struct __attribute__((packed)) {
    char     name[16];    /* Uppercase 8.3 name e.g. "CALC.AEX" */
    uint32_t offset;      /* Byte offset from start of APKG buffer */
    uint32_t size;        /* Uncompressed byte length of .AEX payload */
    uint32_t comp_size;   /* Compressed byte length when APKG_FLAG_DEFLATE is set */
    uint32_t flags;       /* APKG_FLAG_* bitmask */
} apkg_entry_t;

typedef struct __attribute__((packed)) {
    uint32_t     magic;       /* APKG_MAGIC */
    uint32_t     count;       /* Number of entries <= APKG_MAX_ENTRIES */
    uint32_t     total_bytes; /* Total byte length of APKG buffer */
    uint32_t     reserved;
    apkg_entry_t entries[APKG_MAX_ENTRIES];
} apkg_hdr_t;

typedef mouse_state_t aex_mouse_t;

typedef struct {
    int         id;
    int         a, b, c, d;
    const void *ptr;
    void       *out_ptr;
    int        *out_w;
    int        *out_h;
} aex_call_t;

typedef struct {
    uint32_t abi_ver;

    /* Graphics */
    int         (*gfx_width)(void);
    int         (*gfx_height)(void);
    void        (*gfx_set_clip)(int x, int y, int w, int h);
    void        (*gfx_reset_clip)(void);
    void        (*gfx_putpixel)(int x, int y, uint32_t rgb);
    void        (*gfx_fill_rect)(int x, int y, int w, int h, uint32_t color);
    void        (*gfx_rect)(int x, int y, int w, int h, uint32_t color);
    void        (*gfx_fill_grad_v)(int x, int y, int w, int h, uint32_t c1, uint32_t c2);
    void        (*gfx_fill_grad_v_alpha)(int x, int y, int w, int h, uint32_t c1, uint32_t c2, uint8_t alpha);
    void        (*gfx_fill_circle)(int cx, int cy, int r, uint32_t color);
    void        (*gfx_fill_rounded_rect)(int x, int y, int w, int h, int r, uint32_t color);
    void        (*gfx_line)(int x0, int y0, int x1, int y1, uint32_t color);
    void        (*gfx_draw_text)(int x, int y, const char *s, uint32_t color);
    void        (*gfx_draw_text_bold)(int x, int y, const char *s, uint32_t color);
    void        (*gfx_draw_text_scale)(int x, int y, const char *s, uint32_t color, int scale);
    const char *(*gfx_font_style_name)(int style);
    int         (*gfx_get_font_style)(void);
    void        (*gfx_set_font_style)(int style);

    /* Strings & Memory */
    size_t      (*k_strlen)(const char *s);
    char       *(*k_strcpy)(char *dst, const char *src);
    char       *(*k_strncpy)(char *dst, const char *src, size_t n);
    char       *(*k_strcat)(char *dst, const char *src);
    int         (*k_strcmp)(const char *a, const char *b);
    int         (*k_strcasecmp)(const char *a, const char *b);
    int         (*k_strncmp)(const char *a, const char *b, size_t n);
    const char *(*k_strchr)(const char *s, char c);
    const char *(*k_strstr)(const char *hay, const char *needle);
    char       *(*k_trim)(char *s);
    char        (*k_tolower)(char c);
    int         (*k_isspace)(char c);
    int         (*k_isdigit)(char c);
    int         (*k_isalpha)(char c);
    int         (*k_isprint)(char c);
    int32_t     (*k_atoi)(const char *s);
    void        (*k_itoa)(int32_t val, char *buf);
    void        (*k_utoa)(uint32_t val, char *buf, int base);
    void        (*k_format_ip)(uint32_t ip, char *buf);

    /* Kernel Heap */
    void       *(*kmalloc)(size_t sz);
    void       *(*kzalloc)(size_t sz);
    void        (*kfree)(void *p);
    bool        (*kheap_check_integrity)(void);
    void        (*kheap_get_stats)(kheap_stats_t *out);

    /* Timers & Input */
    uint32_t    (*timer_get_ticks)(void);
    uint32_t    (*timer_get_ms)(void);
    uint32_t    (*timer_get_seconds)(void);
    void        (*rtc_read)(rtc_time_t *out);
    void        (*mouse_peek_state)(mouse_state_t *out);
    int         (*mouse_get_sensitivity_tenths)(void);
    void        (*mouse_set_sensitivity_tenths)(int tenths);
    const char *(*kbd_get_keymap)(void);
    void        (*kbd_set_keymap)(const char *name);

    /* Audio (Intel HDA / PC Speaker) */
    void         (*hda_play_sfx)(uint32_t freq_hz, uint32_t ms);
    void         (*hda_play_track)(int track_idx);
    void         (*hda_stop)(void);
    void         (*hda_play_test_tone)(void);
    audio_mode_t (*hda_get_mode)(void);
    const char  *(*hda_get_mode_name)(void);
    const char  *(*hda_get_status)(void);
    int          (*hda_get_volume)(void);
    bool         (*hda_is_muted)(void);
    bool         (*hda_is_playing)(void);
    bool         (*hda_is_running)(void);
    void         (*hda_set_mode)(audio_mode_t mode);
    void         (*hda_set_mute)(bool mute);
    void         (*hda_set_volume)(int pct);

    /* Storage & Filesystems (ATA, Disk, FAT32, RAMFS) */
    int              (*ata_drive_count)(void);
    bool             (*ata_read_sectors)(int idx, uint32_t lba, uint8_t count, void *buf);
    int              (*atapi_drive_count)(void);
    bool             (*atapi_eject)(int idx);
    int              (*disk_count)(void);
    const disk_dev_t *(*disk_get)(int idx);
    bool             (*disk_can_write)(int idx);
    bool             (*disk_needs_confirmation)(int idx);
    void             (*disk_confirm_internal_write)(int idx, bool allow);
    bool             (*fat32_is_mounted)(void);
    const char      *(*fat32_getcwd)(void);
    bool             (*fat32_chdir)(const char *path);
    int              (*fat32_list)(const char *path, fat32_entry_t *out, int max_entries);
    bool             (*fat32_stat)(const char *path, fat32_entry_t *out);
    bool             (*fat32_read_file)(const char *path, void *buf, uint32_t max_bytes, uint32_t *out_bytes);
    bool             (*fat32_write_file)(const char *path, const void *data, uint32_t size);
    bool             (*fat32_delete)(const char *path);
    bool             (*fat32_mkdir)(const char *path);
    bool             (*fat32_rmdir)(const char *path);
    void             (*fat32_get_vol_info)(fat32_vol_info_t *out);
    const char      *(*fat32_get_last_err)(void);
    int              (*ramfs_find)(const char *name);
    const ramfs_file_t *(*ramfs_get)(int idx);
    bool             (*ramfs_write)(const char *name, const void *data, uint32_t size, bool append);
    bool             (*ramfs_delete)(const char *name);

    /* Hardware, Paging, Scheduler & Power */
    const cpu_info_t *(*cpu_get_info)(void);
    const c700_hw_t  *(*c700_get_hw)(void);
    void              (*c700_refresh)(void);
    int               (*c700_get_backlight)(void);
    void              (*c700_set_backlight)(int pct);
    uint32_t          (*paging_get_mapped_pages)(void);
    uint32_t          (*paging_get_pt_used)(void);
    int               (*sched_get_count)(void);
    bool              (*sched_get_info)(int idx, task_info_t *out);
    uint32_t          (*sched_get_total_switches)(void);
    uint32_t          (*power_get_hlt_count)(void);
    void              (*power_reboot)(void);
    void              (*power_shutdown)(void);

    /* Network, HTTP, TLS & OTA */
    bool                (*net_link_up)(void);
    const net_config_t *(*net_get_config)(void);
    bool                (*net_dhcp_discover)(bool verbose);
    bool                (*net_try_usb_tether)(bool verbose);
    bool                (*net_tcp_probe_port)(const char *host, uint16_t port, char *out_msg, uint32_t msg_cap);
    bool                (*net_http_download)(const char *url, uint8_t *out_buf, uint32_t max_len,
                                             uint32_t *out_len, int *out_status, bool strip_headers, bool verbose);
    void                (*http_parse_headers)(const uint8_t *buf, uint32_t total, http_resp_meta_t *out);
    void                (*http_resolve_url)(const char *base, const char *rel, char *out, uint32_t cap);
    const tls_info_t   *(*tls_get_last_info)(void);
    const ota_info_t   *(*updater_get_last)(void);
    const char         *(*updater_get_disk_status_msg)(void);
    bool                (*updater_run)(bool verbose, bool auto_apply);
    void                (*updater_set_url)(const char *url);

    /* Desktop Window Manager */
    void (*gui_open_app)(win_app_t app);
    int  (*gui_list_open_wins)(gui_task_win_t *out, int max_out);
    void (*gui_focus_win_idx)(int idx);
    void (*gui_close_win_idx)(int idx);
    int  (*gui_get_wallpaper_theme)(void);
    void (*gui_set_wallpaper_theme)(int theme);

    /* Raw TCP / DNS Streaming (appended for MPGAME.AEX online sockets) */
    bool        (*net_dns_resolve)(const char *hostname, uint32_t *out_ip, bool verbose);
    bool        (*net_tcp_open)(uint32_t dst_ip, uint16_t port);
    bool        (*net_tcp_send)(const void *data, uint16_t len);
    int         (*net_tcp_recv)(uint8_t *out, uint32_t max_len, uint32_t timeout_ms);
    void        (*net_tcp_close_conn)(void);
    bool        (*net_tcp_is_open)(void);
    void        (*net_poll)(void);
    const char *(*net_get_last_tcp_err)(void);

    /* Bare-metal UDP P2P Sockets (serverless LAN multiplayer) */
    bool        (*net_udp_bind)(uint16_t port);
    void        (*net_udp_unbind)(void);
    bool        (*net_udp_send)(uint32_t dst_ip, uint16_t src_port, uint16_t dst_port,
                                const void *data, uint16_t len, bool broadcast);
    int         (*net_udp_recv)(uint32_t *out_src_ip, uint16_t *out_src_port,
                                uint8_t *out_buf, uint16_t max_len);

    /* Audio Noise Burst (appended for ARCADE.AEX DOOM SFX) */
    void        (*hda_play_noise)(uint32_t duration_ms);

    /* Fast RGBA32 2x Blitter (appended for real DOOM.AEX) */
    void        (*gfx_blit_rgba32_2x)(int dx, int dy, const uint8_t *rgba, int w, int h);

    /* Responsive Keyboard Typematic Controls & Telemetry */
    void        (*kbd_set_repeat_preset)(int level);
    int         (*kbd_get_repeat_preset)(void);
    const char *(*kbd_get_repeat_name)(void);
    uint32_t    (*kbd_get_event_count)(void);

    /* Alpha Graphics, Aero Glass & Extended String/Checksum Library */
    void        (*gfx_putpixel_alpha)(int x, int y, uint32_t rgb, uint8_t alpha);
    void        (*gfx_fill_rect_alpha)(int x, int y, int w, int h, uint32_t rgb, uint8_t alpha);
    void        (*gfx_fill_circle_alpha)(int cx, int cy, int r, uint32_t rgb, uint8_t alpha);
    void        (*gfx_fill_rounded_rect_alpha)(int x, int y, int w, int h, int r, uint32_t rgb, uint8_t alpha);
    void        (*gfx_draw_shadow_box)(int x, int y, int w, int h);
    void        (*gfx_draw_shadow_soft)(int x, int y, int w, int h);
    void        (*gfx_draw_aero_glass)(int x, int y, int w, int h, uint32_t tint_rgb, uint8_t alpha, bool active);
    void        (*gfx_draw_text_shadow)(int x, int y, const char *s, uint32_t fg, uint32_t shadow);
    void        (*gfx_draw_text_bg)(int x, int y, const char *s, uint32_t fg, uint32_t bg);
    char        (*k_toupper)(char c);
    uint32_t    (*k_atoh)(const char *s);
    bool        (*k_parse_ip)(const char *s, uint32_t *out_ip);
    void        (*k_format_mac)(const uint8_t mac[6], char *buf);
    uint32_t    (*k_fnv1a)(const void *data, size_t len);
    uint32_t    (*k_crc32)(const void *data, size_t len);

    /* External PCM audio streamer (e.g. PureDOOM 11025 Hz stereo SFX) */
    void        (*hda_mix_pcm_11k)(const int16_t *stereo_frames, uint32_t frame_count);

    /* Pointer lock & cursor hide for 3D/FPS games */
    void        (*mouse_set_pointer_lock)(bool locked, int lock_x, int lock_y);
    bool        (*mouse_is_pointer_lock)(void);
    void        (*gfx_set_cursor_hidden)(bool hidden);
    bool        (*gfx_is_cursor_hidden)(void);

    /* Bare-metal FTP client (PASV/EPSV LIST + RETR for phone/PC LAN servers) */
    bool        (*net_ftp_fetch)(const char *url, uint8_t *out_buf, uint32_t max_len,
                                 uint32_t *out_len, bool *out_is_dir, bool force_list, bool verbose);

    /* USB Video Class (UVC 1.0/1.1) Webcam Driver */
    const usb_cam_info_t *(*usb_cam_get_info)(void);
    bool        (*usb_cam_start)(void);
    int         (*usb_cam_read_frame)(uint8_t *out_buf, uint32_t max_len, uint32_t *out_len);
    void        (*usb_cam_stop)(void);
} aex_api_t;

enum {
    AEX_OP_INIT  = 0,
    AEX_OP_DRAW  = 1,
    AEX_OP_MOUSE = 2,
    AEX_OP_KEY   = 3,
    AEX_OP_LABEL = 4,
    AEX_OP_TICK  = 5,
    AEX_OP_OPEN  = 6,
    AEX_OP_META  = 7,
};

typedef int (*aex_entry_fn)(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr);

#endif
