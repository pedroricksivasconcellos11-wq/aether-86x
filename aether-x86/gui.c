/*
 * Aether-x86 OS v3.0 - Windows-Style True-Color Graphical Desktop Environment
 * Includes: Wallpaper, Start Menu, Taskbar + Live Tray, Double-Clickable Desktop Icons,
 * Draggable/Minimizable/Closable Overlapping Windows, and 9 Native GUI Applications.
 */
#include "gui.h"
#include "kheap.h"
#include "sched.h"
#include "gfx.h"
#include "mouse.h"
#include "touch.h"
#include "keyboard.h"
#include "timer.h"
#include "cpu.h"
#include "pci.h"
#include "power.h"
#include "hda.h"
#include "net.h"
#include "usb_net.h"
#include "ramfs.h"
#include "disk.h"
#include "fat32.h"
#include "updater.h"
#include "vga.h"
#include "string.h"
#include "c700_drv.h"
#include "aex_loader.h"

#define TASKBAR_H       42
#define TITLEBAR_H      28
#define WIN_BORDER      5
#define WIN_MIN_W       256
#define WIN_MIN_H       186
#define GUI_MAX_WINS    8

typedef enum {
    SUBMENU_NONE = 0,
    SUBMENU_ALL_PROGS,
    SUBMENU_PRINCIPAIS,
    SUBMENU_ACESSORIOS,
    SUBMENU_ENTRETENIMENTO,
    SUBMENU_ACESSIBILIDADE,
    SUBMENU_COMUNICACOES,
    SUBMENU_SISTEMA,
    SUBMENU_JOGOS,
} submenu_t;

static submenu_t g_submenu = SUBMENU_NONE;

typedef struct {
    bool      open;
    bool      minimized;
    bool      maximized;
    win_app_t app;
    int       x, y, w, h;
    int       rest_x, rest_y, rest_w, rest_h;
    char      title[44];
} gui_win_t;

static gui_win_t g_wins[GUI_MAX_WINS];
static int       g_zorder[GUI_MAX_WINS]; /* back -> front indices into g_wins */
static int       g_zcount = 0;

static bool      g_start_open   = false;
static int       g_sel_icon     = -1;
static int       g_hov_icon     = -1;
static uint32_t  g_last_ic_ms   = 0;
static int       g_last_ic_idx  = -1;
static bool      g_want_term    = false;

static int       g_drag_win     = -1;
static int       g_drag_ox      = 0;
static int       g_drag_oy      = 0;
static int       g_snap_preview = 0; /* 0=none, 1=max, 2=left, 3=right */

static int       g_resize_win   = -1;
static uint8_t   g_resize_mask  = 0; /* bit0=R, bit1=B, bit2=L */
static int       g_resize_sx    = 0;
static int       g_resize_sy    = 0;
static int       g_resize_sw    = 0;
static int       g_resize_sh    = 0;
static int       g_resize_ox    = 0;

static uint32_t  g_last_tb_ms   = 0;
static int       g_last_tb_win  = -1;
static int       g_hov_tb_win   = -1;
static bool      g_peek_all_min = false;

/* Desktop wallpaper theme & cache (zero-flicker fast copy) */
static int       g_wp_theme     = 0; /* 0=Aurora Azul, 1=Esmeralda C700, 2=Crepusculo */
static uint32_t *g_wp_cache     = NULL;
static int       g_wp_cached_id = -1;

/* ---- Personalizar area de trabalho ---- */
#define WP_COUNT 9
#define WP_PHOTO 8
#define WP_FILE_MAX (4U * 1024U * 1024U)
static const struct { const char *name; uint32_t top, mid, bot, glow; } g_wp_list[WP_COUNT] = {
    {"Azul",      0x0A2248, 0x146CAC, 0x0C3466, 0x38BDF8},
    {"Esmeralda", 0x07242A, 0x0E6260, 0x0A303A, 0x2DD4BF},
    {"Roxo",      0x13112E, 0x403080, 0x181E44, 0xA78BFA},
    {"Por do sol",0x3B1030, 0xC2502A, 0x4A1C28, 0xFBBF24},
    {"Rosa",      0x4A1038, 0xB8407A, 0x3A1440, 0xF9A8D4},
    {"Grafite",   0x1F2937, 0x4B5563, 0x111827, 0x9CA3AF},
    {"Preto",     0x000000, 0x000000, 0x000000, 0x000000},
    {"Matrix",    0x000F00, 0x002B00, 0x000800, 0x00FF66},
    {"Minha foto",0x0A2248, 0x146CAC, 0x0C3466, 0x38BDF8},
};
static bool      g_pz_open  = false;
static bool      g_icons_on = true;
static bool      g_glow_on  = true;
static uint8_t  *g_photo    = NULL;   /* arquivo BMP inteiro */
static int       g_photo_w, g_photo_h, g_photo_bpp, g_photo_stride;
static uint32_t  g_photo_off;
static const char *g_pz_msg = "";
static bool load_photo(void);
static void pz_save(void);
static int       g_wp_cached_w  = 0;
static int       g_wp_cached_h  = 0;

/* Desktop right-click context menu */
static bool      g_ctx_open       = false;
static int       g_ctx_x          = 0;
static int       g_ctx_y          = 0;
static int       g_ctx_folder_idx = -1; /* >=0 when right-clicked a user folder */

/* Start Menu live search */
#define START_SEARCH_MAX 32
#define START_RESULTS_MAX 8
typedef struct {
    bool      is_file;
    bool      is_dir;
    bool      is_term;
    win_app_t app;
    char      label[36];
    char      sub[24];
} start_res_t;

static char          g_start_query[START_SEARCH_MAX];
static int           g_start_qlen = 0;
static int           g_start_rsel = 0;
static start_res_t   g_start_res[START_RESULTS_MAX];
static int           g_start_rcount = 0;
static fat32_entry_t g_start_f32[24];
static int           g_start_f32_n = 0;

/* ---------------- App States ---------------- */
/* Apps externos (.AEX): CHROME, MINICRAF, CALC, EXTRA, MORE, XPAPPS, STUDIO, VIDA */

/* Files Explorer State */
#define FILES_MAX_ENTRIES 64
static int            g_file_sel = 0;
static fat32_entry_t *g_f32_entries = NULL;
static int            g_f32_count = 0;
static bool           g_f32_loaded = false;
static char           g_f32_msg[96] = "Pronto";
static char           g_f32_preview[512];
static uint32_t       g_f32_prev_size = 0;
static int            g_f32_prev_sel = -1;
static bool           g_f32_renaming = false;
static char           g_f32_ren_buf[FAT32_MAX_NAME];

/* "Abrir com..." modal state for Explorador de Arquivos (WIN_FILES) */
#define OPENWITH_MAX 6
typedef struct {
    win_app_t   app;
    const char *name;
    const char *desc;
    const char *aex_name; /* optional .AEX module for AEX_OP_OPEN */
} openwith_opt_t;

static bool           g_ow_open = false;
static char           g_ow_file[FAT32_MAX_NAME];
static openwith_opt_t g_ow_opts[OPENWITH_MAX];
static int            g_ow_count = 0;

static bool str_ends_ci(const char *s, const char *suf) {
    if (!s || !suf) return false;
    int sl = (int)k_strlen(s), fl = (int)k_strlen(suf);
    if (sl < fl) return false;
    for (int i = 0; i < fl; i++) {
        char a = k_toupper(s[sl - fl + i]);
        char b = k_toupper(suf[i]);
        if (a != b) return false;
    }
    return true;
}

static bool is_image_ext(const char *name) {
    return str_ends_ci(name, ".BMP") || str_ends_ci(name, ".JPG") ||
           str_ends_ci(name, ".JPEG") || str_ends_ci(name, ".PPM") ||
           str_ends_ci(name, ".TGA");
}

static void openwith_add(win_app_t app, const char *name, const char *desc, const char *aex_name) {
    if (g_ow_count >= OPENWITH_MAX) return;
    g_ow_opts[g_ow_count].app = app;
    g_ow_opts[g_ow_count].name = name;
    g_ow_opts[g_ow_count].desc = desc;
    g_ow_opts[g_ow_count].aex_name = aex_name;
    g_ow_count++;
}

static void openwith_show_for(const char *fname) {
    if (!fname || !fname[0]) return;
    k_strncpy(g_ow_file, fname, sizeof(g_ow_file) - 1U);
    g_ow_count = 0;
    if (is_image_ext(fname)) {
        openwith_add(WIN_FOTOS,   "Visualizador de Fotos", "BMP/JPG/PPM/TGA real + zoom/rotacao", "FOTOS.AEX");
        openwith_add(WIN_PAINT,   "AetherPaint 32-bit",    "Abrir editor de desenho", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Inspecionar bytes da imagem", NULL);
        openwith_add(WIN_NOTEPAD, "Bloco de Notas",        "Ver conteudo bruto como texto", NULL);
    } else if (str_ends_ci(fname, ".TXT") || str_ends_ci(fname, ".C") || str_ends_ci(fname, ".H") ||
               str_ends_ci(fname, ".MD") || str_ends_ci(fname, ".INI") || str_ends_ci(fname, ".CFG") ||
               str_ends_ci(fname, ".LOG") || str_ends_ci(fname, ".CSV") || str_ends_ci(fname, ".JSON") ||
               str_ends_ci(fname, ".XML") || str_ends_ci(fname, ".HTM") || str_ends_ci(fname, ".HTML")) {
        openwith_add(WIN_NOTEPAD, "Bloco de Notas",        "Editar texto simples", NULL);
        openwith_add(WIN_WORDPAD, "WordPad",               "Abrir como documento formatado", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Ver bytes em hexadecimal", NULL);
    } else if (str_ends_ci(fname, ".ZIP") || str_ends_ci(fname, ".RAR") || str_ends_ci(fname, ".TAR") ||
               str_ends_ci(fname, ".GZ") || str_ends_ci(fname, ".7Z")) {
        openwith_add(WIN_WINRAR,  "AetherRAR (WinRAR)",    "Extrair / inspecionar arquivo compactado", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Ver cabecalho binario", NULL);
    } else if (str_ends_ci(fname, ".WAD")) {
        openwith_add(WIN_DOOM,    "DOOM Real (id Software)","Executar motor PureDOOM com WAD", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Inspecionar lumps do arquivo WAD", NULL);
    } else if (str_ends_ci(fname, ".SMC") || str_ends_ci(fname, ".SFC")) {
        openwith_add(WIN_ARCADE,  "SNES Arcade Emulator",  "Abrir ROM no emulador SNES", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Inspecionar cabecalho ROM", NULL);
    } else if (str_ends_ci(fname, ".EXE") || str_ends_ci(fname, ".COM") || str_ends_ci(fname, ".DLL")) {
        openwith_add(WIN_EXEPORTR,"AetherEXE Portador",    "Analisar PE32/DOS e gerar stub .AEX", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Inspecionar cabecalho MZ/PE", NULL);
    } else if (str_ends_ci(fname, ".AEX")) {
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Inspecionar cabecalho AEX1", NULL);
        openwith_add(WIN_NOTEPAD, "Bloco de Notas",        "Ver strings do modulo", NULL);
    } else if (str_ends_ci(fname, ".AEV")) {
        openwith_add(WIN_BROWSER, "AetherChrome / Player", "Reproduzir video .AEV no player", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Ver estrutura do video .AEV", NULL);
    } else {
        openwith_add(WIN_NOTEPAD, "Bloco de Notas",        "Abrir como texto", NULL);
        openwith_add(WIN_HEXVIEW, "Inspetor Hexadecimal",  "Inspecionar bytes do arquivo", NULL);
        openwith_add(WIN_FOTOS,   "Visualizador de Fotos", "Tentar decodificar como imagem", "FOTOS.AEX");
    }
    g_ow_open = true;
}

static void open_app(win_app_t app);
static void notepad_load_file(const char *name);
static void openwith_launch_opt(const openwith_opt_t *opt) {
    if (!opt) return;
    g_ow_open = false;
    if (opt->app == WIN_FOTOS) {
        open_app(WIN_FOTOS);
        aex_sub_open("FOTOS.AEX", 0, g_ow_file);
        k_strcpy(g_f32_msg, "Aberto no Visualizador de Fotos");
    } else if (opt->app == WIN_NOTEPAD) {
        notepad_load_file(g_ow_file);
        open_app(WIN_NOTEPAD);
        k_strcpy(g_f32_msg, "Aberto no Bloco de Notas");
    } else {
        open_app(opt->app);
        k_strcpy(g_f32_msg, "Abrindo aplicativo selecionado...");
    }
}
static bool           g_hdd_modal = false;
static int            g_hdd_modal_dev = 0;

/* Notepad State */
#define NOTE_BUF_MAX 4096
static char          *g_note_buf = NULL;
static int            g_note_len = 0;
static int            g_note_scroll = 0;
static char           g_note_name[FAT32_MAX_NAME] = "BEMVINDO.TXT";
static bool           g_note_name_ed = false;
static bool           g_note_wrap = true;
static char           g_note_msg[96] = "Pronto";
static char           g_note_clip[NOTE_BUF_MAX];

/* Network / OTA Window URL input */
static char      g_ota_edit[160];
static bool      g_ota_editing = false;
static int       g_ota_edit_len = 0;

/* ---------------- Desktop Icons & User Folders ---------------- */
#define DESK_BUILTIN_COUNT 25
#define DESK_MAX_FOLDERS   12
#define DESK_MAX_ITEMS     (DESK_BUILTIN_COUNT + DESK_MAX_FOLDERS)
#define DESK_CFG_MAGIC     0x4445534BU /* "DESK" */

typedef struct {
    win_app_t   app;
    bool        is_term;
    const char *label;
    uint32_t    badge_bg;
} dicon_t;

typedef struct {
    char name[24];
    char fsname[24];
    int  x;
    int  y;
} desk_folder_t;

static const dicon_t g_icons[DESK_BUILTIN_COUNT] = {
    { WIN_BROWSER,   false, "AetherChrome", RGB(37, 99, 235) },
    { WIN_MINICRAFT, false, "Minicraft 3D", RGB(22, 163, 74) },
    { WIN_FILES,     false, "Meu PC",       RGB(217, 119, 6) },
    { WIN_NOTEPAD,   false, "Bloco Notas",  RGB(14, 116, 144) },
    { WIN_CALC,      false, "Calculadora",  RGB(71, 85, 105) },
    { WIN_PAINT,     false, "Paint 32bit",  RGB(192, 38, 211) },
    { WIN_TETRIS,    false, "Tetris Pro",   RGB(124, 58, 237) },
    { WIN_FLAPPY,    false, "FlappyAether", RGB(202, 138, 4) },
    { WIN_PIANO,     false, "AetherPiano",  RGB(15, 118, 110) },
    { WIN_MONITOR,   false, "Monitor PC",   RGB(2, 132, 199) },
    { WIN_NET_OTA,   false, "USB & Update", RGB(5, 150, 105) },
    { WIN_NONE,      true,  "Terminal",     RGB(20, 24, 32) },
    { WIN_WIFI,      false, "Wi-Fi C700",   RGB(14, 165, 233) },
    { WIN_CONTROL,   false, "Painel Cfg",   RGB(3, 105, 161) },
    { WIN_PORT2,     false, "Ports GitHub", RGB(22, 101, 52) },
    { WIN_WINRAR,    false, "AetherRAR",    RGB(88, 28, 135) },
    { WIN_MPGAME,    false, "Jogos Online", RGB(37, 99, 235) },
    { WIN_TOOLS,     false, "Ferramentas",  RGB(16, 185, 129) },
    { WIN_ARCADE,    false, "SNES Arcade",  RGB(124, 58, 237) },
    { WIN_STORE,     false, "Downloads",    RGB(37, 99, 235)  },
    { WIN_DOOM,      false, "DOOM Real",    RGB(185, 28, 28)  },
    { WIN_CENTENA,   false, "100 Apps+",    RGB(2, 132, 199)  },
    { WIN_CS,        false, "CS Clone IA",  RGB(217, 119, 6)  },
    { WIN_EXEPORTR,  false, "Portador EXE", RGB(79, 70, 229)  },
    { WIN_FOTOS,     false, "Fotos & Cam",  RGB(14, 165, 233) },
};

static int           g_icon_x[DESK_BUILTIN_COUNT];
static int           g_icon_y[DESK_BUILTIN_COUNT];
static bool          g_desk_pos_init = false;
static desk_folder_t g_desk_folders[DESK_MAX_FOLDERS];
static int           g_desk_fcount = 0;

static int           g_drag_ic       = -1;
static int           g_drag_ic_sx    = 0;
static int           g_drag_ic_sy    = 0;
static int           g_drag_ic_ox    = 0;
static int           g_drag_ic_oy    = 0;
static bool          g_drag_ic_moved = false;

static int desk_total_items(void) {
    return DESK_BUILTIN_COUNT + g_desk_fcount;
}

static void desk_default_grid(int idx, int *ox, int *oy) {
    int col = idx / 6;
    int row = idx % 6;
    *ox = 18 + col * 116;
    *oy = 18 + row * 94;
}

static void desk_pos_ensure(void) {
    if (g_desk_pos_init) return;
    for (int i = 0; i < DESK_BUILTIN_COUNT; i++) {
        desk_default_grid(i, &g_icon_x[i], &g_icon_y[i]);
    }
    g_desk_pos_init = true;
}

static void icon_rect(int idx, int *ox, int *oy) {
    desk_pos_ensure();
    if (idx >= 0 && idx < DESK_BUILTIN_COUNT) {
        *ox = g_icon_x[idx];
        *oy = g_icon_y[idx];
    } else if (idx >= DESK_BUILTIN_COUNT && idx < DESK_BUILTIN_COUNT + g_desk_fcount) {
        int fi = idx - DESK_BUILTIN_COUNT;
        *ox = g_desk_folders[fi].x;
        *oy = g_desk_folders[fi].y;
    } else {
        desk_default_grid(idx, ox, oy);
    }
}

static void desk_set_pos(int idx, int x, int y, int sw, int ws_h) {
    desk_pos_ensure();
    if (x < 8) x = 8;
    if (y < 8) y = 8;
    if (sw > 100 && x > sw - 84) x = sw - 84;
    if (ws_h > 100 && y > ws_h - 82) y = ws_h - 82;
    if (idx >= 0 && idx < DESK_BUILTIN_COUNT) {
        g_icon_x[idx] = x;
        g_icon_y[idx] = y;
    } else if (idx >= DESK_BUILTIN_COUNT && idx < DESK_BUILTIN_COUNT + g_desk_fcount) {
        int fi = idx - DESK_BUILTIN_COUNT;
        g_desk_folders[fi].x = x;
        g_desk_folders[fi].y = y;
    }
}

static void desk_save(void) {
    desk_pos_ensure();
    typedef struct {
        uint32_t magic;
        uint8_t  bcount;
        uint8_t  fcount;
        uint16_t pad;
        int16_t  bx[DESK_BUILTIN_COUNT];
        int16_t  by[DESK_BUILTIN_COUNT];
        struct {
            char    name[24];
            char    fsname[24];
            int16_t x;
            int16_t y;
        } f[DESK_MAX_FOLDERS];
    } desk_cfg_t;

    desk_cfg_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.magic = DESK_CFG_MAGIC;
    cfg.bcount = DESK_BUILTIN_COUNT;
    cfg.fcount = (uint8_t)g_desk_fcount;
    for (int i = 0; i < DESK_BUILTIN_COUNT; i++) {
        cfg.bx[i] = (int16_t)g_icon_x[i];
        cfg.by[i] = (int16_t)g_icon_y[i];
    }
    for (int i = 0; i < g_desk_fcount; i++) {
        k_strncpy(cfg.f[i].name, g_desk_folders[i].name, 23);
        k_strncpy(cfg.f[i].fsname, g_desk_folders[i].fsname, 23);
        cfg.f[i].x = (int16_t)g_desk_folders[i].x;
        cfg.f[i].y = (int16_t)g_desk_folders[i].y;
    }
    if (fat32_is_mounted()) {
        fat32_vol_info_t vi;
        fat32_get_vol_info(&vi);
        if (!disk_needs_confirmation(vi.dev_idx)) {
            (void)fat32_write_file("DESK.CFG", &cfg, (uint32_t)sizeof(cfg));
        }
    }
}

static void desk_load(void) {
    desk_pos_ensure();
    typedef struct {
        uint32_t magic;
        uint8_t  bcount;
        uint8_t  fcount;
        uint16_t pad;
        int16_t  bx[DESK_BUILTIN_COUNT];
        int16_t  by[DESK_BUILTIN_COUNT];
        struct {
            char    name[24];
            char    fsname[24];
            int16_t x;
            int16_t y;
        } f[DESK_MAX_FOLDERS];
    } desk_cfg_t;

    desk_cfg_t cfg;
    uint32_t n = 0;
    if (!fat32_read_file("DESK.CFG", &cfg, (uint32_t)sizeof(cfg), &n)) return;
    if (n < (uint32_t)sizeof(cfg) || cfg.magic != DESK_CFG_MAGIC ||
        cfg.bcount != DESK_BUILTIN_COUNT) return;
    int bc = cfg.bcount <= DESK_BUILTIN_COUNT ? cfg.bcount : DESK_BUILTIN_COUNT;
    for (int i = 0; i < bc; i++) {
        int x = cfg.bx[i], y = cfg.by[i];
        if (x >= 0 && x < 1920 && y >= 0 && y < 1080) {
            g_icon_x[i] = x;
            g_icon_y[i] = y;
        }
    }
    int fc = cfg.fcount <= DESK_MAX_FOLDERS ? cfg.fcount : DESK_MAX_FOLDERS;
    g_desk_fcount = 0;
    for (int i = 0; i < fc; i++) {
        if (!cfg.f[i].name[0]) continue;
        desk_folder_t *df = &g_desk_folders[g_desk_fcount++];
        k_strncpy(df->name, cfg.f[i].name, 23);
        df->name[23] = '\0';
        k_strncpy(df->fsname, cfg.f[i].fsname[0] ? cfg.f[i].fsname : "NovaPasta", 23);
        df->fsname[23] = '\0';
        df->x = (cfg.f[i].x >= 0 && cfg.f[i].x < 1920) ? cfg.f[i].x : 250;
        df->y = (cfg.f[i].y >= 0 && cfg.f[i].y < 1080) ? cfg.f[i].y : 18 + i * 94;
    }
}

static void desk_arrange_grid(void) {
    desk_pos_ensure();
    int total = desk_total_items();
    for (int i = 0; i < total; i++) {
        int ox, oy;
        desk_default_grid(i, &ox, &oy);
        if (i < DESK_BUILTIN_COUNT) {
            g_icon_x[i] = ox;
            g_icon_y[i] = oy;
        } else {
            g_desk_folders[i - DESK_BUILTIN_COUNT].x = ox;
            g_desk_folders[i - DESK_BUILTIN_COUNT].y = oy;
        }
    }
    desk_save();
}

static void desk_create_folder(int x, int y, int sw, int ws_h) {
    if (g_desk_fcount >= DESK_MAX_FOLDERS) return;
    int num = g_desk_fcount + 1;
    char dname[24], fsname[24];
    /* Find first unused number */
    for (int try_n = 1; try_n <= DESK_MAX_FOLDERS + 8; try_n++) {
        if (try_n == 1) {
            k_strcpy(dname, "Nova Pasta");
            k_strcpy(fsname, "NovaPasta");
        } else {
            k_strcpy(dname, "Nova Pasta ");
            int p = (int)k_strlen(dname);
            if (try_n >= 10) { dname[p++] = (char)('0' + (try_n / 10)); }
            dname[p++] = (char)('0' + (try_n % 10));
            dname[p] = '\0';
            k_strcpy(fsname, "NovaPasta");
            p = (int)k_strlen(fsname);
            if (try_n >= 10) { fsname[p++] = (char)('0' + (try_n / 10)); }
            fsname[p++] = (char)('0' + (try_n % 10));
            fsname[p] = '\0';
        }
        bool used = false;
        for (int i = 0; i < g_desk_fcount; i++) {
            if (k_strcmp(g_desk_folders[i].name, dname) == 0) { used = true; break; }
        }
        if (!used) { num = try_n; break; }
    }
    (void)num;
    desk_folder_t *df = &g_desk_folders[g_desk_fcount];
    k_strncpy(df->name, dname, 23); df->name[23] = '\0';
    k_strncpy(df->fsname, fsname, 23); df->fsname[23] = '\0';
    df->x = x; df->y = y;
    desk_set_pos(DESK_BUILTIN_COUNT + g_desk_fcount, x, y, sw, ws_h);
    g_sel_icon = DESK_BUILTIN_COUNT + g_desk_fcount;
    g_desk_fcount++;

    if (fat32_is_mounted()) {
        fat32_vol_info_t vi;
        fat32_get_vol_info(&vi);
        if (!disk_needs_confirmation(vi.dev_idx)) {
            char path[32];
            path[0] = '/';
            k_strncpy(path + 1, df->fsname, 23);
            (void)fat32_mkdir(path);
        }
    }
    desk_save();
}

static void desk_delete_folder(int fidx) {
    if (fidx < 0 || fidx >= g_desk_fcount) return;
    if (fat32_is_mounted()) {
        fat32_vol_info_t vi;
        fat32_get_vol_info(&vi);
        if (!disk_needs_confirmation(vi.dev_idx)) {
            char path[32];
            path[0] = '/';
            k_strncpy(path + 1, g_desk_folders[fidx].fsname, 23);
            (void)fat32_rmdir(path);
        }
    }
    for (int i = fidx; i < g_desk_fcount - 1; i++) {
        g_desk_folders[i] = g_desk_folders[i + 1];
    }
    g_desk_fcount--;
    if (g_sel_icon == DESK_BUILTIN_COUNT + fidx) g_sel_icon = -1;
    else if (g_sel_icon > DESK_BUILTIN_COUNT + fidx) g_sel_icon--;
    desk_save();
}

static void open_app(win_app_t app);
static void files_refresh(void);

static void open_app(win_app_t app);
static void files_refresh(void);

static void desk_open_item(int idx) {
    if (idx >= 0 && idx < DESK_BUILTIN_COUNT) {
        if (g_icons[idx].is_term) g_want_term = true;
        else open_app(g_icons[idx].app);
    } else if (idx >= DESK_BUILTIN_COUNT && idx < DESK_BUILTIN_COUNT + g_desk_fcount) {
        int fi = idx - DESK_BUILTIN_COUNT;
        if (fat32_is_mounted()) {
            char path[32];
            path[0] = '/';
            k_strncpy(path + 1, g_desk_folders[fi].fsname, 23);
            fat32_chdir("/");
            if (!fat32_chdir(path)) {
                fat32_vol_info_t vi;
                fat32_get_vol_info(&vi);
                if (!disk_needs_confirmation(vi.dev_idx)) {
                    fat32_mkdir(path);
                    fat32_chdir(path);
                }
            }
            files_refresh();
        }
        open_app(WIN_FILES);
    }
}

/* ---------------- Window Management Helpers ---------------- */
static void win_client_rect(const gui_win_t *w, int *cx, int *cy, int *cw, int *ch) {
    *cx = w->x + WIN_BORDER;
    *cy = w->y + TITLEBAR_H;
    *cw = w->w - WIN_BORDER * 2;
    *ch = w->h - TITLEBAR_H - WIN_BORDER;
}

static void win_toggle_maximize(int wi) {
    gui_win_t *w = &g_wins[wi];
    int sw = gfx_width(), sh = gfx_height();
    int ws_h = sh - TASKBAR_H;
    if (!w->maximized) {
        w->rest_x = w->x; w->rest_y = w->y;
        w->rest_w = w->w; w->rest_h = w->h;
        w->x = 0; w->y = 0;
        w->w = sw; w->h = ws_h;
        w->maximized = true;
    } else {
        w->x = w->rest_x; w->y = w->rest_y;
        w->w = w->rest_w > WIN_MIN_W ? w->rest_w : WIN_MIN_W;
        w->h = w->rest_h > WIN_MIN_H ? w->rest_h : WIN_MIN_H;
        if (w->x + w->w > sw) w->x = sw - w->w;
        if (w->y + w->h > ws_h) w->y = ws_h - w->h;
        if (w->x < 0) w->x = 0;
        if (w->y < 0) w->y = 0;
        w->maximized = false;
    }
}

static int top_win_index(void);

static void gui_release_pointer_lock(void) {
    if (mouse_is_pointer_lock()) mouse_set_pointer_lock(false, 0, 0);
    if (gfx_is_cursor_hidden()) gfx_set_cursor_hidden(false);
}

static void focus_win(int wi) {
    if (wi != top_win_index()) gui_release_pointer_lock();
    int pos = -1;
    for (int i = 0; i < g_zcount; i++) {
        if (g_zorder[i] == wi) { pos = i; break; }
    }
    if (pos >= 0) {
        for (int i = pos; i + 1 < g_zcount; i++) g_zorder[i] = g_zorder[i + 1];
        g_zorder[g_zcount - 1] = wi;
    } else if (g_zcount < GUI_MAX_WINS) {
        g_zorder[g_zcount++] = wi;
    }
}

static int top_win_index(void) {
    for (int i = g_zcount - 1; i >= 0; i--) {
        int wi = g_zorder[i];
        if (g_wins[wi].open && !g_wins[wi].minimized) return wi;
    }
    return -1;
}

static void close_win(int wi) {
    gui_release_pointer_lock();
    g_wins[wi].open = false;
    int pos = -1;
    for (int i = 0; i < g_zcount; i++) {
        if (g_zorder[i] == wi) { pos = i; break; }
    }
    if (pos >= 0) {
        for (int i = pos; i + 1 < g_zcount; i++) g_zorder[i] = g_zorder[i + 1];
        g_zcount--;
    }
}

/* Case-insensitive substring helper for Win7 Start Menu live search */
static bool ci_contains(const char *hay, const char *needle) {
    if (!needle || !needle[0]) return true;
    if (!hay) return false;
    for (int i = 0; hay[i]; i++) {
        int j = 0;
        while (needle[j] && hay[i + j] &&
               k_tolower(hay[i + j]) == k_tolower(needle[j])) {
            j++;
        }
        if (!needle[j]) return true;
    }
    return false;
}

typedef struct {
    const char *name;
    const char *keywords;
    win_app_t   app;
    bool        is_term;
} search_cat_t;

static const search_cat_t g_app_catalog[] = {
    { "AetherChrome Navegador", "internet web browser https google youtube", WIN_BROWSER, false },
    { "Explorador de Arquivos", "arquivos pastas fat32 disco", WIN_FILES, false },
    { "Bloco de Notas", "notas txt editor texto", WIN_NOTEPAD, false },
    { "Calculadora", "calc matematica contas raiz", WIN_CALC, false },
    { "AetherPaint 32-bit", "paint desenho imagem bmp", WIN_PAINT, false },
    { "Gerenciador de Tarefas", "tarefas processos memoria desempenho cpu", WIN_TASKS, false },
    { "Painel de Controle", "painel controle configuracoes tema som teclado mouse", WIN_CONTROL, false },
    { "Terminal (Janela Prompt)", "cmd terminal prompt fat32", WIN_CMD, false },
    { "Terminal (Tela Cheia)", "terminal console shell tela cheia", WIN_NONE, true },
    { "Minicraft Pro 3D", "jogo minecraft voxel 3d", WIN_MINICRAFT, false },
    { "Snake Pro", "jogo cobra snake arcade", WIN_SNAKE, false },
    { "2048 Puzzle", "jogo 2048 numeros puzzle", WIN_2048, false },
    { "Breakout Arcade", "jogo breakout arkanoid tijolos", WIN_BREAKOUT, false },
    { "Pong Classic", "jogo pong tenis raquete", WIN_PONG, false },
    { "Inspetor Hexadecimal", "hex mbr binario disco memoria", WIN_HEXVIEW, false },
    { "Calendario RTC", "calendario data agenda rtc", WIN_CALENDAR, false },
    { "Fractais 32-bit", "fractal mandelbrot julia grafico", WIN_FRACTAL, false },
    { "Benchmark CPU/RAM", "benchmark teste velocidade cpu ram", WIN_BENCH, false },
    { "Tetris Pro", "jogo blocos tetris", WIN_TETRIS, false },
    { "Flappy Aether", "jogo flappy passaro", WIN_FLAPPY, false },
    { "AetherPiano (Audio)", "piano musica som hda", WIN_PIANO, false },
    { "Monitor de Hardware", "sistema cpu ram pci monitor", WIN_MONITOR, false },
    { "Central Wi-Fi (C700)", "wifi wireless sem fio rede wpa2 psk atheros broadcom rfkill", WIN_WIFI, false },
    { "Gerenciador de Dispositivos", "drivers hardware c700 bateria dvd usb sd acpi brilho touchpad", WIN_DEVMGR, false },
    { "Internet USB & Update OTA", "rede dhcp rndis usb ota atualizar", WIN_NET_OTA, false },
    { "Cronometro & Relogio", "tempo hora cronometro", WIN_STOPWATCH, false },
    { "Conversor & IMC", "unidades conversor imc", WIN_CONVERTER, false },
    { "Campo Minado", "jogo minas campo", WIN_MINES, false },
    { "Jogo da Velha", "jogo velha x o", WIN_VELHA, false },
    { "Jogo da Vida (Win32 C)", "jogo vida life conway automato celular win32", WIN_VIDA, false },
    { "Ports GitHub (15 Jogos)", "port github sokoban asteroids xadrez chess raycaster reversi connect4 wordle hangman peg solitaire blackjack sudoku maze bfs mastermind puzzle mit", WIN_PORT2, false },
    { "AetherRAR (WinRAR)", "winrar rar zip tar gz compactador extrair descompactar arquivo backup", WIN_WINRAR, false },
    { "Jogos Online P2P (8 Jogos)", "multiplayer online p2p lan udp batalha naval velha snake connect4 reversi resta um forca wordle github", WIN_MPGAME, false },
    { "Ferramentas GitHub (15 Tools)", "ferramentas tools base64 sha256 md5 aes regex tinyexpr json brainfuck qr qrcode hashmap uuid crc32 hex rot13 sort primos romano github", WIN_TOOLS, false },
    { "DOOM Real (id Software 1993)", "doom real original wad id software puredoom e1m1 fps jogo", WIN_DOOM, false },
    { "Emulador SNES & Atalho DOOM", "snes super nintendo emulador smc sfc rom arcade jogos doom", WIN_ARCADE, false },
    { "Central de Downloads (Loja)", "download baixar loja store http doom wad snes rom smc sfc apps rede", WIN_STORE, false },
    { "100 Apps+ Suite (Centena)", "100 apps jogos matematica cripto financeiro som fisica tabela periodica hda", WIN_CENTENA, false },
    { "CS 1.6 Clone (Demo IA)", "counter strike cs clone demo ia raycaster fps dust2", WIN_CS, false },
    { "AetherEXE Portador (.EXE)", "portar exe win32 pe32 dos com dll analisador compatibilidade converter aex", WIN_EXEPORTR, false },
    { "Visualizador de Fotos & Cam", "fotos imagem bmp jpg jpeg ppm tga visualizador galeria camera webcam uvc", WIN_FOTOS, false },
    { "3D Pinball - Space", "jogo pinball mesa", WIN_PINBALL, false },
    { "Paciencia (Solitaire)", "jogo cartas paciencia", WIN_SOLITAIRE, false },
    { "FreeCell", "jogo cartas freecell", WIN_FREECELL, false },
    { "Copas (Hearts)", "jogo cartas copas", WIN_HEARTS, false },
    { "Paciencia Spider", "jogo cartas spider", WIN_SPIDER, false },
    { "WordPad", "editor documento rtf", WIN_WORDPAD, false },
    { "Central de Seguranca", "seguranca firewall sistema", WIN_SECURITY, false },
    { "Desfragmentador de Disco", "disco defrag", WIN_DEFRAG, false },
    { "Limpeza de Disco", "limpeza disco espaco", WIN_CLEANMGR, false },
    { "Controle de Volume", "som audio volume", WIN_VOLUME, false },
    { "Gravador de Som", "audio gravador mic", WIN_SOUNDREC, false },
    { "Teclado Virtual", "teclado acessibilidade", WIN_OSK, false },
    { "Ampliador (Lupa)", "lupa zoom acessibilidade", WIN_MAGNIFIER, false },
    { "Mapa de Caracteres", "fonte simbolos caracteres", WIN_CHARMAP, false },
    { "Outlook Express", "email correio", WIN_OUTLOOK, false },
    { "Media Player", "video musica player", WIN_WMP, false },
    { "Messenger", "chat mensagens", WIN_MSN, false },
    { "Movie Maker", "video filme editor", WIN_MOVIEMAKER, false },
    { "Backup", "copia seguranca backup", WIN_BACKUP, false },
    { "Restauracao do Sistema", "restaurar sistema", WIN_SYSRESTORE, false },
};

static void start_rebuild_search(void) {
    g_start_rcount = 0;
    if (g_start_qlen == 0) return;

    int cat_n = (int)(sizeof(g_app_catalog) / sizeof(g_app_catalog[0]));
    for (int i = 0; i < cat_n && g_start_rcount < START_RESULTS_MAX; i++) {
        if (ci_contains(g_app_catalog[i].name, g_start_query) ||
            ci_contains(g_app_catalog[i].keywords, g_start_query)) {
            start_res_t *r = &g_start_res[g_start_rcount++];
            r->is_file = false;
            r->is_dir  = false;
            r->is_term = g_app_catalog[i].is_term;
            r->app     = g_app_catalog[i].app;
            k_strncpy(r->label, g_app_catalog[i].name, sizeof(r->label) - 1U);
            k_strcpy(r->sub, "Programa");
        }
    }

    for (int i = 0; i < g_start_f32_n && g_start_rcount < START_RESULTS_MAX; i++) {
        if (k_strcmp(g_start_f32[i].name, "..") == 0) continue;
        if (ci_contains(g_start_f32[i].name, g_start_query)) {
            start_res_t *r = &g_start_res[g_start_rcount++];
            r->is_file = !g_start_f32[i].is_dir;
            r->is_dir  = g_start_f32[i].is_dir;
            r->is_term = false;
            r->app     = g_start_f32[i].is_dir ? WIN_FILES : WIN_NOTEPAD;
            k_strncpy(r->label, g_start_f32[i].name, sizeof(r->label) - 1U);
            k_strcpy(r->sub, g_start_f32[i].is_dir ? "Pasta FAT32" : "Arquivo FAT32");
        }
    }

    if (g_start_rsel >= g_start_rcount) g_start_rsel = g_start_rcount > 0 ? g_start_rcount - 1 : 0;
}

static void start_open_menu(bool open) {
    if (open) gui_release_pointer_lock();
    g_start_open = open;
    g_submenu = SUBMENU_NONE;
    g_ctx_open = false;
    if (open) {
        g_start_query[0] = '\0';
        g_start_qlen = 0;
        g_start_rsel = 0;
        g_start_rcount = 0;
        g_start_f32_n = fat32_is_mounted() ? fat32_list("/", g_start_f32, 24) : 0;
    }
}

/* Studio apps (Paint, Campo Minado, Velha) live in /APPS/STUDIO.AEX */

static void files_refresh(void) {
    if (!g_f32_entries) {
        g_f32_entries = (fat32_entry_t *)kzalloc(sizeof(fat32_entry_t) * FILES_MAX_ENTRIES);
        if (!g_f32_entries) return;
    }
    g_f32_prev_sel = -1;
    g_f32_preview[0] = '\0';
    g_f32_prev_size = 0;
    if (fat32_is_mounted()) {
        int raw = fat32_list(NULL, g_f32_entries, FILES_MAX_ENTRIES);
        /* Sort directories before files */
        for (int i = 0; i < raw; i++) {
            for (int j = i + 1; j < raw; j++) {
                bool swap = false;
                if (!g_f32_entries[i].is_dir && g_f32_entries[j].is_dir) swap = true;
                else if (g_f32_entries[i].is_dir && g_f32_entries[j].is_dir &&
                         k_strcmp(g_f32_entries[j].name, "..") == 0) swap = true;
                if (swap) {
                    fat32_entry_t tmp = g_f32_entries[i];
                    g_f32_entries[i] = g_f32_entries[j];
                    g_f32_entries[j] = tmp;
                }
            }
        }
        g_f32_count = raw;
        if (g_file_sel >= g_f32_count) g_file_sel = g_f32_count > 0 ? g_f32_count - 1 : 0;
    } else {
        g_f32_count = 0;
    }
    g_f32_loaded = true;
}

static bool notepad_ensure_buf(void) {
    if (!g_note_buf) {
        g_note_buf = (char *)kzalloc(NOTE_BUF_MAX);
        if (!g_note_buf) return false;
    }
    return true;
}

static void notepad_load_file(const char *name) {
    if (!notepad_ensure_buf()) return;
    k_strncpy(g_note_name, name, sizeof(g_note_name) - 1U);
    g_note_len = 0;
    g_note_buf[0] = '\0';
    g_note_name_ed = false;

    if (fat32_is_mounted()) {
        uint32_t outb = 0;
        if (fat32_read_file(g_note_name, g_note_buf, NOTE_BUF_MAX - 1U, &outb)) {
            g_note_buf[outb] = '\0';
            g_note_len = (int)outb;
            k_strcpy(g_note_msg, "Carregado do FAT32");
            return;
        }
    }

    int idx = ramfs_find(g_note_name);
    if (idx >= 0) {
        const ramfs_file_t *f = ramfs_get(idx);
        if (f) {
            uint32_t cp = f->size < (uint32_t)(NOTE_BUF_MAX - 1) ? f->size : (uint32_t)(NOTE_BUF_MAX - 1);
            memcpy(g_note_buf, f->data, cp);
            g_note_buf[cp] = '\0';
            g_note_len = (int)cp;
        }
        k_strcpy(g_note_msg, "Carregado (RAMFS)");
    } else {
        k_strcpy(g_note_msg, "Novo arquivo (nao salvo)");
    }
}

static void open_app(win_app_t app) {
    gui_release_pointer_lock();
    g_start_open = false;

    for (int i = 0; i < GUI_MAX_WINS; i++) {
        if (g_wins[i].open && g_wins[i].app == app) {
            g_wins[i].minimized = false;
            focus_win(i);
            return;
        }
    }

    int slot = -1;
    for (int i = 0; i < GUI_MAX_WINS; i++) {
        if (!g_wins[i].open) { slot = i; break; }
    }
    if (slot < 0) {
        slot = g_zorder[0];
        close_win(slot);
    }

    int sw = gfx_width(), sh = gfx_height();
    gui_win_t *w = &g_wins[slot];
    memset(w, 0, sizeof(*w));
    w->open = true;
    w->app  = app;

    int cascade = (g_zcount % 5) * 24;
    switch (app) {
        case WIN_BROWSER:
            (void)aex_ensure_loaded("CHROME.AEX");
            k_strcpy(w->title, "AetherChrome v" AETHER_VERSION_STR " - Navegador");
            w->w = sw > 900 ? 740 : 600;
            w->h = sh > 700 ? 520 : 400;
            w->x = (sw - w->w) / 2 + 30;
            w->y = 26;
            break;
        case WIN_FILES:
            k_strcpy(w->title, fat32_is_mounted() ? "Explorador de Arquivos (FAT32)" : "Explorador de Arquivos (RAMFS)");
            w->w = 640; w->h = 424;
            w->x = 130 + cascade; w->y = 50 + cascade;
            files_refresh();
            break;
        case WIN_NOTEPAD:
            k_strcpy(w->title, "Bloco de Notas");
            w->w = 540; w->h = 380;
            w->x = 190 + cascade; w->y = 75 + cascade;
            if (!g_note_buf || g_note_len == 0) notepad_load_file("NOTAS.TXT");
            break;
        case WIN_CALC:
            if (!aex_get_meta("CALC.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Calculadora");
                w->w = 296; w->h = 358;
            }
            w->x = 260 + cascade; w->y = 85 + cascade;
            break;
        case WIN_PAINT:
        case WIN_MINES:
        case WIN_VELHA:
            if (!aex_sub_meta("STUDIO.AEX", app, w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Studio Aether");
                w->w = 520; w->h = 400;
            }
            w->x = 220 + cascade; w->y = 65 + cascade;
            break;
        case WIN_MONITOR:
            k_strcpy(w->title, "Monitor de Hardware (C700)");
            w->w = 460; w->h = 340;
            w->x = 210 + cascade; w->y = 80 + cascade;
            break;
        case WIN_NET_OTA:
            k_strcpy(w->title, "Internet, USB Android & Update");
            w->w = 540; w->h = 420;
            w->x = 180 + cascade; w->y = 45 + cascade;
            k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
            g_ota_edit_len = (int)k_strlen(g_ota_edit);
            g_ota_editing = false;
            break;
        case WIN_MINICRAFT:
            if (!aex_get_meta("MINICRAF.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Minicraft Pro 8.2 (3D)");
            }
            w->w = sw > 900 ? 640 : 540;
            w->h = sh > 700 ? 440 : 370;
            w->x = (sw - w->w) / 2 + 12;
            w->y = 40;
            break;
        case WIN_TETRIS:
        case WIN_FLAPPY:
        case WIN_PIANO:
        case WIN_STOPWATCH:
        case WIN_CONVERTER:
            if (!aex_sub_meta("EXTRA.AEX", app, w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Extras Aether");
                w->w = 360; w->h = 380;
            }
            w->x = 230 + cascade;
            w->y = 70 + cascade;
            break;
        case WIN_SNAKE:
        case WIN_2048:
        case WIN_BREAKOUT:
        case WIN_PONG:
        case WIN_HEXVIEW:
        case WIN_CALENDAR:
        case WIN_FRACTAL:
        case WIN_BENCH:
            if (!aex_sub_meta("MORE.AEX", app, w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Jogos & Ferramentas");
                w->w = 420; w->h = 360;
            }
            w->x = 220 + cascade;
            w->y = 66 + cascade;
            break;
        case WIN_VIDA:
            if (!aex_get_meta("VIDA.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Jogo da Vida (Win32 C)");
                w->w = 476; w->h = 368;
            }
            w->x = 210 + cascade;
            w->y = 58 + cascade;
            break;
        case WIN_PORT2:
            if (!aex_get_meta("PORT2.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Ports GitHub (15 Jogos .AEX)");
                w->w = 640; w->h = 468;
            }
            w->x = 172 + cascade;
            w->y = 38 + cascade;
            break;
        case WIN_WINRAR:
            if (!aex_get_meta("WINRAR.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "AetherRAR (WinRAR-Style)");
                w->w = 540; w->h = 408;
            }
            w->x = 188 + cascade;
            w->y = 46 + cascade;
            break;
        case WIN_MPGAME:
            if (!aex_get_meta("MPGAME.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Jogos Online P2P (8 GitHub)");
                w->w = 644; w->h = 472;
            }
            w->x = 160 + cascade;
            w->y = 32 + cascade;
            break;
        case WIN_TOOLS:
            if (!aex_get_meta("TOOLS.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Ferramentas GitHub (15/15)");
                w->w = 640; w->h = 468;
            }
            w->x = 184 + cascade;
            w->y = 42 + cascade;
            break;
        case WIN_ARCADE:
            if (!aex_get_meta("ARCADE.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "DOOM 3D & Emulador SNES");
                w->w = 640; w->h = 468;
            }
            w->x = 172 + cascade;
            w->y = 34 + cascade;
            break;
        case WIN_STORE:
            if (!aex_get_meta("STORE.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Central de Downloads");
                w->w = 640; w->h = 468;
            }
            w->x = 192 + cascade;
            w->y = 40 + cascade;
            break;
        case WIN_DOOM:
            if (!aex_get_meta("DOOM.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "DOOM (id Software - Real)");
                w->w = 640; w->h = 436;
            }
            w->x = 152 + cascade;
            w->y = 26 + cascade;
            break;
        case WIN_CENTENA:
            if (!aex_get_meta("APPS100.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "100 Apps+ Suite (.AEX)");
                w->w = 640; w->h = 468;
            }
            w->x = 160 + cascade;
            w->y = 30 + cascade;
            break;
        case WIN_CS:
            if (!aex_get_meta("CS.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "CS 1.6 Clone (Demo IA - Nao e Valve)");
                w->w = 640; w->h = 468;
            } else {
                k_strcpy(w->title, "CS 1.6 Clone (Demo IA - Nao e Valve)");
            }
            w->x = 148 + cascade;
            w->y = 24 + cascade;
            break;
        case WIN_EXEPORTR:
            if (!aex_get_meta("EXEPORTR.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "AetherEXE - Portador .EXE");
                w->w = 640; w->h = 468;
            }
            w->x = 176 + cascade;
            w->y = 34 + cascade;
            break;
        case WIN_FOTOS:
            if (!aex_get_meta("FOTOS.AEX", w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Fotos & Camera UVC");
                w->w = 648; w->h = 458;
            }
            w->x = 142 + cascade;
            w->y = 28 + cascade;
            break;
        case WIN_DEVMGR:
            devmgr_get_meta(w->title, &w->w, &w->h);
            w->x = 212 + cascade;
            w->y = 58 + cascade;
            break;
        case WIN_WIFI:
            wifi_gui_get_meta(w->title, &w->w, &w->h);
            w->x = 228 + cascade;
            w->y = 64 + cascade;
            break;
        default:
            if (!aex_sub_meta("XPAPPS.AEX", app, w->title, &w->w, &w->h)) {
                k_strcpy(w->title, "Programa Aether");
                w->w = 460; w->h = 340;
            }
            w->x = 210 + cascade;
            w->y = 75 + cascade;
            break;
    }

    if (w->x + w->w > sw - 8) w->x = sw - w->w - 8;
    if (w->y + w->h > sh - TASKBAR_H - 8) w->y = sh - TASKBAR_H - w->h - 8;
    if (w->x < 4) w->x = 4;
    if (w->y < 4) w->y = 4;

    focus_win(slot);
}

void gui_open_app(win_app_t app) {
    open_app(app);
}

int gui_list_open_wins(gui_task_win_t *out, int max_out) {
    if (!out || max_out <= 0) return 0;
    int top_w = top_win_index();
    int cnt = 0;
    for (int zi = g_zcount - 1; zi >= 0 && cnt < max_out; zi--) {
        int wi = g_zorder[zi];
        if (!g_wins[wi].open) continue;
        out[cnt].idx       = wi;
        out[cnt].active    = (wi == top_w && !g_wins[wi].minimized);
        out[cnt].minimized = g_wins[wi].minimized;
        k_strncpy(out[cnt].title, g_wins[wi].title, 43U);
        cnt++;
    }
    return cnt;
}

void gui_focus_win_idx(int idx) {
    if (idx < 0 || idx >= GUI_MAX_WINS || !g_wins[idx].open) return;
    g_wins[idx].minimized = false;
    g_peek_all_min = false;
    focus_win(idx);
}

void gui_close_win_idx(int idx) {
    if (idx < 0 || idx >= GUI_MAX_WINS || !g_wins[idx].open) return;
    close_win(idx);
}

int gui_get_wallpaper_theme(void) {
    return g_wp_theme;
}

void gui_set_wallpaper_theme(int theme) {
    if (theme < 0 || theme >= WP_COUNT) theme = 0;
    if (theme == WP_PHOTO && !load_photo()) return;
    g_wp_theme = theme;
    g_wp_cached_id = -1;
    g_pz_msg = "";
    pz_save();
}

/* 0..7 = fundos, 8 = icones, 9 = brilho, 10 = fechar, 11..14 = fontes */
static void pz_rect(int i, int *x, int *y, int *w, int *h) {
    int px = (gfx_width() - 392) / 2, py = (gfx_height() - 344) / 2;
    if (i < WP_COUNT) {
        *x = px + 12 + (i % 4) * 94; *y = py + 40 + (i / 4) * 76; *w = 86; *h = 68;
    } else if (i >= 11 && i < 15) {
        *x = px + 12 + (i - 11) * 94; *y = py + 220; *w = 86; *h = 30;
    } else {
        *x = px + 12 + (i - 8) * 126; *y = py + 266; *w = 116; *h = 32;
    }
}

static void pz_draw(void) {
    int px = (gfx_width() - 392) / 2, py = (gfx_height() - 344) / 2;
    gfx_draw_shadow_soft(px, py, 392, 336);
    gfx_fill_rounded_rect(px, py, 392, 336, 6, RGB(241, 245, 249));
    gfx_draw_text_bold(px + 12, py + 12, "Personalizar \xC1rea de Trabalho", RGB(15, 23, 42));
    for (int i = 0; i < 8; i++) {
        int x, y, w, h;
        pz_rect(i, &x, &y, &w, &h);
        gfx_fill_grad_v(x, y, w, 48, g_wp_list[i].top, g_wp_list[i].mid);
        gfx_draw_text(x, y + 52, g_wp_list[i].name, RGB(15, 23, 42));
        if (i == g_wp_theme) {
            gfx_rect(x - 2, y - 2, w + 4, 52, RGB(234, 88, 12));
            gfx_rect(x - 1, y - 1, w + 2, 50, RGB(234, 88, 12));
        }
    }
    gfx_draw_text_bold(px + 12, py + 198, "Fonte do Sistema (AA / Bitmap):", RGB(15, 23, 42));
    int cur_f = gfx_get_font_style();
    for (int f = 0; f < FONT_STYLE_COUNT; f++) {
        int x, y, w, h;
        pz_rect(11 + f, &x, &y, &w, &h);
        bool on = (cur_f == f);
        gfx_fill_rounded_rect(x, y, w, h, 4, on ? RGB(37, 99, 235) : RGB(203, 213, 225));
        if (on) gfx_rect(x, y, w, h, RGB(29, 78, 216));
        const char *fn = gfx_font_style_name(f);
        int tw = (int)k_strlen(fn) * 8;
        gfx_draw_text_bold(x + (w - tw) / 2, y + 7, fn, on ? RGB(255, 255, 255) : RGB(15, 23, 42));
    }
    for (int i = 8; i < 11; i++) {
        int x, y, w, h;
        pz_rect(i, &x, &y, &w, &h);
        const char *l = i == 8 ? (g_icons_on ? "\xCD" "cones: sim" : "\xCD" "cones: n\xE3o")
                      : i == 9 ? (g_glow_on ? "Brilho: sim" : "Brilho: n\xE3o")
                      : "Fechar";
        gfx_fill_rounded_rect(x, y, w, h, 4, RGB(203, 213, 225));
        gfx_draw_text(x + 10, y + 8, l, RGB(15, 23, 42));
    }
    gfx_draw_text(px + 12, py + 310, g_pz_msg, RGB(185, 28, 28));
}

static void pz_click(int mx, int my) {
    for (int i = 0; i < 15; i++) {
        int x, y, w, h;
        pz_rect(i, &x, &y, &w, &h);
        if (mx < x || mx >= x + w || my < y || my >= y + h) continue;
        if (i < WP_COUNT) { gui_set_wallpaper_theme(i); return; }
        if (i >= 11) {
            gfx_set_font_style(i - 11);
            g_pz_msg = "";
            pz_save();
            return;
        }
        if (i == 10) { g_pz_open = false; return; }
        if (i == 8) { g_icons_on = !g_icons_on; g_sel_icon = -1; }
        else { g_glow_on = !g_glow_on; g_wp_cached_id = -1; }
        g_pz_msg = "";
        pz_save();
        return;
    }
}

/* ---------------- Win7-Style Glossy Custom Aether Icons ---------------- */
static void draw_pixel_icon(int ix, int iy, int idx, bool selected, bool hovered) {
    bool is_folder = (idx >= DESK_BUILTIN_COUNT);
    const char *label = is_folder ? g_desk_folders[idx - DESK_BUILTIN_COUNT].name : g_icons[idx].label;
    uint32_t badge_bg = is_folder ? RGB(217, 119, 6) : g_icons[idx].badge_bg;

    if (selected || hovered) {
        gfx_fill_rounded_rect_alpha(ix - 6, iy - 4, 84, 80, 6,
                                    selected ? RGB(59, 130, 246) : RGB(147, 197, 253),
                                    selected ? 115 : 55);
        gfx_rect(ix - 6, iy - 4, 84, 80, selected ? RGB(191, 219, 254) : RGB(186, 230, 253));
    }

    int bx = ix + 15;
    int by = iy + 3;
    if (is_folder) {
        /* Windows 7-style classic yellow desktop folder */
        gfx_fill_rounded_rect_alpha(bx + 2, by + 11, 40, 32, 4, RGB(4, 10, 22), 95);
        gfx_fill_rounded_rect(bx + 1, by + 7, 18, 9, 2, RGB(217, 119, 6));
        gfx_fill_rounded_rect(bx + 1, by + 12, 40, 29, 4, RGB(251, 191, 36));
        gfx_fill_grad_v_alpha(bx + 3, by + 14, 36, 12, RGB(255, 255, 255), RGB(254, 240, 138), 110);
        gfx_rect(bx + 1, by + 12, 40, 29, RGB(180, 83, 9));
        gfx_fill_rect(bx + 6, by + 17, 30, 2, RGB(254, 249, 195));
    } else {
        const dicon_t *ic = &g_icons[idx];
        gfx_fill_rounded_rect_alpha(bx + 2, by + 3, 42, 42, 8, RGB(4, 10, 22), 95);
        gfx_fill_rounded_rect(bx, by, 42, 42, 8, badge_bg);
        gfx_fill_grad_v_alpha(bx + 2, by + 2, 38, 16, RGB(255, 255, 255), RGB(220, 240, 255), 75);
        gfx_rect(bx + 1, by + 1, 40, 40, RGB(219, 234, 254));

        if (ic->app == WIN_BROWSER) {
            gfx_fill_circle(bx + 21, by + 21, 13, RGB(56, 189, 248));
            gfx_fill_circle(bx + 18, by + 18, 9, RGB(125, 211, 252));
            gfx_line(bx + 8, by + 21, bx + 34, by + 21, RGB(255, 255, 255));
            gfx_line(bx + 21, by + 8, bx + 21, by + 34, RGB(255, 255, 255));
            gfx_rect(bx + 13, by + 13, 16, 16, RGB(255, 255, 255));
        } else if (ic->app == WIN_FILES) {
            gfx_fill_rounded_rect(bx + 7, by + 9, 14, 7, 2, RGB(251, 191, 36));
            gfx_fill_rounded_rect(bx + 7, by + 13, 28, 20, 3, RGB(253, 224, 71));
            gfx_fill_rect(bx + 9, by + 15, 24, 3, RGB(254, 249, 195));
        } else if (ic->app == WIN_NOTEPAD) {
            gfx_fill_rounded_rect(bx + 9, by + 7, 24, 28, 2, RGB(255, 255, 255));
            gfx_fill_rect(bx + 9, by + 7, 24, 5, RGB(56, 189, 248));
            gfx_fill_rect(bx + 12, by + 15, 18, 2, RGB(51, 65, 85));
            gfx_fill_rect(bx + 12, by + 21, 18, 2, RGB(51, 65, 85));
            gfx_fill_rect(bx + 12, by + 27, 12, 2, RGB(51, 65, 85));
        } else if (ic->app == WIN_CALC) {
            gfx_fill_rect(bx + 9, by + 7, 24, 8, RGB(209, 250, 229));
            for (int r = 0; r < 2; r++)
                for (int c = 0; c < 3; c++)
                    gfx_fill_rect(bx + 10 + c * 8, by + 19 + r * 7, 6, 5, RGB(241, 245, 249));
        } else if (ic->app == WIN_PAINT) {
            gfx_fill_circle(bx + 21, by + 21, 12, RGB(253, 230, 138));
            gfx_fill_circle(bx + 16, by + 17, 3, RGB(220, 38, 38));
            gfx_fill_circle(bx + 25, by + 17, 3, RGB(37, 99, 235));
            gfx_fill_circle(bx + 21, by + 26, 3, RGB(22, 163, 74));
        } else if (ic->app == WIN_MINES) {
            gfx_fill_circle(bx + 21, by + 22, 9, RGB(15, 23, 42));
            gfx_fill_rect(bx + 20, by + 9, 3, 6, RGB(250, 204, 21));
        } else if (ic->app == WIN_VELHA) {
            gfx_fill_rect(bx + 16, by + 9, 2, 24, RGB(255, 255, 255));
            gfx_fill_rect(bx + 25, by + 9, 2, 24, RGB(255, 255, 255));
            gfx_fill_rect(bx + 9, by + 16, 24, 2, RGB(255, 255, 255));
            gfx_fill_rect(bx + 9, by + 25, 24, 2, RGB(255, 255, 255));
        } else if (ic->app == WIN_MONITOR) {
            gfx_fill_rounded_rect(bx + 7, by + 9, 28, 22, 3, RGB(15, 23, 42));
            gfx_line(bx + 10, by + 22, bx + 17, by + 14, RGB(52, 211, 153));
            gfx_line(bx + 17, by + 14, bx + 23, by + 24, RGB(52, 211, 153));
            gfx_line(bx + 23, by + 24, bx + 32, by + 14, RGB(52, 211, 153));
        } else if (ic->app == WIN_MINICRAFT) {
            gfx_fill_rect(bx + 7, by + 7, 28, 12, RGB(74, 222, 128));
            gfx_fill_rect(bx + 7, by + 19, 28, 16, RGB(134, 96, 67));
            gfx_fill_rect(bx + 11, by + 15, 6, 6, RGB(74, 222, 128));
            gfx_fill_rect(bx + 25, by + 15, 6, 6, RGB(74, 222, 128));
        } else if (ic->app == WIN_TETRIS) {
            gfx_fill_rect(bx + 11, by + 10, 8, 8, RGB(250, 204, 21));
            gfx_fill_rect(bx + 19, by + 10, 8, 8, RGB(250, 204, 21));
            gfx_fill_rect(bx + 19, by + 18, 8, 8, RGB(56, 189, 248));
            gfx_fill_rect(bx + 19, by + 26, 8, 8, RGB(248, 113, 113));
        } else if (ic->app == WIN_FLAPPY) {
            gfx_fill_circle(bx + 21, by + 21, 10, RGB(250, 204, 21));
            gfx_fill_rect(bx + 27, by + 19, 6, 4, RGB(234, 88, 12));
        } else if (ic->app == WIN_PIANO) {
            for (int k = 0; k < 4; k++) gfx_fill_rect(bx + 7 + k * 7, by + 9, 6, 24, RGB(255, 255, 255));
            gfx_fill_rect(bx + 11, by + 9, 4, 14, RGB(15, 23, 42));
            gfx_fill_rect(bx + 25, by + 9, 4, 14, RGB(15, 23, 42));
        } else if (ic->app == WIN_NET_OTA) {
            gfx_fill_circle(bx + 21, by + 19, 10, RGB(167, 243, 208));
            gfx_fill_rect(bx + 14, by + 29, 14, 5, RGB(255, 255, 255));
        } else if (ic->app == WIN_WIFI) {
            gfx_fill_rect(bx + 10, by + 25, 4, 8, RGB(255, 255, 255));
            gfx_fill_rect(bx + 16, by + 20, 4, 13, RGB(255, 255, 255));
            gfx_fill_rect(bx + 22, by + 14, 4, 19, RGB(255, 255, 255));
            gfx_fill_rect(bx + 28, by + 9,  4, 24, RGB(186, 230, 253));
        } else if (ic->app == WIN_CONTROL) {
            gfx_fill_circle(bx + 21, by + 21, 11, RGB(224, 242, 254));
            gfx_fill_circle(bx + 21, by + 21, 5, RGB(3, 105, 161));
            gfx_fill_rect(bx + 19, by + 6, 4, 5, RGB(224, 242, 254));
            gfx_fill_rect(bx + 19, by + 31, 4, 5, RGB(224, 242, 254));
            gfx_fill_rect(bx + 6, by + 19, 5, 4, RGB(224, 242, 254));
            gfx_fill_rect(bx + 31, by + 19, 5, 4, RGB(224, 242, 254));
        } else if (ic->app == WIN_PORT2) {
            gfx_fill_rounded_rect(bx + 6, by + 13, 30, 18, 5, RGB(240, 253, 244));
            gfx_fill_rect(bx + 11, by + 20, 8, 3, RGB(22, 101, 52));
            gfx_fill_rect(bx + 14, by + 17, 2, 9, RGB(22, 101, 52));
            gfx_fill_circle(bx + 28, by + 19, 2, RGB(220, 38, 38));
            gfx_fill_circle(bx + 31, by + 23, 2, RGB(37, 99, 235));
        } else if (ic->app == WIN_WINRAR) {
            /* Classic WinRAR purple/blue/green stacked books with gold belt */
            gfx_fill_rounded_rect(bx + 7, by + 8,  28, 7, 2, RGB(147, 51, 234));
            gfx_fill_rounded_rect(bx + 7, by + 17, 28, 7, 2, RGB(37, 99, 235));
            gfx_fill_rounded_rect(bx + 7, by + 26, 28, 7, 2, RGB(22, 163, 74));
            gfx_fill_rect(bx + 17, by + 8, 8, 25, RGB(234, 179, 8));
            gfx_fill_rect(bx + 19, by + 17, 4, 7, RGB(120, 53, 15));
        } else if (ic->app == WIN_MPGAME) {
            gfx_fill_circle(bx + 21, by + 18, 11, RGB(186, 230, 253));
            gfx_rect(bx + 13, by + 11, 16, 14, RGB(37, 99, 235));
            gfx_fill_rounded_rect(bx + 7, by + 23, 28, 13, 4, RGB(248, 250, 252));
            gfx_fill_circle(bx + 13, by + 29, 2, RGB(22, 163, 74));
            gfx_fill_circle(bx + 29, by + 29, 2, RGB(220, 38, 38));
        } else if (ic->app == WIN_TOOLS) {
            /* Crisp wrench + gear tool icon */
            gfx_fill_circle(bx + 21, by + 21, 12, RGB(226, 232, 240));
            gfx_fill_circle(bx + 21, by + 21, 6, RGB(16, 185, 129));
            gfx_fill_rect(bx + 18, by + 7, 6, 28, RGB(241, 245, 249));
            gfx_fill_rect(bx + 7, by + 18, 28, 6, RGB(241, 245, 249));
            gfx_fill_circle(bx + 21, by + 21, 4, RGB(15, 23, 42));
        } else if (ic->app == WIN_ARCADE) {
            /* Crisp gamepad / DOOM icon */
            gfx_fill_rounded_rect(bx + 6, by + 13, 30, 18, 6, RGB(248, 250, 252));
            gfx_fill_rect(bx + 11, by + 19, 8, 4, RGB(30, 41, 59));
            gfx_fill_rect(bx + 13, by + 17, 4, 8, RGB(30, 41, 59));
            gfx_fill_circle(bx + 27, by + 19, 2, RGB(220, 38, 38));
            gfx_fill_circle(bx + 31, by + 23, 2, RGB(124, 58, 237));
        } else if (ic->app == WIN_STORE) {
            /* Crisp download arrow + tray icon */
            gfx_fill_rect(bx + 18, by + 8, 6, 16, RGB(248, 250, 252));
            gfx_fill_rect(bx + 12, by + 19, 18, 4, RGB(248, 250, 252));
            gfx_fill_rect(bx + 15, by + 23, 12, 3, RGB(248, 250, 252));
            gfx_fill_rect(bx + 9, by + 29, 24, 5, RGB(74, 222, 128));
        } else if (ic->app == WIN_DOOM) {
            /* Classic bold DOOM emblem */
            gfx_fill_rounded_rect(bx + 5, by + 8, 32, 26, 4, RGB(127, 29, 29));
            gfx_draw_text_bold(bx + 8, by + 14, "DM", RGB(253, 224, 71));
            gfx_fill_rect(bx + 10, by + 28, 22, 3, RGB(239, 68, 68));
        } else if (ic->app == WIN_CENTENA) {
            /* Colorful 2x2 App Suite Matrix + 100+ badge */
            gfx_fill_rounded_rect(bx + 7,  by + 7,  13, 13, 3, RGB(56, 189, 248));
            gfx_fill_rounded_rect(bx + 22, by + 7,  13, 13, 3, RGB(34, 197, 94));
            gfx_fill_rounded_rect(bx + 7,  by + 22, 13, 13, 3, RGB(250, 204, 21));
            gfx_fill_rounded_rect(bx + 22, by + 22, 13, 13, 3, RGB(168, 85, 247));
            gfx_fill_rect(bx + 10, by + 12, 7, 3, RGB(255, 255, 255));
            gfx_fill_rect(bx + 25, by + 12, 7, 3, RGB(255, 255, 255));
            gfx_fill_rect(bx + 27, by + 10, 3, 7, RGB(255, 255, 255));
        } else if (ic->app == WIN_CS) {
            /* Counter-Strike tactical crosshair + CS badge */
            gfx_fill_rounded_rect(bx + 5, by + 8, 32, 26, 4, RGB(15, 23, 42));
            gfx_draw_text_bold(bx + 10, by + 14, "CS", RGB(250, 204, 21));
            gfx_line(bx + 26, by + 14, bx + 35, by + 14, RGB(74, 222, 128));
            gfx_line(bx + 30, by + 10, bx + 30, by + 18, RGB(74, 222, 128));
        } else if (ic->app == WIN_EXEPORTR) {
            /* EXE -> AEX converter badge */
            gfx_fill_rounded_rect(bx + 5, by + 8, 32, 26, 4, RGB(30, 27, 75));
            gfx_draw_text_bold(bx + 7, by + 14, "EXE", RGB(125, 211, 252));
            gfx_fill_rect(bx + 10, by + 29, 22, 3, RGB(74, 222, 128));
        } else if (ic->app == WIN_FOTOS) {
            /* Photo viewer icon: sky, sun, mountain */
            gfx_fill_rounded_rect(bx + 4, by + 7, 34, 28, 4, RGB(248, 250, 252));
            gfx_fill_rect(bx + 6, by + 9, 30, 22, RGB(56, 189, 248));
            gfx_fill_circle(bx + 14, by + 15, 3, RGB(250, 204, 21));
            gfx_fill_rect(bx + 6, by + 25, 30, 6, RGB(22, 163, 74));
            gfx_fill_rect(bx + 16, by + 20, 12, 6, RGB(21, 128, 61));
            gfx_fill_rect(bx + 19, by + 17, 6, 4, RGB(22, 101, 52));
        } else {
            gfx_draw_text_bold(bx + 10, by + 13, ">_", RGB(74, 222, 128));
        }
    }

    int lw = (int)k_strlen(label) * 8;
    int tx = ix + 36 - lw / 2;
    gfx_draw_text_shadow(tx, iy + 51, label, RGB(248, 250, 252), RGB(6, 12, 24));
}

/* ---------------- App Window Renderers ---------------- */
static void draw_ui_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    gfx_fill_grad_v_alpha(x + 1, y + 1, w - 2, h / 2, RGB(255, 255, 255), bg, 65);
    gfx_rect(x, y, w, h, RGB(130, 148, 168));
    int tw = (int)k_strlen(lbl) * 8;
    gfx_draw_text(x + (w - tw) / 2, y + (h - 16) / 2, lbl, fg);
}

static void draw_app_files(int cx, int cy, int cw, int ch) {
    gfx_fill_rect(cx, cy, cw, ch, RGB(248, 250, 252));
    gfx_fill_rect(cx, cy, cw, 34, RGB(226, 232, 240));
    draw_ui_btn(cx + 6,   cy + 5, 48, 24, "Abrir",   RGB(219, 234, 254), RGB(30, 58, 138));
    draw_ui_btn(cx + 58,  cy + 5, 50, 24, "Subir",   RGB(241, 245, 249), RGB(15, 23, 42));
    draw_ui_btn(cx + 112, cy + 5, 58, 24, "+Pasta",  RGB(254, 243, 199), RGB(146, 64, 14));
    draw_ui_btn(cx + 174, cy + 5, 46, 24, "+Arq",    RGB(187, 247, 208), RGB(21, 128, 61));
    draw_ui_btn(cx + 224, cy + 5, 56, 24, "Renom.",  RGB(241, 245, 249), RGB(30, 58, 138));
    draw_ui_btn(cx + 284, cy + 5, 56, 24, "Copiar",  RGB(241, 245, 249), RGB(30, 58, 138));
    draw_ui_btn(cx + 344, cy + 5, 58, 24, "Excluir", RGB(254, 226, 226), RGB(153, 27, 27));
    draw_ui_btn(cx + 406, cy + 5, 48, 24, "Editar",  RGB(224, 242, 254), RGB(14, 116, 144));
    draw_ui_btn(cx + 458, cy + 5, 68, 24, "Abr.Com", RGB(219, 234, 254), RGB(30, 58, 138));

    bool mounted = fat32_is_mounted();
    fat32_vol_info_t vi;
    fat32_get_vol_info(&vi);
    bool prot = mounted && disk_needs_confirmation(vi.dev_idx);
    draw_ui_btn(cx + cw - 104, cy + 5, 96, 24,
                !mounted ? "RAMFS" : (prot ? "HD Protegido" : "FAT32 R/W"),
                !mounted ? RGB(226, 232, 240) : (prot ? RGB(254, 215, 170) : RGB(187, 247, 208)),
                !mounted ? RGB(71, 85, 105) : (prot ? RGB(154, 52, 18) : RGB(21, 128, 61)));

    gfx_fill_rect(cx, cy + 34, cw, 22, RGB(241, 245, 249));
    gfx_fill_rect(cx, cy + 55, cw, 1, RGB(203, 213, 225));
    if (mounted) {
        char pinfo[104], cwdshort[48], fk[16];
        k_strncpy(cwdshort, fat32_getcwd(), sizeof(cwdshort) - 1U);
        k_strcpy(pinfo, vi.dev_name); k_strcat(pinfo, ":"); k_strcat(pinfo, cwdshort);
        k_strcat(pinfo, "  ("); k_utoa(vi.free_kb, fk, 10); k_strcat(pinfo, fk); k_strcat(pinfo, " KB livres)");
        gfx_draw_text_bold(cx + 10, cy + 38, pinfo, RGB(30, 58, 138));
    } else {
        gfx_draw_text_bold(cx + 10, cy + 38, "ramfs:/ (Modo memoria; selecione disco a esquerda)", RGB(100, 116, 139));
    }

    int box_y = cy + 62;
    int box_h = ch - 88;

    /* Left Sidebar: Quick Folders + ATA Disks */
    int side_w = 114;
    gfx_fill_rect(cx + 6, box_y, side_w, box_h, RGB(241, 245, 249));
    gfx_rect(cx + 6, box_y, side_w, box_h, RGB(203, 213, 225));
    gfx_draw_text_bold(cx + 12, box_y + 6, "Favoritos", RGB(51, 65, 85));
    static const char *sfav[3] = {"Raiz /", "/DOCS", "/SISTEMA"};
    for (int i = 0; i < 3; i++) {
        draw_ui_btn(cx + 10, box_y + 24 + i * 26, side_w - 8, 22, sfav[i], RGB(255, 255, 255), RGB(30, 58, 138));
    }
    gfx_draw_text_bold(cx + 12, box_y + 110, "Discos ATA", RGB(51, 65, 85));
    int dc = disk_count();
    for (int i = 0; i < dc && i < 4; i++) {
        const disk_dev_t *d = disk_get(i);
        if (!d) continue;
        char lbl[16];
        k_strcpy(lbl, d->name);
        if (mounted && vi.dev_idx == i) k_strcat(lbl, " *");
        draw_ui_btn(cx + 10, box_y + 130 + i * 26, side_w - 8, 22, lbl,
                    (mounted && vi.dev_idx == i) ? RGB(219, 234, 254) : RGB(255, 255, 255),
                    d->has_fat32 ? RGB(21, 128, 61) : RGB(100, 116, 139));
    }

    int list_x = cx + 126, list_w = 226;
    gfx_fill_rect(list_x, box_y, list_w, box_h, RGB(255, 255, 255));
    gfx_rect(list_x, box_y, list_w, box_h, RGB(203, 213, 225));

    int px = cx + 358, pw = cw - 364;
    gfx_fill_rect(px, box_y, pw, box_h, RGB(255, 255, 255));
    gfx_rect(px, box_y, pw, box_h, RGB(203, 213, 225));

    if (mounted) {
        if (!g_f32_loaded) files_refresh();
        for (int i = 0; i < g_f32_count; i++) {
            int ry = box_y + 4 + i * 22;
            if (ry + 20 > box_y + box_h - 4) break;
            bool sel = (i == g_file_sel);
            const fat32_entry_t *e = &g_f32_entries[i];
            if (sel) gfx_fill_rect(list_x + 2, ry, list_w - 4, 20, RGB(37, 99, 235));

            char row[28];
            if (e->is_dir) {
                char nm[20];
                k_strncpy(nm, e->name, sizeof(nm) - 1U);
                k_strcpy(row, "["); k_strcat(row, nm); k_strcat(row, "]");
            } else {
                k_strncpy(row, e->name, 20);
            }
            gfx_draw_text(list_x + 6, ry + 2, row,
                          sel ? RGB(255, 255, 255) : (e->is_dir ? RGB(180, 83, 9) : RGB(15, 23, 42)));

            char sb[12];
            if (e->is_dir) k_strcpy(sb, "DIR");
            else { k_utoa(e->size, sb, 10); k_strcat(sb, "B"); }
            gfx_draw_text(list_x + list_w - 48, ry + 2, sb, sel ? RGB(219, 234, 254) : RGB(100, 116, 139));
        }

        if (g_file_sel >= 0 && g_file_sel < g_f32_count) {
            const fat32_entry_t *se = &g_f32_entries[g_file_sel];
            gfx_draw_text_bold(px + 8, box_y + 6, se->name, RGB(30, 58, 138));
            gfx_fill_rect(px + 6, box_y + 26, pw - 12, 1, RGB(226, 232, 240));
            int ptop = box_y + 32;
            if (g_f32_renaming) {
                gfx_fill_rect(px + 8, ptop, pw - 16, 44, RGB(239, 246, 255));
                gfx_rect(px + 8, ptop, pw - 16, 44, RGB(37, 99, 235));
                gfx_draw_text_bold(px + 14, ptop + 4, "Renomear (Enter salva, Esc sai):", RGB(30, 58, 138));
                char rln[FAT32_MAX_NAME + 2];
                k_strcpy(rln, g_f32_ren_buf); k_strcat(rln, "_");
                gfx_draw_text_bold(px + 14, ptop + 22, rln, RGB(15, 23, 42));
                ptop += 52;
            }
            if (se->is_dir) {
                gfx_draw_text(px + 10, ptop + 4, "Pasta FAT32 real.", RGB(71, 85, 105));
                gfx_draw_text(px + 10, ptop + 24, "Clique 'Abrir' para entrar.", RGB(100, 116, 139));
            } else {
                if (g_f32_prev_sel != g_file_sel) {
                    uint32_t got = 0;
                    g_f32_preview[0] = '\0';
                    (void)fat32_read_file(se->name, g_f32_preview, sizeof(g_f32_preview) - 1U, &got);
                    g_f32_preview[got] = '\0';
                    g_f32_prev_size = got;
                    g_f32_prev_sel = g_file_sel;
                }
                gfx_set_clip(px + 8, ptop, pw - 16, box_y + box_h - ptop - 6);
                int curx = px + 8, cury = ptop;
                for (uint32_t j = 0; j < g_f32_prev_size; j++) {
                    char chh = g_f32_preview[j];
                    if (chh == '\n') { curx = px + 8; cury += 17; continue; }
                    if (k_isprint(chh)) {
                        gfx_draw_char(curx, cury, chh, RGB(30, 41, 59), 0, false);
                        curx += 8;
                        if (curx + 8 > px + pw - 8) { curx = px + 8; cury += 17; }
                    }
                }
                gfx_reset_clip();
            }
        }
    } else {
        int shown = 0, sel_real = -1;
        for (int i = 0; i < RAMFS_MAX_FILES; i++) {
            const ramfs_file_t *f = ramfs_get(i);
            if (!f || !f->used) continue;
            int ry = box_y + 4 + shown * 22;
            if (ry + 20 > box_y + box_h - 4) break;
            bool sel = (shown == g_file_sel);
            if (sel) {
                sel_real = i;
                gfx_fill_rect(list_x + 2, ry, list_w - 4, 20, RGB(37, 99, 235));
            }
            char row[28];
            k_strncpy(row, f->name, 20);
            gfx_draw_text(list_x + 6, ry + 2, row, sel ? RGB(255, 255, 255) : RGB(15, 23, 42));
            char sb[12];
            k_utoa(f->size, sb, 10); k_strcat(sb, "B");
            gfx_draw_text(list_x + list_w - 48, ry + 2, sb, sel ? RGB(219, 234, 254) : RGB(100, 116, 139));
            shown++;
        }
        if (sel_real >= 0) {
            const ramfs_file_t *sf = ramfs_get(sel_real);
            gfx_draw_text_bold(px + 8, box_y + 6, sf->name, RGB(30, 58, 138));
            gfx_fill_rect(px + 6, box_y + 26, pw - 12, 1, RGB(226, 232, 240));
            gfx_set_clip(px + 8, box_y + 32, pw - 16, box_h - 40);
            int curx = px + 8, cury = box_y + 32;
            for (uint32_t j = 0; j < sf->size && j < 420; j++) {
                char chh = (char)sf->data[j];
                if (chh == '\n') { curx = px + 8; cury += 17; continue; }
                if (k_isprint(chh)) {
                    gfx_draw_char(curx, cury, chh, RGB(30, 41, 59), 0, false);
                    curx += 8;
                    if (curx + 8 > px + pw - 8) { curx = px + 8; cury += 17; }
                }
            }
            gfx_reset_clip();
        }
    }

    gfx_draw_text(cx + 10, cy + ch - 20, g_f32_msg, RGB(71, 85, 105));

    if (g_ow_open) {
        int mw = 396;
        int mh = 68 + g_ow_count * 38 + 38;
        int mx = cx + (cw - mw) / 2;
        int my = cy + (ch - mh) / 2;
        if (mx < cx + 8) mx = cx + 8;
        if (my < cy + 36) my = cy + 36;
        gfx_fill_rect(mx + 4, my + 4, mw, mh, RGB(15, 23, 42));
        gfx_fill_rect(mx, my, mw, mh, RGB(248, 250, 252));
        gfx_rect(mx, my, mw, mh, RGB(37, 99, 235));
        gfx_fill_rect(mx + 1, my + 1, mw - 2, 28, RGB(30, 58, 138));
        gfx_draw_text_bold(mx + 10, my + 7, "Abrir com...", RGB(255, 255, 255));
        gfx_draw_text_bold(mx + 12, my + 36, g_ow_file, RGB(15, 23, 42));
        gfx_draw_text(mx + 12, my + 52, "Aplicativos compativeis:", RGB(100, 116, 139));
        for (int i = 0; i < g_ow_count; i++) {
            int ry = my + 68 + i * 38;
            gfx_fill_rect(mx + 10, ry, mw - 20, 32, RGB(255, 255, 255));
            gfx_rect(mx + 10, ry, mw - 20, 32, RGB(203, 213, 225));
            gfx_draw_text_bold(mx + 18, ry + 3, g_ow_opts[i].name, RGB(30, 58, 138));
            gfx_draw_text(mx + 18, ry + 17, g_ow_opts[i].desc, RGB(71, 85, 105));
        }
        draw_ui_btn(mx + mw - 92, my + mh - 30, 80, 22, "Cancelar", RGB(226, 232, 240), RGB(15, 23, 42));
    }

    if (g_hdd_modal) {
        int mw = 390, mh = 136;
        int mx = cx + (cw - mw) / 2, my = cy + (ch - mh) / 2;
        gfx_fill_rect(mx, my, mw, mh, RGB(255, 251, 235));
        gfx_rect(mx, my, mw, mh, RGB(180, 83, 9));
        gfx_fill_rect(mx, my, mw, 26, RGB(180, 83, 9));
        gfx_draw_text_bold(mx + 10, my + 5, "PROTECAO DE HD INTERNO", RGB(255, 255, 255));
        gfx_draw_text(mx + 12, my + 38, "Disco nao e midia Aether-x86 (protegido).", RGB(120, 53, 15));
        gfx_draw_text(mx + 12, my + 58, "Deseja liberar gravacao real FAT32 nele?", RGB(15, 23, 42));
        draw_ui_btn(mx + 16,  my + 90, 178, 30, "Sim, gravar no HD", RGB(254, 215, 170), RGB(154, 52, 18));
        draw_ui_btn(mx + 206, my + 90, 168, 30, "Cancelar (RO)",     RGB(226, 232, 240), RGB(15, 23, 42));
    }
}

static void draw_app_notepad(int cx, int cy, int cw, int ch) {
    if (!notepad_ensure_buf()) return;
    gfx_fill_rect(cx, cy, cw, ch, RGB(248, 250, 252));
    gfx_fill_rect(cx, cy, cw, 36, RGB(226, 232, 240));
    gfx_fill_rect(cx + 8, cy + 5, cw - 332, 24, g_note_name_ed ? RGB(255, 255, 255) : RGB(241, 245, 249));
    gfx_rect(cx + 8, cy + 5, cw - 332, 24, g_note_name_ed ? RGB(37, 99, 235) : RGB(148, 163, 184));
    gfx_draw_text_bold(cx + 14, cy + 9, g_note_name, RGB(15, 23, 42));
    draw_ui_btn(cx + cw - 318, cy + 5, 48, 24, "Novo", RGB(241, 245, 249), RGB(15, 23, 42));
    draw_ui_btn(cx + cw - 266, cy + 5, 56, 24, "Salvar", RGB(187, 247, 208), RGB(21, 128, 61));
    draw_ui_btn(cx + cw - 206, cy + 5, 56, 24, "Copiar", RGB(219, 234, 254), RGB(30, 58, 138));
    draw_ui_btn(cx + cw - 146, cy + 5, 58, 24, g_note_wrap ? "Quebra" : "Linha",
                g_note_wrap ? RGB(224, 242, 254) : RGB(241, 245, 249), RGB(15, 23, 42));
    draw_ui_btn(cx + cw - 84,  cy + 5, 36, 24, "^", RGB(241, 245, 249), RGB(15, 23, 42));
    draw_ui_btn(cx + cw - 44,  cy + 5, 36, 24, "v", RGB(241, 245, 249), RGB(15, 23, 42));

    gfx_fill_rect(cx + 8, cy + 42, cw - 16, ch - 70, RGB(255, 255, 255));
    gfx_rect(cx + 8, cy + 42, cw - 16, ch - 70, g_note_name_ed ? RGB(203, 213, 225) : RGB(59, 130, 246));

    gfx_set_clip(cx + 12, cy + 46, cw - 24, ch - 78);
    int vline = 0, total_lines = 1;
    int tx = cx + 14;
    int ty = cy + 48 - g_note_scroll * 17;
    for (int i = 0; i < g_note_len; i++) {
        char c = g_note_buf[i];
        if (c == '\n') {
            tx = cx + 14; ty += 17; vline++; total_lines++;
            continue;
        }
        if (ty >= cy + 32 && ty < cy + ch - 28) {
            gfx_draw_char(tx, ty, c, RGB(15, 23, 42), 0, false);
        }
        tx += 8;
        if (g_note_wrap && tx + 12 > cx + cw - 14) {
            tx = cx + 14; ty += 17; vline++; total_lines++;
        }
    }
    if (!g_note_name_ed && ty >= cy + 32 && ty < cy + ch - 28) {
        gfx_fill_rect(tx, ty, 2, 16, RGB(37, 99, 235));
    }
    gfx_reset_clip();

    gfx_draw_text(cx + 10, cy + ch - 22, g_note_msg, RGB(71, 85, 105));
    char st[40], nb[12];
    k_strcpy(st, "L:"); k_utoa((uint32_t)total_lines, nb, 10); k_strcat(st, nb);
    k_strcat(st, " C:"); k_utoa((uint32_t)g_note_len, nb, 10); k_strcat(st, nb);
    k_strcat(st, fat32_is_mounted() ? " | FAT32" : " | RAMFS");
    gfx_draw_text(cx + cw - 178, cy + ch - 22, st, RGB(30, 58, 138));
}

/* (Paint, Campo Minado e Velha agora executam externamente via STUDIO.AEX) */

static void draw_app_monitor(int cx, int cy, int cw, int ch) {
    gfx_fill_rect(cx, cy, cw, ch, RGB(248, 250, 252));
    const cpu_info_t *ci = cpu_get_info();
    const net_config_t *nc = net_get_config();

    gfx_draw_text_bold(cx + 14, cy + 12, "Sistema Operacional Aether-x86 v" AETHER_VERSION_STR, RGB(30, 58, 138));
    gfx_draw_text(cx + 14, cy + 36, "CPU:", RGB(100, 116, 139));
    gfx_draw_text_bold(cx + 68, cy + 36, ci->brand, RGB(15, 23, 42));

    char buf[64];
    k_strcpy(buf, "RAM Usavel (E820): ");
    char mb[16]; k_utoa(ci->ram_usable_kb / 1024U, mb, 10);
    k_strcat(buf, mb); k_strcat(buf, " MB  |  Resolucao VESA: ");
    char wbuf[8], hbuf[8];
    k_utoa((uint32_t)gfx_width(), wbuf, 10);
    k_utoa((uint32_t)gfx_height(), hbuf, 10);
    k_strcat(buf, wbuf); k_strcat(buf, "x"); k_strcat(buf, hbuf);
    gfx_draw_text(cx + 14, cy + 60, buf, RGB(15, 23, 42));

    gfx_fill_rect(cx + 14, cy + 84, cw - 28, 16, RGB(226, 232, 240));
    gfx_fill_rect(cx + 14, cy + 84, (cw - 28) / 3, 16, RGB(16, 185, 129));
    gfx_rect(cx + 14, cy + 84, cw - 28, 16, RGB(148, 163, 184));

    k_strcpy(buf, "Dispositivos PCI: ");
    k_utoa((uint32_t)pci_get_count(), mb, 10);
    k_strcat(buf, mb);
    k_strcat(buf, "  |  Uptime: ");
    k_utoa(timer_get_seconds(), mb, 10);
    k_strcat(buf, mb);
    k_strcat(buf, "s");
    gfx_draw_text(cx + 14, cy + 114, buf, RGB(15, 23, 42));

    gfx_draw_text(cx + 14, cy + 138, "Interface de Rede:", RGB(100, 116, 139));
    gfx_draw_text_bold(cx + 14, cy + 156, nc->nic_name, RGB(15, 118, 110));

    k_strcpy(buf, "HLT Idle Economizado: ");
    k_utoa(power_get_hlt_count(), mb, 10);
    k_strcat(buf, mb);
    gfx_draw_text(cx + 14, cy + 184, buf, RGB(71, 85, 105));

    draw_ui_btn(cx + 14, cy + ch - 42, 160, 28, "Testar Som (Beep)", RGB(219, 234, 254), RGB(30, 58, 138));
}

static void draw_app_net_ota(int cx, int cy, int cw, int ch) {
    gfx_fill_rect(cx, cy, cw, ch, RGB(248, 250, 252));
    const net_config_t *nc = net_get_config();
    const ota_info_t *oi = updater_get_last();

    gfx_draw_text_bold(cx + 14, cy + 10, "Internet (RJ-45 / Celular USB) & Atualizador OTA", RGB(30, 58, 138));
    draw_ui_btn(cx + cw - 114, cy + 6, 100, 22, "Wi-Fi C700", RGB(14, 165, 233), RGB(255, 255, 255));

    /* Network Card */
    gfx_fill_rect(cx + 14, cy + 32, cw - 28, 66, RGB(255, 255, 255));
    gfx_rect(cx + 14, cy + 32, cw - 28, 66, RGB(203, 213, 225));
    gfx_draw_text(cx + 22, cy + 38, "Interface:", RGB(100, 116, 139));
    gfx_draw_text_bold(cx + 112, cy + 38, nc->nic_name, RGB(15, 23, 42));

    char ipb[24], gwb[24], dnsb[24], line[72];
    k_format_ip(nc->ip, ipb);
    k_format_ip(nc->gateway, gwb);
    k_format_ip(nc->dns, dnsb);
    k_strcpy(line, "IP: "); k_strcat(line, ipb);
    k_strcat(line, "  GW: "); k_strcat(line, gwb);
    k_strcat(line, "  DNS: "); k_strcat(line, dnsb);
    gfx_draw_text(cx + 22, cy + 56, line, (nc->ip != 0 && net_link_up()) ? RGB(21, 128, 61) : RGB(180, 83, 9));
    {
        uint32_t txp = 0, rxp = 0, arp = 0;
        uint8_t phy = 0;
        char macb[24], dline[88], nb[12];
        net_get_debug_counts(&txp, &rxp, &arp, &phy);
        k_format_mac(nc->mac, macb);
        k_strcpy(dline, net_link_up() ? "LINK UP | MAC " : "SEM LINK | MAC ");
        k_strcat(dline, macb);
        k_strcat(dline, " | TX "); k_utoa(txp, nb, 10); k_strcat(dline, nb);
        k_strcat(dline, " RX "); k_utoa(rxp, nb, 10); k_strcat(dline, nb);
        k_strcat(dline, " PHY 0x"); k_utoa(phy, nb, 16); k_strcat(dline, nb);
        gfx_draw_text(cx + 22, cy + 74, dline, net_link_up() ? RGB(22, 163, 74) : RGB(185, 28, 28));
    }

    /* Connection triggers */
    draw_ui_btn(cx + 14,  cy + 104, 250, 26, "Acordar Celular USB + DHCP", RGB(209, 250, 229), RGB(6, 95, 70));
    draw_ui_btn(cx + 270, cy + 104, cw - 284, 26, "Obter IP Cabo RJ-45 (DHCP)", RGB(219, 234, 254), RGB(30, 58, 138));

    /* OTA URL Section */
    gfx_draw_text_bold(cx + 14, cy + 138, "URL do Manifesto OTA (Servidor de Atualizacao):", RGB(15, 23, 42));
    gfx_fill_rect(cx + 14, cy + 154, cw - 28, 24, RGB(255, 255, 255));
    gfx_rect(cx + 14, cy + 154, cw - 28, 24, g_ota_editing ? RGB(37, 99, 235) : RGB(148, 163, 184));
    gfx_set_clip(cx + 18, cy + 156, cw - 36, 20);
    int off = 0, mvis = (cw - 44) / 8;
    if (g_ota_edit_len > mvis && mvis > 4) off = g_ota_edit_len - mvis;
    gfx_draw_text(cx + 20, cy + 159, g_ota_edit + off, RGB(15, 23, 42));
    if (g_ota_editing) {
        int curx = cx + 20 + (g_ota_edit_len - off) * 8;
        gfx_fill_rect(curx, cy + 158, 2, 15, RGB(37, 99, 235));
    }
    gfx_reset_clip();

    /* Quick Presets Row */
    draw_ui_btn(cx + 14,  cy + 184, 120, 22, "Celular (GW)", RGB(241, 245, 249), RGB(30, 41, 59));
    draw_ui_btn(cx + 140, cy + 184, 120, 22, "Emulador v86", RGB(241, 245, 249), RGB(30, 41, 59));
    draw_ui_btn(cx + 266, cy + 184, 120, 22, "Rede Local", RGB(241, 245, 249), RGB(30, 41, 59));
    draw_ui_btn(cx + 392, cy + 184, cw - 406, 22, "Cloud AIS", RGB(254, 243, 199), RGB(146, 64, 14));

    /* Action Buttons */
    draw_ui_btn(cx + 14,  cy + 212, 160, 28, "1. Verificar Versao", RGB(37, 99, 235), RGB(255, 255, 255));
    draw_ui_btn(cx + 180, cy + 212, 180, 28, "2. Baixar & Gravar USB", RGB(22, 163, 74), RGB(255, 255, 255));
    draw_ui_btn(cx + 366, cy + 212, cw - 380, 28, "3. Forcar Gravacao", RGB(217, 119, 6), RGB(255, 255, 255));

    /* Status Card */
    gfx_fill_rect(cx + 14, cy + 248, cw - 28, 116, RGB(241, 245, 249));
    gfx_rect(cx + 14, cy + 248, cw - 28, 116, RGB(203, 213, 225));
    gfx_draw_text_bold(cx + 22, cy + 254, "Status OTA (v" AETHER_VERSION_STR " | Dual Payload: Kernel + Apps AEX):", RGB(15, 23, 42));
    gfx_draw_text(cx + 22, cy + 274, oi->last_msg, oi->status == OTA_STATUS_ERROR ? RGB(185, 28, 28) : RGB(30, 64, 175));

    if (oi->remote_version[0]) {
        char rline[80];
        k_strcpy(rline, "Versao Remota: v");
        k_strcat(rline, oi->remote_version);
        if (oi->changelog[0]) {
            k_strcat(rline, " - ");
            k_strcat(rline, oi->changelog);
        }
        gfx_draw_text(cx + 22, cy + 294, rline, RGB(15, 118, 110));
    } else {
        gfx_draw_text(cx + 22, cy + 294, "Clique em '1. Verificar Versao' para buscar novidades no servidor.", RGB(100, 116, 139));
    }

    gfx_draw_text(cx + 22, cy + 314, updater_get_disk_status_msg(),
                  updater_get_disk_status_code() == 1 ? RGB(22, 163, 74) : RGB(71, 85, 105));
    {
        char cline[96], hx[16];
        k_strcpy(cline, "CRC Kernel: ");
        if (updater_get_installed_crc32()) {
            k_utoa(updater_get_installed_crc32(), hx, 16);
            k_strcat(cline, hx);
        } else {
            k_strcat(cline, "n/a");
        }
        k_strcat(cline, " | CRC Apps: ");
        if (updater_get_installed_apkg_crc32()) {
            k_utoa(updater_get_installed_apkg_crc32(), hx, 16);
            k_strcat(cline, hx);
        } else {
            k_strcat(cline, "n/a");
        }
        gfx_draw_text(cx + 22, cy + 334, cline, RGB(100, 116, 139));
    }

    /* Bottom row */
    draw_ui_btn(cx + 14, cy + 372, 160, 26, "Abrir Navegador", RGB(255, 255, 255), RGB(30, 58, 138));
    gfx_draw_text(cx + 184, cy + 378, "Atualiza kernel + programas sem precisar regravar com cabo OTG!", RGB(71, 85, 105));
}

/* ---------------- Desktop Wallpaper (Aether Aurora Themes) ---------------- */
static inline uint32_t lerp_rgb(uint32_t c0, uint32_t c1, int num, int den) {
    if (den <= 0) return c0;
    if (num <= 0) return c0;
    if (num >= den) return c1;
    int r0 = (int)((c0 >> 16) & 0xFFU), g0 = (int)((c0 >> 8) & 0xFFU), b0 = (int)(c0 & 0xFFU);
    int r1 = (int)((c1 >> 16) & 0xFFU), g1 = (int)((c1 >> 8) & 0xFFU), b1 = (int)(c1 & 0xFFU);
    int r = r0 + ((r1 - r0) * num) / den;
    int g = g0 + ((g1 - g0) * num) / den;
    int b = b0 + ((b1 - b0) * num) / den;
    return RGB(r, g, b);
}

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* FUNDO.BMP na raiz da particao FAT32: 24 ou 32 bits, sem compressao */
static bool load_photo(void) {
    uint32_t n = 0;
    if (!g_photo) g_photo = (uint8_t *)kmalloc(WP_FILE_MAX);
    if (!g_photo) { g_pz_msg = "Sem memoria para a foto"; return false; }
    g_photo_w = 0;
    if (!fat32_read_file("FUNDO.BMP", g_photo, WP_FILE_MAX, &n) || n < 54) {
        g_pz_msg = "FUNDO.BMP nao encontrado";
        return false;
    }
    int w = (int)le32(g_photo + 18), h = (int)le32(g_photo + 22);
    int bpp = g_photo[28];
    uint32_t off = le32(g_photo + 10), comp = le32(g_photo + 30);
    int ah = h < 0 ? -h : h;
    if (g_photo[0] != 'B' || g_photo[1] != 'M' || (bpp != 24 && bpp != 32) || comp != 0 ||
        w <= 0 || w > 4096 || ah <= 0 || ah > 4096) {
        g_pz_msg = "Use BMP de 24 bits";
        return false;
    }
    int stride = ((w * bpp + 31) / 32) * 4;
    if (off >= n || (uint32_t)stride * (uint32_t)ah > n - off) {
        g_pz_msg = "Foto grande demais (max 4 MB)";
        return false;
    }
    g_photo_w = w; g_photo_h = h; g_photo_bpp = bpp / 8; g_photo_stride = stride; g_photo_off = off;
    return true;
}

static void pz_save(void) {
    uint8_t c[4] = { (uint8_t)g_wp_theme, g_icons_on ? 1 : 0, g_glow_on ? 1 : 0, (uint8_t)gfx_get_font_style() };
    if (!fat32_write_file("TEMA.CFG", c, 4)) g_pz_msg = "Nao consegui salvar";
}

static void pz_load(void) {
    uint8_t c[4];
    uint32_t n = 0;
    if (!fat32_read_file("TEMA.CFG", c, sizeof(c), &n) || n < 3) return;
    g_wp_theme = c[0] < WP_COUNT ? c[0] : 0;
    g_icons_on = c[1] != 0;
    g_glow_on  = c[2] != 0;
    if (n >= 4 && c[3] < FONT_STYLE_COUNT) gfx_set_font_style((int)c[3]);
    g_wp_cached_id = -1;
    if (g_wp_theme == WP_PHOTO && !load_photo()) g_wp_theme = 0;
}

static void draw_wallpaper(int sw, int ws_h) {
    uint32_t top_c, mid_c, bot_c, glow_c;
    top_c  = g_wp_list[g_wp_theme].top;
    mid_c  = g_wp_list[g_wp_theme].mid;
    bot_c  = g_wp_list[g_wp_theme].bot;
    glow_c = g_wp_list[g_wp_theme].glow;
    bool photo = g_wp_theme == WP_PHOTO && g_photo_w > 0;

    uint32_t *bb = gfx_backbuffer();
    size_t wp_bytes = (size_t)sw * (size_t)ws_h * sizeof(uint32_t);
    if (!g_wp_cache && cpu_get_info()->ram_usable_kb >= 65536U &&
        sw <= 1920 && ws_h <= 1080 && (uint64_t)wp_bytes <= 9U * 1024U * 1024U) {
        g_wp_cache = (uint32_t *)kmalloc(wp_bytes);
        g_wp_cached_id = -1;
    }

    if (g_wp_cache && (g_wp_cached_id != g_wp_theme || g_wp_cached_w != sw || g_wp_cached_h != ws_h)) {
        int half = ws_h / 2;
        if (half < 1) half = 1;
        for (int y = 0; y < ws_h; y++) {
            uint32_t base = (y < half)
                ? lerp_rgb(top_c, mid_c, y, half)
                : lerp_rgb(mid_c, bot_c, y - half, ws_h - half);
            uint32_t *row = g_wp_cache + y * sw;
            /* Soft horizontal aurora band & subtle crystal flare */
            int dy = y - (ws_h * 45) / 100;
            for (int x = 0; x < sw; x++) {
                int wave = ((x - sw / 3) * 18) / (sw > 0 ? sw : 1);
                int dist = dy + wave;
                if (dist < 0) dist = -dist;
                uint32_t px = base;
                if (photo) {
                    int ah = g_photo_h < 0 ? -g_photo_h : g_photo_h;
                    int sy = (y * ah) / ws_h;
                    if (g_photo_h > 0) sy = ah - 1 - sy;   /* BMP de baixo p/ cima */
                    const uint8_t *p = g_photo + g_photo_off + sy * g_photo_stride
                                     + ((x * g_photo_w) / sw) * g_photo_bpp;
                    row[x] = RGB(p[2], p[1], p[0]);
                    continue;
                }
                if (!g_glow_on) { row[x] = px; continue; }
                if (dist < 110) {
                    int a = ((110 - dist) * 58) / 110;
                    px = lerp_rgb(px, glow_c, a, 255);
                }
                int dx2 = (x - (sw * 72) / 100);
                int dy2 = (y - (ws_h * 28) / 100);
                int d2 = dx2 * dx2 + dy2 * dy2;
                if (d2 < 32400) {
                    int g = ((32400 - d2) * 44) / 32400;
                    px = lerp_rgb(px, RGB(224, 247, 255), g, 255);
                }
                row[x] = px;
            }
        }
        g_wp_cached_id = g_wp_theme;
        g_wp_cached_w  = sw;
        g_wp_cached_h  = ws_h;
    }

    if (g_wp_cache && bb && g_wp_cached_w == sw && g_wp_cached_h == ws_h) {
        memcpy(bb, g_wp_cache, wp_bytes);
    } else {
        int half = ws_h / 2;
        gfx_fill_grad_v(0, 0, sw, half, top_c, mid_c);
        gfx_fill_grad_v(0, half, sw, ws_h - half, mid_c, bot_c);
        if (g_glow_on) gfx_fill_grad_v_alpha(0, ws_h / 3, sw, ws_h / 4, glow_c, mid_c, 64);
    }

    /* Original geometric Aether crystal lines (ultra-subtle watermark emblem) */
    if (g_glow_on && !photo) {
    int cx0 = (sw * 74) / 100;
    int cy0 = (ws_h * 38) / 100;
    gfx_fill_circle_alpha(cx0, cy0, 92, glow_c, 22);
    gfx_fill_circle_alpha(cx0, cy0, 52, RGB(224, 242, 254), 24);
    gfx_line(cx0 - 64, cy0, cx0, cy0 - 64, RGB(186, 230, 253));
    gfx_line(cx0, cy0 - 64, cx0 + 64, cy0, RGB(186, 230, 253));
    gfx_line(cx0 + 64, cy0, cx0, cy0 + 64, RGB(186, 230, 253));
    gfx_line(cx0, cy0 + 64, cx0 - 64, cy0, RGB(186, 230, 253));

    }

    gfx_draw_text_shadow(sw - 344, ws_h - 24,
                         "Aether-x86 OS v" AETHER_VERSION_STR " | Aero 7",
                         RGB(224, 242, 254), RGB(6, 16, 36));
}

/* Draw subtle Win7 caption button (Min / Max / Close) */
static void draw_caption_btn(int x, int y, int w, int h, char glyph, bool is_close, bool active) {
    uint32_t top_c = is_close
        ? (active ? RGB(239, 96, 86) : RGB(192, 112, 112))
        : (active ? RGB(178, 214, 248) : RGB(180, 194, 212));
    uint32_t bot_c = is_close
        ? (active ? RGB(185, 28, 28) : RGB(148, 72, 72))
        : (active ? RGB(112, 164, 216) : RGB(138, 152, 172));

    gfx_fill_grad_v_alpha(x, y, w, h, top_c, bot_c, active ? 225 : 170);
    gfx_fill_rect_alpha(x + 1, y + 1, w - 2, h / 2 - 1, RGB(255, 255, 255), 88);
    gfx_rect(x, y, w, h, is_close ? RGB(127, 29, 29) : RGB(78, 118, 164));

    int gx = x + w / 2 - 4;
    int gy = y + h / 2 - 4;
    if (glyph == '_') {
        gfx_fill_rect(gx, gy + 6, 9, 2, RGB(255, 255, 255));
    } else if (glyph == 'M') {
        gfx_rect(gx, gy, 9, 8, RGB(255, 255, 255));
        gfx_fill_rect(gx, gy, 9, 2, RGB(255, 255, 255));
    } else if (glyph == 'R') {
        gfx_rect(gx + 2, gy, 7, 6, RGB(255, 255, 255));
        gfx_rect(gx, gy + 2, 7, 6, RGB(255, 255, 255));
    } else {
        gfx_line(gx, gy, gx + 8, gy + 8, RGB(255, 255, 255));
        gfx_line(gx + 8, gy, gx, gy + 8, RGB(255, 255, 255));
        gfx_line(gx + 1, gy, gx + 8, gy + 7, RGB(255, 255, 255));
        gfx_line(gx + 7, gy, gx, gy + 7, RGB(255, 255, 255));
    }
}

/* Helper to keep cascading Start menus inside viewport */
static inline int clamp_popup_x(int x, int w, int sw) {
    if (x + w > sw - 4) x = sw - w - 4;
    if (x < 4) x = 4;
    return x;
}

static void draw_win_client_contents(const gui_win_t *w, int cx, int cy, int cw, int ch, bool act) {
    gfx_rect(cx - 1, cy - 1, cw + 2, ch + 2, act ? RGB(180, 212, 245) : RGB(148, 163, 184));
    gfx_set_clip(cx, cy, cw, ch);
    switch (w->app) {
        case WIN_BROWSER: aex_sub_draw("CHROME.AEX", WIN_BROWSER, cx, cy, cw, ch, act ? 1 : 0); break;
        case WIN_FILES:   draw_app_files(cx, cy, cw, ch); break;
        case WIN_NOTEPAD: draw_app_notepad(cx, cy, cw, ch); break;
        case WIN_CALC:    aex_draw("CALC.AEX", cx, cy, cw, ch); break;
        case WIN_PAINT:
        case WIN_MINES:
        case WIN_VELHA:   aex_sub_draw("STUDIO.AEX", w->app, cx, cy, cw, ch, 0); break;
        case WIN_MONITOR: draw_app_monitor(cx, cy, cw, ch); break;
        case WIN_NET_OTA: draw_app_net_ota(cx, cy, cw, ch); break;
        case WIN_MINICRAFT: aex_draw("MINICRAF.AEX", cx, cy, cw, ch); break;
        case WIN_TETRIS:
        case WIN_FLAPPY:
        case WIN_PIANO:
        case WIN_STOPWATCH:
        case WIN_CONVERTER: aex_sub_draw("EXTRA.AEX", w->app, cx, cy, cw, ch, 0); break;
        case WIN_SNAKE:
        case WIN_2048:
        case WIN_BREAKOUT:
        case WIN_PONG:
        case WIN_HEXVIEW:
        case WIN_CALENDAR:
        case WIN_FRACTAL:
        case WIN_BENCH:     aex_sub_draw("MORE.AEX", w->app, cx, cy, cw, ch, 0); break;
        case WIN_VIDA:      aex_draw("VIDA.AEX", cx, cy, cw, ch); break;
        case WIN_PORT2:     aex_draw("PORT2.AEX", cx, cy, cw, ch); break;
        case WIN_WINRAR:    aex_draw("WINRAR.AEX", cx, cy, cw, ch); break;
        case WIN_MPGAME:    aex_draw("MPGAME.AEX", cx, cy, cw, ch); break;
        case WIN_TOOLS:     aex_draw("TOOLS.AEX", cx, cy, cw, ch); break;
        case WIN_ARCADE:    aex_draw("ARCADE.AEX", cx, cy, cw, ch); break;
        case WIN_STORE:     aex_draw("STORE.AEX", cx, cy, cw, ch); break;
        case WIN_DOOM:      aex_draw("DOOM.AEX", cx, cy, cw, ch); break;
        case WIN_CENTENA:   aex_draw("APPS100.AEX", cx, cy, cw, ch); break;
        case WIN_CS:        aex_draw("CS.AEX", cx, cy, cw, ch); break;
        case WIN_EXEPORTR:  aex_draw("EXEPORTR.AEX", cx, cy, cw, ch); break;
        case WIN_FOTOS:     aex_draw("FOTOS.AEX", cx, cy, cw, ch); break;
        case WIN_DEVMGR:    devmgr_draw(cx, cy, cw, ch); break;
        case WIN_WIFI:      wifi_gui_draw(cx, cy, cw, ch); break;
        default:            aex_sub_draw("XPAPPS.AEX", w->app, cx, cy, cw, ch, 0); break;
    }
    gfx_reset_clip();
}

static bool render_focused_client(int wi, int mx, int my, cursor_style_t cursor_style) {
    if (wi < 0 || wi >= GUI_MAX_WINS) return false;
    const gui_win_t *w = &g_wins[wi];
    if (!w->open || w->minimized) return false;
    int cx, cy, cw, ch;
    win_client_rect(w, &cx, &cy, &cw, &ch);
    draw_win_client_contents(w, cx, cy, cw, ch, true);
    gfx_present_rect(cx, cy, cw, ch, mx, my, cursor_style);
    return true;
}

/* ---------------- Full Frame Render (ETAPA 3: Win7 Aero) ---------------- */
static void render_desktop(int mx, int my, cursor_style_t cursor_style) {
    int sw = gfx_width();
    int sh = gfx_height();
    int ws_h = sh - TASKBAR_H;

    /* 1. Wallpaper */
    draw_wallpaper(sw, ws_h);

    /* 2. Desktop Icons & User Folders with Drag-on-Top */
    if (g_icons_on) {
        int total_ic = desk_total_items();
        for (int i = 0; i < total_ic; i++) {
            if (i == g_drag_ic) continue;
            int ix, iy;
            icon_rect(i, &ix, &iy);
            if (iy + 78 < ws_h) draw_pixel_icon(ix, iy, i, i == g_sel_icon, i == g_hov_icon);
        }
        if (g_drag_ic >= 0 && g_drag_ic < total_ic) {
            int ix, iy;
            icon_rect(g_drag_ic, &ix, &iy);
            draw_pixel_icon(ix, iy, g_drag_ic, true, true);
        }
    }

    /* 2b. Aero Snap Ghost Preview during titlebar drag */
    if (g_drag_win >= 0 && g_snap_preview != 0) {
        int sx = 4, sy = 4, swp = sw - 8, shp = ws_h - 8;
        if (g_snap_preview == 2) { swp = sw / 2 - 6; }
        else if (g_snap_preview == 3) { sx = sw / 2 + 2; swp = sw / 2 - 6; }
        gfx_fill_rounded_rect_alpha(sx, sy, swp, shp, 6, RGB(125, 211, 252), 75);
        gfx_rect(sx, sy, swp, shp, RGB(224, 242, 254));
        gfx_rect(sx + 1, sy + 1, swp - 2, shp - 2, RGB(56, 189, 248));
    }

    /* 3. Overlapping Translucent Aero Glass Windows */
    int top_w = top_win_index();
    for (int zi = 0; zi < g_zcount; zi++) {
        int wi = g_zorder[zi];
        const gui_win_t *w = &g_wins[wi];
        if (!w->open || w->minimized) continue;
        bool act = (wi == top_w);

        if (!w->maximized) {
            gfx_draw_shadow_soft(w->x, w->y, w->w, w->h);
        }
        gfx_draw_aero_glass(w->x, w->y, w->w, w->h,
                            act ? RGB(105, 175, 240) : RGB(152, 174, 198),
                            act ? 196 : 162, act);

        /* Title text (with crisp shadow on glass) */
        gfx_set_clip(w->x + 10, w->y + 4, w->w - 114, TITLEBAR_H - 6);
        gfx_draw_text_shadow(w->x + 12, w->y + 6, w->title,
                             act ? RGB(255, 255, 255) : RGB(226, 232, 240),
                             RGB(12, 24, 48));
        gfx_reset_clip();

        /* Win7 Caption Cluster: [_] [[]] [X] */
        int bx_end = w->x + w->w - WIN_BORDER;
        draw_caption_btn(bx_end - 92, w->y + 3, 26, 20, '_', false, act);
        draw_caption_btn(bx_end - 65, w->y + 3, 26, 20, w->maximized ? 'R' : 'M', false, act);
        draw_caption_btn(bx_end - 38, w->y + 3, 36, 20, 'X', true, act);

        /* Client Area */
        int cx, cy, cw, ch;
        win_client_rect(w, &cx, &cy, &cw, &ch);
        draw_win_client_contents(w, cx, cy, cw, ch, act);

        /* Bottom-right subtle resize grip dots */
        if (!w->maximized) {
            int gx = w->x + w->w - 11, gy = w->y + w->h - 11;
            gfx_line(gx + 2, gy + 8, gx + 8, gy + 2, RGB(224, 242, 254));
            gfx_line(gx + 5, gy + 8, gx + 8, gy + 5, RGB(224, 242, 254));
        }
    }

    /* 4. Win7 2-Column Glass Start Menu + Live Search & Cascading Programs */
    if (g_start_open) {
        int sm_x = 4, sm_w = 420;
        int sm_h = (ws_h >= 460) ? 446 : (ws_h - 12);
        int sm_y = sh - TASKBAR_H - sm_h - 4;
        int lx = sm_x + 8, lw = 246, lh = sm_h - 54;
        int ly = sm_y + 8;
        int rx = lx + lw + 8, rw = sm_w - lw - 24;

        gfx_draw_shadow_soft(sm_x, sm_y, sm_w, sm_h);
        gfx_draw_aero_glass(sm_x, sm_y, sm_w, sm_h, RGB(28, 58, 96), 222, true);

        /* Left Column: Clean White Rounded Panel */
        gfx_fill_rounded_rect(lx, ly, lw, lh, 5, RGB(255, 255, 255));
        gfx_rect(lx, ly, lw, lh, RGB(148, 184, 224));

        if (g_start_qlen > 0) {
            /* Live Search Results Mode */
            gfx_fill_rect(lx + 1, ly + 1, lw - 2, 24, RGB(239, 246, 255));
            char hdr[36];
            char nb[8];
            k_strcpy(hdr, "Busca (");
            k_itoa(g_start_rcount, nb);
            k_strcat(hdr, nb);
            k_strcat(hdr, " encontrados)");
            gfx_draw_text_bold(lx + 10, ly + 5, hdr, RGB(30, 64, 175));
            gfx_fill_rect(lx + 4, ly + 25, lw - 8, 1, RGB(219, 234, 254));

            if (g_start_rcount == 0) {
                gfx_draw_text(lx + 12, ly + 44, "Nenhum item encontrado.", RGB(100, 116, 139));
                gfx_draw_text(lx + 12, ly + 66, "Tente: chrome, calc, notas", RGB(148, 163, 184));
            } else {
                for (int i = 0; i < g_start_rcount; i++) {
                    int iy = ly + 30 + i * 42;
                    if (iy + 38 > ly + lh - 4) break;
                    bool sel = (i == g_start_rsel);
                    if (sel) {
                        gfx_fill_rounded_rect(lx + 4, iy, lw - 8, 38, 4, RGB(219, 234, 254));
                        gfx_rect(lx + 4, iy, lw - 8, 38, RGB(96, 165, 250));
                    }
                    uint32_t ic = g_start_res[i].is_dir ? RGB(234, 179, 8)
                                : g_start_res[i].is_file ? RGB(14, 116, 144)
                                : RGB(37, 99, 235);
                    gfx_fill_rounded_rect(lx + 10, iy + 8, 22, 22, 4, ic);
                    gfx_draw_text_bold(lx + 38, iy + 4, g_start_res[i].label, RGB(15, 23, 42));
                    gfx_draw_text(lx + 38, iy + 20, g_start_res[i].sub, RGB(100, 116, 139));
                }
            }
        } else {
            /* Pinned Apps + "Todos os Programas >" */
            static const struct {
                const char *label;
                win_app_t   app;
                uint32_t    color;
            } win7_pinned[8] = {
                { "AetherChrome (HTTPS)", WIN_BROWSER,   RGB(37, 99, 235) },
                { "Minicraft Pro 3D",     WIN_MINICRAFT, RGB(22, 163, 74) },
                { "Explorador (FAT32)",   WIN_FILES,     RGB(217, 119, 6) },
                { "Bloco de Notas",       WIN_NOTEPAD,   RGB(14, 116, 144) },
                { "Calculadora",          WIN_CALC,      RGB(71, 85, 105) },
                { "AetherPaint 32-bit",   WIN_PAINT,     RGB(192, 38, 211) },
                { "Tetris Pro",           WIN_TETRIS,    RGB(124, 58, 237) },
                { "AetherPiano (Som)",    WIN_PIANO,     RGB(15, 118, 110) },
            };

            int row_h = (lh - 46) / 8;
            if (row_h > 42) row_h = 42;
            for (int i = 0; i < 8; i++) {
                int iy = ly + 6 + i * row_h;
                gfx_fill_rounded_rect(lx + 10, iy + (row_h - 22) / 2, 22, 22, 4, win7_pinned[i].color);
                gfx_rect(lx + 11, iy + (row_h - 22) / 2 + 1, 20, 20, RGB(226, 232, 240));
                gfx_draw_text_bold(lx + 40, iy + (row_h - 14) / 2, win7_pinned[i].label, RGB(15, 23, 42));
            }

            int ap_y = ly + lh - 36;
            gfx_fill_rect(lx + 8, ap_y - 4, lw - 16, 1, RGB(203, 213, 225));
            if (g_submenu != SUBMENU_NONE) {
                gfx_fill_rounded_rect(lx + 4, ap_y, lw - 8, 30, 4, RGB(219, 234, 254));
            }
            gfx_fill_circle(lx + 20, ap_y + 15, 6, RGB(34, 197, 94));
            gfx_draw_text_bold(lx + 34, ap_y + 7, "Todos os Programas >", RGB(22, 101, 52));
        }

        /* Bottom-Left Search Input Box */
        int sbx = lx, sby = sm_y + sm_h - 38, sbw = lw, sbh = 28;
        gfx_fill_rounded_rect(sbx, sby, sbw, sbh, 4, RGB(255, 255, 255));
        gfx_rect(sbx, sby, sbw, sbh, RGB(59, 130, 246));
        gfx_set_clip(sbx + 4, sby + 2, sbw - 28, sbh - 4);
        if (g_start_qlen == 0) {
            gfx_draw_text(sbx + 8, sby + 6, "Pesquisar programas...", RGB(148, 163, 184));
        } else {
            int off = g_start_qlen > 22 ? (g_start_qlen - 22) : 0;
            gfx_draw_text(sbx + 8, sby + 6, g_start_query + off, RGB(15, 23, 42));
            int cx_cur = sbx + 8 + (g_start_qlen - off) * 8;
            if ((timer_get_ms() / 450U) % 2U == 0U) {
                gfx_fill_rect(cx_cur, sby + 5, 2, 17, RGB(37, 99, 235));
            }
        }
        gfx_reset_clip();
        /* Magnifier glyph */
        gfx_rect(sbx + sbw - 20, sby + 6, 10, 10, RGB(100, 116, 139));
        gfx_line(sbx + sbw - 11, sby + 15, sbx + sbw - 6, sby + 21, RGB(100, 116, 139));

        /* Right Column: Dark Translucent Places + User Profile */
        gfx_fill_rounded_rect(rx + rw / 2 - 22, ly + 4, 44, 44, 8, RGB(56, 189, 248));
        gfx_rect(rx + rw / 2 - 22, ly + 4, 44, 44, RGB(224, 242, 254));
        gfx_draw_text_scale(rx + rw / 2 - 8, ly + 12, "A", RGB(255, 255, 255), 2);
        gfx_draw_text_shadow(rx + 18, ly + 54, "Pedro | C700", RGB(255, 255, 255), RGB(8, 16, 32));
        gfx_fill_rect_alpha(rx + 6, ly + 74, rw - 12, 1, RGB(148, 197, 253), 120);

        static const char *right_places[7] = {
            "Arquivos FAT32", "Pasta /DOCS", "Painel de Controle",
            "Ger. Tarefas", "Internet & OTA", "Monitor Hardware", "Terminal"
        };
        for (int i = 0; i < 7; i++) {
            int ry = ly + 84 + i * 36;
            if (ry + 30 > sby - 6) break;
            gfx_fill_rounded_rect_alpha(rx + 2, ry, rw - 4, 28, 4, RGB(255, 255, 255), 22);
            gfx_draw_text_shadow(rx + 10, ry + 6, right_places[i], RGB(241, 245, 249), RGB(8, 16, 32));
        }

        /* Bottom-Right Shutdown & Reboot Buttons */
        draw_ui_btn(rx,            sby, 72, 28, "Deslig.", RGB(220, 38, 38), RGB(255, 255, 255));
        draw_ui_btn(rx + rw - 72,  sby, 72, 28, "Reinic.", RGB(37, 99, 235), RGB(255, 255, 255));

        /* --- Cascading Submenus ("Todos os Programas >") --- */
        if (g_submenu != SUBMENU_NONE) {
            int l1_w = 230, l1_h = 280;
            int l1_x = clamp_popup_x(sm_x + 258, l1_w, sw);
            int l1_y = sm_y + 110;
            gfx_draw_shadow_soft(l1_x, l1_y, l1_w, l1_h);
            gfx_fill_rect(l1_x, l1_y, l1_w, l1_h, RGB(255, 255, 255));
            gfx_rect(l1_x, l1_y, l1_w, l1_h, RGB(59, 130, 246));

            static const char *l1_labels[8] = {
                "Programas Principais   >",
                "Acessorios             >",
                "Jogos                  >",
                "-----------------------",
                "Internet Explorer 6",
                "Outlook Express",
                "Windows Media Player",
                "Windows Messenger"
            };
            for (int i = 0; i < 8; i++) {
                int iy = l1_y + 8 + i * 32;
                bool is_active = (i == 0 && (g_submenu == SUBMENU_PRINCIPAIS)) ||
                                 (i == 1 && (g_submenu >= SUBMENU_ACESSORIOS && g_submenu <= SUBMENU_SISTEMA)) ||
                                 (i == 2 && (g_submenu == SUBMENU_JOGOS));
                if (is_active) gfx_fill_rect(l1_x + 4, iy - 2, l1_w - 8, 28, RGB(219, 234, 254));
                if (i == 3) gfx_fill_rect(l1_x + 8, iy + 14, l1_w - 16, 1, RGB(226, 232, 240));
                else gfx_draw_text_bold(l1_x + 12, iy + 4, l1_labels[i], is_active ? RGB(30, 58, 138) : RGB(15, 23, 42));
            }

            if (g_submenu == SUBMENU_PRINCIPAIS) {
                int l2_w = 230, l2_h = 240;
                int l2_x = clamp_popup_x(l1_x + l1_w + 2, l2_w, sw);
                int l2_y = l1_y;
                gfx_draw_shadow_soft(l2_x, l2_y, l2_w, l2_h);
                gfx_fill_rect(l2_x, l2_y, l2_w, l2_h, RGB(255, 255, 255));
                gfx_rect(l2_x, l2_y, l2_w, l2_h, RGB(59, 130, 246));
                static const char *p_labels[7] = {
                    "Internet Explorer 6", "Outlook Express", "Windows Media Player",
                    "Windows Messenger", "Windows Movie Maker", "Assistencia Remota", "Tour pelo Sistema"
                };
                for (int i = 0; i < 7; i++) {
                    gfx_draw_text_bold(l2_x + 12, l2_y + 12 + i * 32, p_labels[i], RGB(30, 58, 138));
                }
            }

            if (g_submenu >= SUBMENU_ACESSORIOS && g_submenu <= SUBMENU_SISTEMA) {
                int l2_w = 246, l2_h = 450;
                int l2_x = clamp_popup_x(l1_x + l1_w + 2, l2_w, sw);
                int l2_y = l1_y - 60;
                if (l2_y < 4) l2_y = 4;
                gfx_draw_shadow_soft(l2_x, l2_y, l2_w, l2_h);
                gfx_fill_rect(l2_x, l2_y, l2_w, l2_h, RGB(255, 255, 255));
                gfx_rect(l2_x, l2_y, l2_w, l2_h, RGB(59, 130, 246));

                static const char *acc_cats[4] = {
                    "Entretenimento         >", "Acessibilidade         >",
                    "Comunicacoes           >", "Ferramentas do Sistema >"
                };
                for (int i = 0; i < 4; i++) {
                    int iy = l2_y + 8 + i * 30;
                    bool cat_act = (i == 0 && g_submenu == SUBMENU_ENTRETENIMENTO) ||
                                   (i == 1 && g_submenu == SUBMENU_ACESSIBILIDADE) ||
                                   (i == 2 && g_submenu == SUBMENU_COMUNICACOES) ||
                                   (i == 3 && g_submenu == SUBMENU_SISTEMA);
                    if (cat_act) gfx_fill_rect(l2_x + 4, iy - 2, l2_w - 8, 26, RGB(219, 234, 254));
                    gfx_draw_text_bold(l2_x + 12, iy + 4, acc_cats[i], cat_act ? RGB(30, 58, 138) : RGB(15, 23, 42));
                }
                gfx_fill_rect(l2_x + 8, l2_y + 130, l2_w - 16, 1, RGB(203, 213, 225));

                static const char *acc_general[10] = {
                    "Bloco de Notas", "WordPad", "Paint", "Calculadora",
                    "Catalogo de Enderecos", "Prompt de Comando", "Explorador FAT32", "Sincronizar",
                    "AetherRAR (WinRAR)", "Ferramentas GitHub (15)"
                };
                for (int i = 0; i < 10; i++) {
                    uint32_t col = (i == 8) ? RGB(88, 28, 135) : (i == 9) ? RGB(21, 128, 61) : RGB(15, 23, 42);
                    gfx_draw_text(l2_x + 12, l2_y + 142 + i * 30, acc_general[i], col);
                }

                if (g_submenu == SUBMENU_ENTRETENIMENTO) {
                    int l3_w = 200, l3_h = 76;
                    int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y + 8;
                    gfx_draw_shadow_soft(l3_x, l3_y, l3_w, l3_h);
                    gfx_fill_rect(l3_x, l3_y, l3_w, l3_h, RGB(255, 255, 255));
                    gfx_rect(l3_x, l3_y, l3_w, l3_h, RGB(59, 130, 246));
                    gfx_draw_text_bold(l3_x + 12, l3_y + 10, "Controle de Volume", RGB(30, 58, 138));
                    gfx_draw_text_bold(l3_x + 12, l3_y + 42, "Gravador de Som", RGB(30, 58, 138));
                } else if (g_submenu == SUBMENU_ACESSIBILIDADE) {
                    int l3_w = 230, l3_h = 168;
                    int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y + 38;
                    gfx_draw_shadow_soft(l3_x, l3_y, l3_w, l3_h);
                    gfx_fill_rect(l3_x, l3_y, l3_w, l3_h, RGB(255, 255, 255));
                    gfx_rect(l3_x, l3_y, l3_w, l3_h, RGB(59, 130, 246));
                    static const char *accl[5] = {
                        "Ampliador (Lupa)", "Assistente Acessibilidade",
                        "Gerenciador Utilitarios", "Narrador", "Teclado Virtual"
                    };
                    for (int k = 0; k < 5; k++) gfx_draw_text_bold(l3_x + 12, l3_y + 10 + k * 30, accl[k], RGB(30, 58, 138));
                } else if (g_submenu == SUBMENU_COMUNICACOES) {
                    int l3_w = 250, l3_h = 168;
                    int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y + 68;
                    gfx_draw_shadow_soft(l3_x, l3_y, l3_w, l3_h);
                    gfx_fill_rect(l3_x, l3_y, l3_w, l3_h, RGB(255, 255, 255));
                    gfx_rect(l3_x, l3_y, l3_w, l3_h, RGB(59, 130, 246));
                    static const char *coml[5] = {
                        "Assistente de Rede", "Nova Conexao",
                        "Area de Trabalho Remota", "HyperTerminal", "NetMeeting"
                    };
                    for (int k = 0; k < 5; k++) gfx_draw_text_bold(l3_x + 12, l3_y + 10 + k * 30, coml[k], RGB(30, 58, 138));
                } else if (g_submenu == SUBMENU_SISTEMA) {
                    int l3_w = 250, l3_h = 404;
                    int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y - 16;
                    if (l3_y < 8) l3_y = 8;
                    gfx_draw_shadow_soft(l3_x, l3_y, l3_w, l3_h);
                    gfx_fill_rect(l3_x, l3_y, l3_w, l3_h, RGB(255, 255, 255));
                    gfx_rect(l3_x, l3_y, l3_w, l3_h, RGB(59, 130, 246));
                    static const char *sisl[14] = {
                        "Assistente FAST", "Backup", "Central de Seguranca",
                        "Desfragmentador de Disco", "Informacoes do Sistema",
                        "Limpeza de Disco", "Mapa de Caracteres",
                        "Restauracao do Sistema", "Tarefas Agendadas",
                        "Inspetor Hexadecimal", "Calendario RTC",
                        "Fractais 32-bit", "Benchmark CPU / RAM",
                        "Drivers & Hardware (C700)"
                    };
                    for (int k = 0; k < 14; k++) gfx_draw_text_bold(l3_x + 12, l3_y + 8 + k * 28, sisl[k], k >= 9 ? RGB(21, 128, 61) : RGB(30, 58, 138));
                }
            }

            if (g_submenu == SUBMENU_JOGOS) {
                int l2_w = 246, l2_h = 408;
                int l2_x = clamp_popup_x(l1_x + l1_w + 2, l2_w, sw), l2_y = l1_y - 12;
                gfx_draw_shadow_soft(l2_x, l2_y, l2_w, l2_h);
                gfx_fill_rect(l2_x, l2_y, l2_w, l2_h, RGB(255, 255, 255));
                gfx_rect(l2_x, l2_y, l2_w, l2_h, RGB(59, 130, 246));
                static const char *jogos[14] = {
                    "Campo Minado", "Copas", "FreeCell",
                    "Paciencia", "Paciencia Spider",
                    "3D Pinball - Space", "Jogos Online (MSN)",
                    "Snake Pro", "2048 Puzzle",
                    "Breakout Arcade", "Pong Classic",
                    "Jogo da Vida (Win32 C)",
                    "Ports GitHub (15 Jogos)",
                    "Jogos Online P2P (8)"
                };
                for (int i = 0; i < 14; i++) {
                    gfx_draw_text_bold(l2_x + 12, l2_y + 10 + i * 28, jogos[i], i >= 7 ? RGB(21, 128, 61) : RGB(30, 58, 138));
                }
            }
        }
    }

    /* 4b. Desktop Right-Click Context Menu */
    if (g_ctx_open) {
        int n_items = g_ctx_folder_idx >= 0 ? 4 : 8;
        int cw_m = 216, ch_m = 12 + n_items * 26;
        int cx_m = g_ctx_x, cy_m = g_ctx_y;
        if (cx_m + cw_m > sw - 4) cx_m = sw - cw_m - 4;
        if (cy_m + ch_m > ws_h - 4) cy_m = ws_h - ch_m - 4;
        gfx_draw_shadow_soft(cx_m, cy_m, cw_m, ch_m);
        gfx_fill_rounded_rect(cx_m, cy_m, cw_m, ch_m, 4, RGB(248, 250, 252));
        gfx_rect(cx_m, cy_m, cw_m, ch_m, RGB(148, 163, 184));
        if (g_ctx_folder_idx >= 0) {
            static const char *f_items[4] = {
                "Abrir Pasta",
                "Excluir Pasta",
                "Organizar Icones",
                "Personalizar..."
            };
            for (int i = 0; i < 4; i++) {
                int iy = cy_m + 6 + i * 26;
                if (i == 2) gfx_fill_rect(cx_m + 8, iy - 2, cw_m - 16, 1, RGB(226, 232, 240));
                gfx_draw_text(cx_m + 14, iy + 4, f_items[i], i == 1 ? RGB(153, 27, 27) : RGB(15, 23, 42));
            }
        } else {
            static const char *ctx_items[8] = {
                "Nova Pasta",
                "Organizar Icones",
                "Meu PC (Arquivos)",
                "Painel de Controle",
                "Gerenciador de Tarefas",
                "Abrir Terminal Shell",
                "Novo Bloco de Notas",
                "Personalizar..."
            };
            for (int i = 0; i < 8; i++) {
                int iy = cy_m + 6 + i * 26;
                if (i == 2 || i == 6) gfx_fill_rect(cx_m + 8, iy - 2, cw_m - 16, 1, RGB(226, 232, 240));
                gfx_draw_text(cx_m + 14, iy + 4, ctx_items[i], i == 0 ? RGB(30, 58, 138) : RGB(15, 23, 42));
            }
        }
    }

    /* 5. Windows 7 Translucent Superbar (Taskbar) */
    int ty = sh - TASKBAR_H;
    gfx_draw_aero_glass(0, ty, sw, TASKBAR_H, RGB(14, 34, 62), 210, true);

    /* Original Aether Crystal Orb (Start Button) */
    int orb_x = 26, orb_y = ty + 21;
    gfx_fill_circle_alpha(orb_x, orb_y, 19, RGB(186, 230, 253), g_start_open ? 210 : 120);
    gfx_fill_circle(orb_x, orb_y, 17, g_start_open ? RGB(14, 116, 214) : RGB(15, 92, 168));
    gfx_fill_circle_alpha(orb_x, orb_y - 5, 11, RGB(125, 211, 252), 140);
    /* Custom 4-crystal Aether diamond emblem */
    gfx_fill_rounded_rect(orb_x - 7, orb_y - 7, 6, 6, 1, RGB(56, 189, 248));
    gfx_fill_rounded_rect(orb_x + 1, orb_y - 7, 6, 6, 1, RGB(52, 211, 153));
    gfx_fill_rounded_rect(orb_x - 7, orb_y + 1, 6, 6, 1, RGB(167, 139, 250));
    gfx_fill_rounded_rect(orb_x + 1, orb_y + 1, 6, 6, 1, RGB(251, 191, 36));

    /* Superbar Window Buttons + Floating Aero Peek Thumbnail */
    int tray_x = sw - 266;
    int open_n = 0;
    for (int i = 0; i < GUI_MAX_WINS; i++) if (g_wins[i].open) open_n++;
    int tw = 148;
    if (open_n > 0) {
        int avail = tray_x - 58;
        int fit = (avail / open_n) - 6;
        if (fit < tw) tw = fit;
        if (tw < 84) tw = 84;
    }

    int tx = 54;
    int peek_x = -1, peek_win = -1;
    for (int i = 0; i < GUI_MAX_WINS; i++) {
        if (!g_wins[i].open) continue;
        if (tx + tw > tray_x - 4) break;
        bool act = (i == top_w && !g_wins[i].minimized);
        bool hov = (i == g_hov_tb_win);
        uint32_t bg = act ? RGB(96, 165, 250) : (hov ? RGB(147, 197, 253) : RGB(71, 85, 105));
        gfx_fill_rounded_rect_alpha(tx, ty + 5, tw, TASKBAR_H - 10, 4, bg, act ? 195 : (hov ? 140 : 95));
        gfx_fill_rect_alpha(tx + 2, ty + 6, tw - 4, 8, RGB(255, 255, 255), act ? 80 : 40);
        gfx_rect(tx, ty + 5, tw, TASKBAR_H - 10, act ? RGB(224, 242, 254) : RGB(100, 140, 180));
        if (act) {
            gfx_fill_rect(tx + 4, ty + TASKBAR_H - 7, tw - 8, 2, RGB(56, 189, 248));
        }

        int max_chars = (tw - 14) / 8;
        if (max_chars < 4) max_chars = 4;
        if (max_chars > 17) max_chars = 17;
        char short_t[18];
        k_strncpy(short_t, g_wins[i].title, (size_t)max_chars + 1U);
        gfx_draw_text_shadow(tx + 7, ty + 13, short_t, RGB(255, 255, 255), RGB(10, 20, 38));

        if (hov && !g_start_open) {
            peek_win = i;
            peek_x = tx;
        }
        tx += tw + 6;
    }

    if (peek_win >= 0 && peek_x >= 0) {
        int pw = 186, ph = 112;
        int px = peek_x;
        if (px + pw > sw - 16) px = sw - pw - 16;
        int py = ty - ph - 8;
        const gui_win_t *pw_win = &g_wins[peek_win];
        gfx_draw_shadow_soft(px, py, pw, ph);
        gfx_draw_aero_glass(px, py, pw, ph, RGB(42, 86, 138), 220, true);
        gfx_set_clip(px + 8, py + 6, pw - 34, 18);
        gfx_draw_text_shadow(px + 8, py + 6, pw_win->title, RGB(255, 255, 255), RGB(8, 16, 32));
        gfx_reset_clip();
        draw_caption_btn(px + pw - 24, py + 5, 18, 16, 'X', true, true);
        gfx_fill_rounded_rect(px + 10, py + 28, pw - 20, ph - 48, 3, RGB(248, 250, 252));
        gfx_fill_grad_v(px + 10, py + 28, pw - 20, 12, RGB(37, 99, 235), RGB(29, 78, 216));
        char dims[28], wb[8], hb[8];
        k_utoa((uint32_t)pw_win->w, wb, 10);
        k_utoa((uint32_t)pw_win->h, hb, 10);
        k_strcpy(dims, wb); k_strcat(dims, "x"); k_strcat(dims, hb);
        k_strcat(dims, pw_win->minimized ? " (Min)" : " (Ativa)");
        gfx_draw_text(px + 18, py + 54, dims, RGB(30, 58, 138));
        gfx_draw_text(px + 14, py + ph - 16, "Clique p/ focar", RGB(203, 213, 225));
    }

    /* Tray: Sound, Wi-Fi, Network, 2-Line Clock+Date, and Show Desktop Sliver */
    draw_ui_btn(sw - 260, ty + 8, 36, 26, "Som", RGB(30, 58, 96), RGB(224, 242, 254));

    const c700_hw_t *chw = c700_get_hw();
    const usb_wifi_info_t *uw = usb_wifi_get_info();
    const net_config_t *nc = net_get_config();
    bool net_on = (nc->ip != 0 && net_link_up());
    uint32_t wf_col = ((chw->wifi_ok && chw->wifi_rf_on) || (uw && uw->present && uw->fw_ready))
                      ? RGB(34, 197, 94)
                      : ((uw && uw->present) || net_on ? RGB(56, 189, 248) : RGB(245, 158, 11));
    gfx_fill_rounded_rect_alpha(sw - 220, ty + 8, 58, 26, 3, RGB(30, 58, 96), 175);
    gfx_rect(sw - 220, ty + 8, 58, 26, RGB(100, 148, 196));
    gfx_fill_rect(sw - 215, ty + 23, 2, 4, wf_col);
    gfx_fill_rect(sw - 211, ty + 19, 2, 8, wf_col);
    gfx_fill_rect(sw - 207, ty + 15, 2, 12, wf_col);
    gfx_draw_text(sw - 202, ty + 13, "Wi-Fi", RGB(241, 245, 249));

    gfx_fill_rounded_rect_alpha(sw - 158, ty + 8, 52, 26, 3, RGB(30, 58, 96), 170);
    gfx_rect(sw - 158, ty + 8, 52, 26, RGB(100, 148, 196));
    gfx_fill_circle(sw - 148, ty + 21, 4, net_on ? RGB(34, 197, 94) : RGB(245, 158, 11));
    gfx_draw_text(sw - 139, ty + 13, "Net", RGB(241, 245, 249));

    rtc_time_t rt;
    rtc_read(&rt);
    char clk[12], dstr[14];
    rtc_format_time(&rt, clk);
    rtc_format_date(&rt, dstr);
    gfx_draw_text_shadow(sw - 98, ty + 5, clk, RGB(248, 250, 252), RGB(8, 16, 32));
    gfx_draw_text_shadow(sw - 98, ty + 22, dstr, RGB(203, 213, 225), RGB(8, 16, 32));

    /* Show Desktop Glass Sliver (far right) */
    gfx_fill_grad_v_alpha(sw - 14, ty + 1, 14, TASKBAR_H - 1, RGB(148, 197, 253), RGB(59, 130, 246), 105);
    gfx_rect(sw - 14, ty + 1, 14, TASKBAR_H - 1, RGB(186, 230, 253));

    if (g_pz_open) pz_draw();
    gfx_present_full(mx, my, cursor_style);
}

/* ---------------- Mouse Interactions per App ---------------- */

static bool app_uses_xpapps(win_app_t app) {
    if (app == WIN_NONE || app == WIN_BROWSER || app == WIN_FILES ||
        app == WIN_NOTEPAD || app == WIN_CALC || app == WIN_PAINT ||
        app == WIN_MINES || app == WIN_VELHA || app == WIN_MONITOR ||
        app == WIN_NET_OTA || app == WIN_MINICRAFT ||
        app == WIN_TETRIS || app == WIN_FLAPPY || app == WIN_PIANO ||
        app == WIN_STOPWATCH || app == WIN_CONVERTER ||
        (app >= WIN_SNAKE && app <= WIN_BENCH) ||
        app == WIN_VIDA || app == WIN_PORT2 || app == WIN_WINRAR ||
        app == WIN_MPGAME || app == WIN_TOOLS || app == WIN_ARCADE ||
        app == WIN_STORE || app == WIN_DOOM || app == WIN_CENTENA ||
        app == WIN_CS || app == WIN_EXEPORTR || app == WIN_FOTOS ||
        app == WIN_DEVMGR || app == WIN_WIFI) {
        return false;
    }
    return true;
}

static bool handle_app_mouse(gui_win_t *w, const mouse_state_t *ms, cursor_style_t *cursor) {
    int cx, cy, cw, ch;
    win_client_rect(w, &cx, &cy, &cw, &ch);

    if (w->app == WIN_BROWSER) {
        return aex_sub_mouse("CHROME.AEX", WIN_BROWSER, cx, cy, cw, ch, ms, cursor);
    }
    if (w->app == WIN_MINICRAFT) {
        return aex_mouse("MINICRAF.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_TETRIS || w->app == WIN_FLAPPY || w->app == WIN_PIANO ||
        w->app == WIN_STOPWATCH || w->app == WIN_CONVERTER) {
        return aex_sub_mouse("EXTRA.AEX", w->app, cx, cy, cw, ch, ms, NULL);
    }
    if (w->app >= WIN_SNAKE && w->app <= WIN_BENCH) {
        return aex_sub_mouse("MORE.AEX", w->app, cx, cy, cw, ch, ms, NULL);
    }
    if (w->app == WIN_VIDA) {
        return aex_mouse("VIDA.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_PORT2) {
        return aex_mouse("PORT2.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_WINRAR) {
        return aex_mouse("WINRAR.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_MPGAME) {
        return aex_mouse("MPGAME.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_TOOLS) {
        return aex_mouse("TOOLS.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_ARCADE) {
        return aex_mouse("ARCADE.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_STORE) {
        return aex_mouse("STORE.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_DOOM) {
        return aex_mouse("DOOM.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_CENTENA) {
        return aex_mouse("APPS100.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_CS) {
        return aex_mouse("CS.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_EXEPORTR) {
        return aex_mouse("EXEPORTR.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_FOTOS) {
        return aex_mouse("FOTOS.AEX", cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_DEVMGR) {
        return devmgr_handle_mouse(cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_WIFI) {
        return wifi_gui_handle_mouse(cx, cy, cw, ch, ms);
    }
    if (w->app == WIN_PAINT || w->app == WIN_MINES || w->app == WIN_VELHA) {
        if (w->app == WIN_PAINT && ms->left_pressed &&
            ms->x >= cx + cw - 86 && ms->y >= cy + 5 && ms->y < cy + 29) {
            g_f32_loaded = false;
        }
        return aex_sub_mouse("STUDIO.AEX", w->app, cx, cy, cw, ch, ms, NULL);
    }

    if (w->app == WIN_VOLUME || w->app == WIN_NETMEETING || w->app == WIN_PINBALL) {
        if (aex_sub_mouse("XPAPPS.AEX", w->app, cx, cy, cw, ch, ms, NULL)) return true;
    }

    if (!ms->left_pressed) return false;

    if (w->app == WIN_CALC) {
        return aex_mouse("CALC.AEX", cx, cy, cw, ch, ms);
    } else if (w->app == WIN_FILES) {
        if (g_ow_open) {
            int mw = 396;
            int mh = 68 + g_ow_count * 38 + 38;
            int mx = cx + (cw - mw) / 2;
            int my = cy + (ch - mh) / 2;
            if (mx < cx + 8) mx = cx + 8;
            if (my < cy + 36) my = cy + 36;
            if (ms->right_pressed) { g_ow_open = false; return true; }
            for (int i = 0; i < g_ow_count; i++) {
                int ry = my + 68 + i * 38;
                if (ms->x >= mx + 10 && ms->x < mx + mw - 10 && ms->y >= ry && ms->y < ry + 32) {
                    openwith_launch_opt(&g_ow_opts[i]);
                    return true;
                }
            }
            if (ms->x >= mx + mw - 92 && ms->x < mx + mw - 12 &&
                ms->y >= my + mh - 30 && ms->y < my + mh - 8) {
                g_ow_open = false;
                return true;
            }
            if (ms->x < mx || ms->x >= mx + mw || ms->y < my || ms->y >= my + mh) {
                g_ow_open = false;
            }
            return true;
        }
        if (g_hdd_modal) {
            int mw = 390, mh = 136;
            int mx = cx + (cw - mw) / 2, my = cy + (ch - mh) / 2;
            if (ms->y >= my + 90 && ms->y < my + 120) {
                if (ms->x >= mx + 16 && ms->x < mx + 194) {
                    disk_confirm_internal_write(g_hdd_modal_dev, true);
                    g_hdd_modal = false;
                    k_strcpy(g_f32_msg, "Gravacao liberada neste disco!");
                    return true;
                }
                if (ms->x >= mx + 206 && ms->x < mx + 374) {
                    g_hdd_modal = false;
                    k_strcpy(g_f32_msg, "Mantido somente leitura (protegido).");
                    return true;
                }
            }
            return true;
        }

        int box_y = cy + 62;
        int side_w = 114;
        /* Left Sidebar Clicks: Favoritos & Discos ATA */
        if (ms->x >= cx + 10 && ms->x < cx + 2 + side_w) {
            static const char *sfav[3] = {"/", "/DOCS", "/SISTEMA"};
            for (int i = 0; i < 3; i++) {
                if (ms->y >= box_y + 24 + i * 26 && ms->y < box_y + 46 + i * 26) {
                    if (fat32_is_mounted() && fat32_chdir(sfav[i])) {
                        g_file_sel = 0; g_f32_renaming = false; files_refresh();
                        k_strcpy(g_f32_msg, "Pasta aberta");
                    } else {
                        k_strcpy(g_f32_msg, fat32_is_mounted() ? fat32_get_last_err() : "FAT32 nao montado");
                    }
                    return true;
                }
            }
            int dc = disk_count();
            for (int i = 0; i < dc && i < 4; i++) {
                if (ms->y >= box_y + 130 + i * 26 && ms->y < box_y + 152 + i * 26) {
                    if (fat32_mount(i)) {
                        g_file_sel = 0; g_f32_renaming = false; files_refresh();
                        k_strcpy(g_f32_msg, "Disco FAT32 montado");
                    } else {
                        k_strncpy(g_f32_msg, fat32_get_last_err(), sizeof(g_f32_msg) - 1U);
                    }
                    return true;
                }
            }
        }

        int list_x = cx + 126, list_w = 226;
        if (fat32_is_mounted()) {
            fat32_vol_info_t vi;
            fat32_get_vol_info(&vi);
            if (ms->x >= list_x && ms->x < list_x + list_w && ms->y >= box_y + 4) {
                int idx = (ms->y - (box_y + 4)) / 22;
                if (idx >= 0 && idx < g_f32_count) {
                    g_f32_renaming = false;
                    bool was_sel = (idx == g_file_sel);
                    g_file_sel = idx;
                    if (ms->right_pressed && !g_f32_entries[idx].is_dir) {
                        openwith_show_for(g_f32_entries[idx].name);
                        return true;
                    }
                    if (!ms->right_pressed && was_sel && g_f32_entries[idx].is_dir) {
                        if (fat32_chdir(g_f32_entries[idx].name)) {
                            g_file_sel = 0; files_refresh();
                            k_strcpy(g_f32_msg, "Pasta aberta");
                        }
                    }
                }
                return true;
            }
            if (ms->y >= cy + 5 && ms->y < cy + 29) {
                if (ms->x >= cx + 6 && ms->x < cx + 54) { /* Abrir */
                    if (g_file_sel >= 0 && g_file_sel < g_f32_count) {
                        const fat32_entry_t *se = &g_f32_entries[g_file_sel];
                        if (se->is_dir) {
                            if (fat32_chdir(se->name)) {
                                g_file_sel = 0; g_f32_renaming = false; files_refresh();
                                k_strcpy(g_f32_msg, "Pasta aberta");
                            } else {
                                k_strncpy(g_f32_msg, fat32_get_last_err(), sizeof(g_f32_msg) - 1U);
                            }
                        } else if (is_image_ext(se->name)) {
                            open_app(WIN_FOTOS);
                            aex_sub_open("FOTOS.AEX", 0, se->name);
                            k_strcpy(g_f32_msg, "Imagem aberta em Fotos");
                        } else {
                            notepad_load_file(se->name);
                            open_app(WIN_NOTEPAD);
                        }
                    }
                    return true;
                }
                if (ms->x >= cx + 58 && ms->x < cx + 108) { /* Subir */
                    if (fat32_chdir("..")) {
                        g_file_sel = 0; g_f32_renaming = false; files_refresh();
                        k_strcpy(g_f32_msg, "Diretorio pai");
                    }
                    return true;
                }
                if (ms->x >= cx + 112 && ms->x < cx + 170) { /* +Pasta */
                    if (disk_needs_confirmation(vi.dev_idx)) {
                        g_hdd_modal = true; g_hdd_modal_dev = vi.dev_idx; return true;
                    }
                    char dname[24];
                    for (int n = 1; n <= 99; n++) {
                        char nb[8]; k_itoa(n, nb);
                        k_strcpy(dname, "PASTA_"); k_strcat(dname, nb);
                        fat32_entry_t dummy;
                        if (!fat32_stat(dname, &dummy)) break;
                    }
                    if (fat32_mkdir(dname)) { files_refresh(); k_strcpy(g_f32_msg, "Pasta criada no FAT32"); }
                    else k_strncpy(g_f32_msg, fat32_get_last_err(), sizeof(g_f32_msg) - 1U);
                    return true;
                }
                if (ms->x >= cx + 174 && ms->x < cx + 220) { /* +Arq */
                    if (disk_needs_confirmation(vi.dev_idx)) {
                        g_hdd_modal = true; g_hdd_modal_dev = vi.dev_idx; return true;
                    }
                    char fname[24];
                    for (int n = 1; n <= 99; n++) {
                        char nb[8]; k_itoa(n, nb);
                        k_strcpy(fname, "DOC_"); k_strcat(fname, nb); k_strcat(fname, ".TXT");
                        fat32_entry_t dummy;
                        if (!fat32_stat(fname, &dummy)) break;
                    }
                    const char *seed = "Novo arquivo salvo no FAT32 real!\n";
                    if (fat32_write_file(fname, seed, (uint32_t)k_strlen(seed))) {
                        files_refresh(); k_strcpy(g_f32_msg, "Arquivo criado no FAT32");
                    } else k_strncpy(g_f32_msg, fat32_get_last_err(), sizeof(g_f32_msg) - 1U);
                    return true;
                }
                if (ms->x >= cx + 224 && ms->x < cx + 280) { /* Renom. */
                    if (g_file_sel >= 0 && g_file_sel < g_f32_count) {
                        const fat32_entry_t *se = &g_f32_entries[g_file_sel];
                        if (k_strcmp(se->name, "..") != 0 && k_strcmp(se->name, ".") != 0) {
                            g_f32_renaming = !g_f32_renaming;
                            k_strncpy(g_f32_ren_buf, se->name, sizeof(g_f32_ren_buf) - 1U);
                            k_strcpy(g_f32_msg, "Digite o novo nome e pressione Enter.");
                        }
                    }
                    return true;
                }
                if (ms->x >= cx + 284 && ms->x < cx + 340) { /* Copiar */
                    if (disk_needs_confirmation(vi.dev_idx)) {
                        g_hdd_modal = true; g_hdd_modal_dev = vi.dev_idx; return true;
                    }
                    if (g_file_sel >= 0 && g_file_sel < g_f32_count && !g_f32_entries[g_file_sel].is_dir) {
                        char dst[FAT32_MAX_NAME];
                        k_strcpy(dst, "CP_");
                        k_strncpy(dst + 3, g_f32_entries[g_file_sel].name, FAT32_MAX_NAME - 5U);
                        if (fat32_copy(g_f32_entries[g_file_sel].name, dst)) {
                            files_refresh(); k_strcpy(g_f32_msg, "Copia criada no FAT32!");
                        } else k_strncpy(g_f32_msg, fat32_get_last_err(), sizeof(g_f32_msg) - 1U);
                    }
                    return true;
                }
                if (ms->x >= cx + 344 && ms->x < cx + 402) { /* Excluir */
                    if (disk_needs_confirmation(vi.dev_idx)) {
                        g_hdd_modal = true; g_hdd_modal_dev = vi.dev_idx; return true;
                    }
                    if (g_file_sel >= 0 && g_file_sel < g_f32_count) {
                        const fat32_entry_t *se = &g_f32_entries[g_file_sel];
                        bool ok = se->is_dir ? fat32_rmdir(se->name) : fat32_delete(se->name);
                        if (ok) {
                            if (g_file_sel > 0) g_file_sel--;
                            g_f32_renaming = false; files_refresh();
                            k_strcpy(g_f32_msg, "Removido do FAT32");
                        } else k_strncpy(g_f32_msg, fat32_get_last_err(), sizeof(g_f32_msg) - 1U);
                    }
                    return true;
                }
                if (ms->x >= cx + 406 && ms->x < cx + 454) { /* Editar */
                    if (g_file_sel >= 0 && g_file_sel < g_f32_count && !g_f32_entries[g_file_sel].is_dir) {
                        notepad_load_file(g_f32_entries[g_file_sel].name);
                        open_app(WIN_NOTEPAD);
                    }
                    return true;
                }
                if (ms->x >= cx + 458 && ms->x < cx + 526) { /* Abr.Com */
                    if (g_file_sel >= 0 && g_file_sel < g_f32_count && !g_f32_entries[g_file_sel].is_dir) {
                        openwith_show_for(g_f32_entries[g_file_sel].name);
                    } else {
                        k_strcpy(g_f32_msg, "Selecione um arquivo para Abrir com.");
                    }
                    return true;
                }
                if (ms->x >= cx + cw - 104 && ms->x < cx + cw - 8) { /* HDD toggle */
                    if (disk_needs_confirmation(vi.dev_idx)) {
                        g_hdd_modal = true; g_hdd_modal_dev = vi.dev_idx;
                    } else {
                        k_strcpy(g_f32_msg, "FAT32 pronto para leitura e escrita");
                    }
                    return true;
                }
            }
        } else {
            if (ms->x >= list_x && ms->x < list_x + list_w && ms->y >= box_y + 4) {
                g_file_sel = (ms->y - (box_y + 4)) / 22;
                if (ms->right_pressed) {
                    int s2 = 0;
                    for (int i = 0; i < RAMFS_MAX_FILES; i++) {
                        const ramfs_file_t *f = ramfs_get(i);
                        if (!f || !f->used) continue;
                        if (s2 == g_file_sel) { openwith_show_for(f->name); break; }
                        s2++;
                    }
                }
                return true;
            }
            int shown = 0, real_idx = -1;
            for (int i = 0; i < RAMFS_MAX_FILES; i++) {
                const ramfs_file_t *f = ramfs_get(i);
                if (!f || !f->used) continue;
                if (shown == g_file_sel) { real_idx = i; break; }
                shown++;
            }
            if (real_idx >= 0 && ms->y >= cy + 5 && ms->y < cy + 29) {
                const ramfs_file_t *sf = ramfs_get(real_idx);
                if (ms->x >= cx + 458 && ms->x < cx + 526) {
                    openwith_show_for(sf->name);
                    return true;
                }
                if (ms->x >= cx + 6 && ms->x < cx + 54 && is_image_ext(sf->name)) {
                    open_app(WIN_FOTOS);
                    aex_sub_open("FOTOS.AEX", 0, sf->name);
                    return true;
                }
                if ((ms->x >= cx + 6 && ms->x < cx + 54) || (ms->x >= cx + 406 && ms->x < cx + 454)) {
                    notepad_load_file(sf->name);
                    open_app(WIN_NOTEPAD);
                    return true;
                }
                if (ms->x >= cx + 344 && ms->x < cx + 402) {
                    ramfs_delete(sf->name);
                    if (g_file_sel > 0) g_file_sel--;
                    return true;
                }
            }
        }
    } else if (w->app == WIN_NOTEPAD) {
        if (!notepad_ensure_buf()) return true;
        if (ms->y >= cy + 5 && ms->y < cy + 29) {
            if (ms->x >= cx + 8 && ms->x < cx + cw - 324) {
                g_note_name_ed = true;
                k_strcpy(g_note_msg, "Editando nome (Enter confirma)");
                return true;
            }
            g_note_name_ed = false;
            if (ms->x >= cx + cw - 318 && ms->x < cx + cw - 270) { /* Novo */
                g_note_len = 0; g_note_buf[0] = '\0'; g_note_scroll = 0;
                k_strcpy(g_note_name, "NOVO.TXT");
                k_strcpy(g_note_msg, "Novo documento");
                return true;
            }
            if (ms->x >= cx + cw - 266 && ms->x < cx + cw - 210) { /* Salvar */
                if (fat32_is_mounted()) {
                    fat32_vol_info_t vi;
                    fat32_get_vol_info(&vi);
                    if (disk_needs_confirmation(vi.dev_idx)) {
                        k_strcpy(g_note_msg, "HD protegido! Libere no Explorador.");
                    } else if (fat32_write_file(g_note_name, g_note_buf, (uint32_t)g_note_len)) {
                        files_refresh();
                        k_strcpy(g_note_msg, "Salvo no disco FAT32 real!");
                    } else {
                        k_strncpy(g_note_msg, fat32_get_last_err(), sizeof(g_note_msg) - 1U);
                    }
                } else {
                    ramfs_write(g_note_name, g_note_buf, (uint32_t)g_note_len, false);
                    k_strcpy(g_note_msg, "Salvo no RAMFS (sem FAT32)");
                }
                return true;
            }
            if (ms->x >= cx + cw - 206 && ms->x < cx + cw - 150) { /* Copiar */
                k_strncpy(g_note_clip, g_note_buf, sizeof(g_note_clip) - 1U);
                k_strcpy(g_note_msg, "Copiado para area de transferencia");
                return true;
            }
            if (ms->x >= cx + cw - 146 && ms->x < cx + cw - 88) { /* Quebra */
                g_note_wrap = !g_note_wrap;
                return true;
            }
            if (ms->x >= cx + cw - 84 && ms->x < cx + cw - 48) { /* Up */
                if (g_note_scroll > 0) g_note_scroll--;
                return true;
            }
            if (ms->x >= cx + cw - 44 && ms->x < cx + cw - 8) { /* Down */
                g_note_scroll++;
                return true;
            }
        }
        g_note_name_ed = false;
    } else if (w->app == WIN_MONITOR) {
        if (ms->x >= cx + 14 && ms->x < cx + 174 && ms->y >= cy + ch - 42 && ms->y < cy + ch - 14) {
            speaker_beep(880, 90);
            speaker_beep(1174, 90);
            return true;
        }
    } else if (w->app == WIN_NET_OTA) {
        if (ms->x >= cx + cw - 114 && ms->x < cx + cw - 14 && ms->y >= cy + 7 && ms->y < cy + 31) {
            g_ota_editing = false;
            open_app(WIN_WIFI);
            return true;
        }
        /* Network Activation buttons */
        if (ms->y >= cy + 104 && ms->y < cy + 130) {
            if (ms->x >= cx + 14 && ms->x < cx + 264) {
                net_try_usb_tether(false);
                net_dhcp_discover(false);
                return true;
            }
            if (ms->x >= cx + 270 && ms->x < cx + cw - 14) {
                net_dhcp_discover(false);
                return true;
            }
        }

        /* URL Text Box click */
        if (ms->y >= cy + 154 && ms->y < cy + 178) {
            if (ms->x >= cx + 14 && ms->x < cx + cw - 14) {
                g_ota_editing = true;
                return true;
            }
        }
        g_ota_editing = false;

        /* Preset Buttons */
        if (ms->y >= cy + 184 && ms->y < cy + 206) {
            if (ms->x >= cx + 14 && ms->x < cx + 134) {
                /* Celular USB (Gateway) */
                const net_config_t *nc = net_get_config();
                if (nc->gateway != 0) {
                    char gwb[24]; k_format_ip(nc->gateway, gwb);
                    k_strcpy(g_ota_edit, "http://"); k_strcat(g_ota_edit, gwb);
                    k_strcat(g_ota_edit, ":8080/ota/manifest.txt");
                } else {
                    k_strcpy(g_ota_edit, "http://192.168.43.1:8080/ota/manifest.txt");
                }
                updater_set_url(g_ota_edit);
                k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
                g_ota_edit_len = (int)k_strlen(g_ota_edit);
                return true;
            }
            if (ms->x >= cx + 140 && ms->x < cx + 260) {
                /* Emulador v86 */
                k_strcpy(g_ota_edit, "http://10.0.2.2:3000/ota/manifest.txt");
                updater_set_url(g_ota_edit);
                k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
                g_ota_edit_len = (int)k_strlen(g_ota_edit);
                return true;
            }
            if (ms->x >= cx + 266 && ms->x < cx + 386) {
                /* Rede Local */
                const net_config_t *nc = net_get_config();
                if (nc->gateway != 0) {
                    char gwb[24]; k_format_ip(nc->gateway, gwb);
                    k_strcpy(g_ota_edit, "http://"); k_strcat(g_ota_edit, gwb);
                    k_strcat(g_ota_edit, ":3000/ota/manifest.txt");
                } else {
                    k_strcpy(g_ota_edit, "http://192.168.1.100:3000/ota/manifest.txt");
                }
                updater_set_url(g_ota_edit);
                k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
                g_ota_edit_len = (int)k_strlen(g_ota_edit);
                return true;
            }
            if (ms->x >= cx + 392 && ms->x < cx + cw - 14) {
                /* Cloud AIS (public shared URL, no login redirect) */
                k_strcpy(g_ota_edit, "https://ais-pre-5qspqelfiowdqglx5pop62-569600990338.us-east5.run.app/ota/manifest.txt");
                updater_set_url(g_ota_edit);
                k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
                g_ota_edit_len = (int)k_strlen(g_ota_edit);
                return true;
            }
        }

        /* Action Buttons */
        if (ms->y >= cy + 212 && ms->y < cy + 240) {
            if (ms->x >= cx + 14 && ms->x < cx + 174) {
                /* 1. Verificar Versao */
                updater_set_url(g_ota_edit);
                k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
                g_ota_edit_len = (int)k_strlen(g_ota_edit);
                updater_check_only(false);
                return true;
            }
            if (ms->x >= cx + 180 && ms->x < cx + 360) {
                /* 2. Baixar & Gravar USB */
                updater_set_url(g_ota_edit);
                k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
                g_ota_edit_len = (int)k_strlen(g_ota_edit);
                updater_apply_now(false, false);
                return true;
            }
            if (ms->x >= cx + 366 && ms->x < cx + cw - 14) {
                /* 3. Forcar Gravacao */
                updater_set_url(g_ota_edit);
                k_strncpy(g_ota_edit, updater_get_url(), sizeof(g_ota_edit));
                g_ota_edit_len = (int)k_strlen(g_ota_edit);
                updater_apply_now(false, true);
                return true;
            }
        }

        /* Bottom Row */
        if (ms->y >= cy + 372 && ms->y < cy + 398) {
            if (ms->x >= cx + 14 && ms->x < cx + 174) {
                updater_set_url(g_ota_edit);
                open_app(WIN_BROWSER);
                aex_sub_open("CHROME.AEX", WIN_BROWSER, g_ota_edit);
                return true;
            }
        }
        return false;
    }

    if (app_uses_xpapps(w->app) &&
        aex_sub_mouse("XPAPPS.AEX", w->app, cx, cy, cw, ch, ms, NULL)) {
        return true;
    }
    return false;
}

static void launch_start_res(const start_res_t *r) {
    if (r->is_term) {
        start_open_menu(false);
        g_want_term = true;
        return;
    }
    if (r->is_dir) {
        fat32_chdir("/");
        fat32_chdir(r->label);
        files_refresh();
        open_app(WIN_FILES);
        return;
    }
    if (r->is_file) {
        fat32_chdir("/");
        notepad_load_file(r->label);
        open_app(WIN_NOTEPAD);
        return;
    }
    open_app(r->app);
}

bool gui_run(void) {
    if (!gfx_is_active()) return true;

    vga_set_gfx_mirror(false);
    g_want_term  = false;
    start_open_menu(false);

    static bool browser_once = false;
    if (!browser_once) {
        (void)aex_ensure_loaded("CHROME.AEX");
        browser_once = true;
        pz_load();
        desk_load();
    }

    mouse_state_t ms;
    mouse_get_state(&ms);
    int prev_mx = ms.x, prev_my = ms.y;
    cursor_style_t cur_cursor = CURSOR_ARROW;
    uint32_t last_sec = timer_get_seconds();
    uint32_t next_net_tick_ms = timer_get_ms() + 2500U;
    uint32_t dhcp_next_ms = 0;
    uint8_t  dhcp_fails = 0;
    bool dirty = true;
    bool client_dirty = false;
    int  client_win = -1;

    while (!g_want_term) {
        mouse_poll();
        usb_hid_poll();
        touch_poll();
        kbd_poll_fallback();
        net_poll();

        uint32_t now_loop_ms = timer_get_ms();
        if ((int32_t)(now_loop_ms - next_net_tick_ms) >= 0) {
            bool is_online = (net_link_up() && net_get_config()->ip != 0);
            next_net_tick_ms = now_loop_ms + (is_online ? 6000U : 3000U);
            net_background_tick();
            if (!fat32_is_mounted() && disk_refresh_usb()) {
                if (fat32_init()) {
                    files_refresh();
                    if (usb_wifi_get_info()->present && !usb_wifi_get_info()->fw_ready) {
                        (void)usb_wifi_bringup_and_scan();
                    }
                    dirty = true;
                }
            }

            if (!net_link_up()) {
                dhcp_fails = 0;
                dhcp_next_ms = 0;
            } else if (net_get_config()->ip == 0 &&
                       (dhcp_next_ms == 0 || (int32_t)(now_loop_ms - dhcp_next_ms) >= 0)) {
                if (net_dhcp_discover(false)) {
                    dhcp_fails = 0;
                    dhcp_next_ms = 0;
                } else {
                    static const uint32_t backoff_ms[3] = { 8000U, 20000U, 45000U };
                    uint32_t wait_ms = backoff_ms[dhcp_fails < 3 ? dhcp_fails : 2];
                    if (dhcp_fails < 3) dhcp_fails++;
                    dhcp_next_ms = timer_get_ms() + wait_ms;
                }
                if (g_drag_win < 0 && g_resize_win < 0) dirty = true;
            }
        }

        uint32_t sec = timer_get_seconds();
        if (sec != last_sec) {
            last_sec = sec;
            if (!dirty && !client_dirty && g_drag_win < 0 && g_resize_win < 0) dirty = true;
        }

        /* Continuous audio pump (Intel HDA 48kHz PCM + non-blocking PC Speaker) */
        hda_tick(timer_get_ms());

        /* Live animation / physics tick for active app */
        {
            int tw_tick = top_win_index();
            if (tw_tick >= 0 && g_drag_win < 0 && g_resize_win < 0) {
                win_app_t tapp = g_wins[tw_tick].app;
                uint32_t now_tick = timer_get_ms();
                bool tick_hit = false;
                if (tapp == WIN_BROWSER && aex_sub_tick("CHROME.AEX", WIN_BROWSER, now_tick)) tick_hit = true;
                else if (tapp == WIN_MINICRAFT && aex_tick("MINICRAF.AEX", now_tick)) tick_hit = true;
                else if ((tapp == WIN_TETRIS || tapp == WIN_FLAPPY ||
                          tapp == WIN_PIANO || tapp == WIN_STOPWATCH) &&
                         aex_sub_tick("EXTRA.AEX", tapp, now_tick)) tick_hit = true;
                else if (tapp >= WIN_SNAKE && tapp <= WIN_BENCH &&
                         aex_sub_tick("MORE.AEX", tapp, now_tick)) tick_hit = true;
                else if (tapp == WIN_VIDA && aex_tick("VIDA.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_PORT2 && aex_tick("PORT2.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_MPGAME && aex_tick("MPGAME.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_TOOLS && aex_tick("TOOLS.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_ARCADE && aex_tick("ARCADE.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_STORE && aex_tick("STORE.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_DOOM && aex_tick("DOOM.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_CENTENA && aex_tick("APPS100.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_CS && aex_tick("CS.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_EXEPORTR && aex_tick("EXEPORTR.AEX", now_tick)) tick_hit = true;
                else if (tapp == WIN_FOTOS && aex_tick("FOTOS.AEX", now_tick)) tick_hit = true;
                else if (app_uses_xpapps(tapp) && aex_sub_tick("XPAPPS.AEX", tapp, now_tick)) tick_hit = true;

                if (tick_hit) {
                    if (!dirty && !g_start_open && !g_ctx_open && !g_pz_open && !g_hdd_modal &&
                        tw_tick == top_win_index()) {
                        client_dirty = true;
                        client_win = tw_tick;
                    } else {
                        dirty = true;
                    }
                }
            }
        }

        mouse_get_state(&ms);
        bool mouse_moved = (ms.x != prev_mx || ms.y != prev_my || (ms.locked && (ms.dx != 0 || ms.dy != 0)));
        cursor_style_t next_cursor = CURSOR_ARROW;

        int sw = gfx_width(), sh = gfx_height();
        int ws_h = sh - TASKBAR_H;

        /* 1. Active Window Resizing */
        if (g_resize_win >= 0) {
            gui_win_t *rw = &g_wins[g_resize_win];
            if (!ms.left_down) {
                g_resize_win = -1;
                dirty = true;
            } else {
                int new_w = rw->w, new_h = rw->h, new_x = rw->x;
                if (g_resize_mask & 1U) {
                    new_w = g_resize_sw + (ms.x - g_resize_sx);
                    if (new_w < WIN_MIN_W) new_w = WIN_MIN_W;
                    if (rw->x + new_w > sw) new_w = sw - rw->x;
                }
                if (g_resize_mask & 2U) {
                    new_h = g_resize_sh + (ms.y - g_resize_sy);
                    if (new_h < WIN_MIN_H) new_h = WIN_MIN_H;
                    if (rw->y + new_h > ws_h) new_h = ws_h - rw->y;
                }
                if (g_resize_mask & 4U) {
                    int dx = ms.x - g_resize_sx;
                    int right_edge = g_resize_ox + g_resize_sw;
                    new_x = g_resize_ox + dx;
                    if (new_x < 0) new_x = 0;
                    if (right_edge - new_x < WIN_MIN_W) new_x = right_edge - WIN_MIN_W;
                    new_w = right_edge - new_x;
                }
                if (new_w != rw->w || new_h != rw->h || new_x != rw->x) {
                    rw->x = new_x; rw->w = new_w; rw->h = new_h;
                    rw->maximized = false;
                    dirty = true;
                }
            }
            if (g_resize_mask == 3U) next_cursor = CURSOR_RESIZE_DIAG;
            else if (g_resize_mask & 2U) next_cursor = CURSOR_RESIZE_V;
            else next_cursor = CURSOR_RESIZE_H;
        }
        /* 2. Active Window Dragging + Aero Snap */
        else if (g_drag_win >= 0) {
            gui_win_t *dw = &g_wins[g_drag_win];
            if (!ms.left_down) {
                if (g_snap_preview == 1) {
                    if (!dw->maximized) {
                        dw->rest_x = dw->x; dw->rest_y = dw->y;
                        dw->rest_w = dw->w; dw->rest_h = dw->h;
                    }
                    dw->x = 0; dw->y = 0; dw->w = sw; dw->h = ws_h;
                    dw->maximized = true;
                } else if (g_snap_preview == 2) {
                    dw->maximized = false;
                    dw->x = 0; dw->y = 0; dw->w = sw / 2; dw->h = ws_h;
                } else if (g_snap_preview == 3) {
                    dw->maximized = false;
                    dw->x = sw / 2; dw->y = 0; dw->w = sw - sw / 2; dw->h = ws_h;
                }
                g_drag_win = -1;
                g_snap_preview = 0;
                dirty = true;
            } else if (mouse_moved) {
                if (dw->maximized) {
                    int rw_rest = dw->rest_w > WIN_MIN_W ? dw->rest_w : 460;
                    int rh_rest = dw->rest_h > WIN_MIN_H ? dw->rest_h : 340;
                    dw->maximized = false;
                    dw->w = rw_rest; dw->h = rh_rest;
                    g_drag_ox = rw_rest / 2;
                    g_drag_oy = 12;
                }
                dw->x = ms.x - g_drag_ox;
                dw->y = ms.y - g_drag_oy;
                if (dw->x < -dw->w / 2) dw->x = -dw->w / 2;
                if (dw->y < 0) dw->y = 0;
                if (dw->x + dw->w / 2 > sw) dw->x = sw - dw->w / 2;
                if (dw->y + TITLEBAR_H > ws_h) dw->y = ws_h - TITLEBAR_H;

                int snap = 0;
                if (ms.y <= 3) snap = 1;
                else if (ms.x <= 8) snap = 2;
                else if (ms.x >= sw - 9) snap = 3;
                g_snap_preview = snap;
                dirty = true;
            }
        }
        /* 2b. Active Desktop Icon / Folder Dragging */
        else if (g_drag_ic >= 0) {
            if (!ms.left_down) {
                if (g_drag_ic_moved) {
                    desk_save();
                    g_last_ic_idx = -1;
                }
                g_drag_ic = -1;
                g_drag_ic_moved = false;
                dirty = true;
            } else if (mouse_moved) {
                int dx = ms.x - g_drag_ic_sx;
                int dy = ms.y - g_drag_ic_sy;
                if (!g_drag_ic_moved && (dx * dx + dy * dy) >= 25) {
                    g_drag_ic_moved = true;
                    g_last_ic_idx = -1;
                }
                if (g_drag_ic_moved) {
                    desk_set_pos(g_drag_ic, ms.x - g_drag_ic_ox, ms.y - g_drag_ic_oy, sw, ws_h);
                    dirty = true;
                }
            }
            next_cursor = CURSOR_HAND;
        } else {
            /* Hover state detection (Icons, Taskbar Aero Peek, Window resize edges) */
            int ty = sh - TASKBAR_H;
            int new_hov_ic = -1;
            int new_hov_tb = -1;
            int tray_x = sw - 266;
            int open_n = 0;
            for (int i = 0; i < GUI_MAX_WINS; i++) if (g_wins[i].open) open_n++;
            int tb_w = 148;
            if (open_n > 0) {
                int fit = ((tray_x - 58) / open_n) - 6;
                if (fit < tb_w) tb_w = fit;
                if (tb_w < 84) tb_w = 84;
            }

            if (ms.y >= ty) {
                int tx = 54;
                for (int i = 0; i < GUI_MAX_WINS; i++) {
                    if (!g_wins[i].open) continue;
                    if (tx + tb_w > tray_x - 4) break;
                    if (ms.x >= tx && ms.x < tx + tb_w) { new_hov_tb = i; break; }
                    tx += tb_w + 6;
                }
                if (ms.x < 48 || ms.x >= sw - 262) next_cursor = CURSOR_HAND;
            } else if (!g_start_open && !g_ctx_open) {
                /* Keep Aero Peek visible if cursor moved inside the preview popup */
                if (g_hov_tb_win >= 0 && g_wins[g_hov_tb_win].open) {
                    int tx = 54, px = -1;
                    for (int i = 0; i < GUI_MAX_WINS; i++) {
                        if (!g_wins[i].open) continue;
                        if (tx + tb_w > tray_x - 4) break;
                        if (i == g_hov_tb_win) { px = tx; break; }
                        tx += tb_w + 6;
                    }
                    if (px >= 0) {
                        int pw = 186, ph = 112;
                        if (px + pw > sw - 16) px = sw - pw - 16;
                        int py = ty - ph - 8;
                        if (ms.x >= px && ms.x < px + pw && ms.y >= py && ms.y < ty) {
                            new_hov_tb = g_hov_tb_win;
                        }
                    }
                }

                /* Edge resize cursor & desktop icon hover */
                int hover_w = -1;
                for (int zi = g_zcount - 1; zi >= 0; zi--) {
                    int wi = g_zorder[zi];
                    const gui_win_t *w = &g_wins[wi];
                    if (!w->open || w->minimized) continue;
                    if (ms.x >= w->x - 2 && ms.x < w->x + w->w + 2 &&
                        ms.y >= w->y - 2 && ms.y < w->y + w->h + 2) {
                        hover_w = wi;
                        if (!w->maximized) {
                            bool on_r = (ms.x >= w->x + w->w - 6);
                            bool on_b = (ms.y >= w->y + w->h - 6);
                            bool on_l = (ms.x <= w->x + 5 && ms.y > w->y + TITLEBAR_H);
                            if (on_r && on_b) next_cursor = CURSOR_RESIZE_DIAG;
                            else if (on_r || on_l) next_cursor = CURSOR_RESIZE_H;
                            else if (on_b) next_cursor = CURSOR_RESIZE_V;
                        }
                        break;
                    }
                }
                if (hover_w < 0) {
                    int total_ic = desk_total_items();
                    for (int i = total_ic - 1; i >= 0; i--) {
                        int ix, iy;
                        icon_rect(i, &ix, &iy);
                        if (g_icons_on && ms.x >= ix - 6 && ms.x < ix + 78 && ms.y >= iy - 4 && ms.y < iy + 76) {
                            new_hov_ic = i;
                            next_cursor = CURSOR_HAND;
                            break;
                        }
                    }
                }
            }

            if (new_hov_ic != g_hov_icon || new_hov_tb != g_hov_tb_win) {
                g_hov_icon = new_hov_ic;
                g_hov_tb_win = new_hov_tb;
                dirty = true;
            }

            /* 3. Right Mouse Click -> Desktop Context Menu or Window App */
            if (ms.right_pressed && !g_pz_open) {
                g_start_open = false;
                g_submenu = SUBMENU_NONE;
                if (ms.y < ty) {
                    int hit_rw = -1;
                    for (int zi = g_zcount - 1; zi >= 0; zi--) {
                        int wi = g_zorder[zi];
                        const gui_win_t *w = &g_wins[wi];
                        if (!w->open || w->minimized) continue;
                        if (ms.x >= w->x && ms.x < w->x + w->w && ms.y >= w->y && ms.y < w->y + w->h) {
                            hit_rw = wi;
                            break;
                        }
                    }
                    if (hit_rw >= 0) {
                        focus_win(hit_rw);
                        handle_app_mouse(&g_wins[hit_rw], &ms, &next_cursor);
                        g_ctx_open = false;
                    } else {
                        g_ctx_open = true;
                        g_ctx_x = ms.x;
                        g_ctx_y = ms.y;
                        g_ctx_folder_idx = -1;
                        if (g_icons_on) {
                            int total_ic = desk_total_items();
                            for (int i = total_ic - 1; i >= DESK_BUILTIN_COUNT; i--) {
                                int ix, iy;
                                icon_rect(i, &ix, &iy);
                                if (ms.x >= ix - 6 && ms.x < ix + 78 && ms.y >= iy - 4 && ms.y < iy + 76) {
                                    g_ctx_folder_idx = i - DESK_BUILTIN_COUNT;
                                    g_sel_icon = i;
                                    break;
                                }
                            }
                        }
                    }
                    dirty = true;
                    goto frame_keys;
                }
            }

            /* 4. Left Mouse Click Dispatch */
            if (ms.left_pressed) {
                /* Check Aero Peek thumbnail click / close first */
                if (g_hov_tb_win >= 0 && !g_start_open && ms.y < ty) {
                    int tx = 54, px = -1;
                    for (int i = 0; i < GUI_MAX_WINS; i++) {
                        if (!g_wins[i].open) continue;
                        if (tx + tb_w > tray_x - 4) break;
                        if (i == g_hov_tb_win) { px = tx; break; }
                        tx += tb_w + 6;
                    }
                    if (px >= 0) {
                        int pw = 186, ph = 112;
                        if (px + pw > sw - 16) px = sw - pw - 16;
                        int py = ty - ph - 8;
                        if (ms.x >= px && ms.x < px + pw && ms.y >= py && ms.y < ty) {
                            if (ms.x >= px + pw - 24 && ms.y < py + 22) {
                                close_win(g_hov_tb_win);
                                g_hov_tb_win = -1;
                            } else {
                                g_wins[g_hov_tb_win].minimized = false;
                                focus_win(g_hov_tb_win);
                            }
                            dirty = true;
                            goto frame_keys;
                        }
                    }
                }

                if (g_pz_open) {
                    pz_click(ms.x, ms.y);
                    dirty = true;
                    goto frame_keys;
                }

                /* Desktop Right-Click Context Menu hit test */
                if (g_ctx_open) {
                    int n_items = g_ctx_folder_idx >= 0 ? 4 : 8;
                    int cw_m = 216, ch_m = 12 + n_items * 26;
                    int cx_m = g_ctx_x, cy_m = g_ctx_y;
                    if (cx_m + cw_m > sw - 4) cx_m = sw - cw_m - 4;
                    if (cy_m + ch_m > ws_h - 4) cy_m = ws_h - ch_m - 4;
                    if (ms.x >= cx_m && ms.x < cx_m + cw_m && ms.y >= cy_m && ms.y < cy_m + ch_m) {
                        int idx = (ms.y - (cy_m + 6)) / 26;
                        int fi = g_ctx_folder_idx;
                        int spawn_x = g_ctx_x, spawn_y = g_ctx_y;
                        g_ctx_open = false;
                        g_ctx_folder_idx = -1;
                        if (fi >= 0) {
                            if (idx == 0) desk_open_item(DESK_BUILTIN_COUNT + fi);
                            else if (idx == 1) desk_delete_folder(fi);
                            else if (idx == 2) desk_arrange_grid();
                            else if (idx == 3) { g_pz_open = true; g_pz_msg = ""; }
                        } else {
                            if (idx == 0) desk_create_folder(spawn_x, spawn_y, sw, ws_h);
                            else if (idx == 1) desk_arrange_grid();
                            else if (idx == 2) { fat32_chdir("/"); files_refresh(); open_app(WIN_FILES); }
                            else if (idx == 3) open_app(WIN_CONTROL);
                            else if (idx == 4) open_app(WIN_TASKS);
                            else if (idx == 5) g_want_term = true;
                            else if (idx == 6) open_app(WIN_NOTEPAD);
                            else if (idx == 7) { g_pz_open = true; g_pz_msg = ""; }
                        }
                        dirty = true;
                        goto frame_keys;
                    }
                    g_ctx_open = false;
                    g_ctx_folder_idx = -1;
                    dirty = true;
                }

                /* Taskbar Clicks */
                if (ms.y >= ty) {
                    g_ctx_open = false;
                    if (ms.x >= 4 && ms.x < 48) {
                        start_open_menu(!g_start_open);
                        dirty = true;
                    } else if (ms.x >= sw - 14) {
                        /* Show Desktop Sliver toggle */
                        start_open_menu(false);
                        if (!g_peek_all_min) {
                            gui_release_pointer_lock();
                            for (int i = 0; i < GUI_MAX_WINS; i++) if (g_wins[i].open) g_wins[i].minimized = true;
                            g_peek_all_min = true;
                        } else {
                            for (int i = 0; i < GUI_MAX_WINS; i++) if (g_wins[i].open) g_wins[i].minimized = false;
                            g_peek_all_min = false;
                        }
                        dirty = true;
                    } else if (ms.x >= sw - 260 && ms.x < sw - 224) {
                        start_open_menu(false);
                        open_app(WIN_VOLUME);
                        dirty = true;
                    } else if (ms.x >= sw - 220 && ms.x < sw - 162) {
                        start_open_menu(false);
                        open_app(WIN_WIFI);
                        dirty = true;
                    } else if (ms.x >= sw - 158 && ms.x < sw - 106) {
                        start_open_menu(false);
                        open_app(WIN_NET_OTA);
                        dirty = true;
                    } else {
                        start_open_menu(false);
                        int tx = 54;
                        for (int i = 0; i < GUI_MAX_WINS; i++) {
                            if (!g_wins[i].open) continue;
                            if (tx + tb_w > tray_x - 4) break;
                            if (ms.x >= tx && ms.x < tx + tb_w) {
                                int tw = top_win_index();
                                if (tw == i && !g_wins[i].minimized) {
                                    gui_release_pointer_lock();
                                    g_wins[i].minimized = true;
                                } else { g_wins[i].minimized = false; g_peek_all_min = false; focus_win(i); }
                                dirty = true;
                                break;
                            }
                            tx += tb_w + 6;
                        }
                    }
                    goto frame_keys;
                }

                /* Win7 Start Menu Clicks */
                if (g_start_open) {
                    int sm_x = 4, sm_w = 420;
                    int sm_h = (ws_h >= 460) ? 446 : (ws_h - 12);
                    int sm_y = sh - TASKBAR_H - sm_h - 4;
                    int lx = sm_x + 8, lw = 246, lh = sm_h - 54;
                    int ly = sm_y + 8;
                    int rx = lx + lw + 8, rw = sm_w - lw - 24;
                    int sby = sm_y + sm_h - 38;

                    int l1_w = 230, l1_h = 280;
                    int l1_x = clamp_popup_x(sm_x + 258, l1_w, sw), l1_y = sm_y + 110;

                    /* 1. Level 3 Submenus */
                    if (g_submenu >= SUBMENU_ACESSORIOS && g_submenu <= SUBMENU_SISTEMA) {
                        int l2_w = 240;
                        int l2_x = clamp_popup_x(l1_x + l1_w + 2, l2_w, sw);
                        int l2_y = l1_y - 40;
                        if (l2_y < 4) l2_y = 4;

                        if (g_submenu == SUBMENU_ENTRETENIMENTO) {
                            int l3_w = 200, l3_h = 76;
                            int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y + 8;
                            if (ms.x >= l3_x && ms.x < l3_x + l3_w && ms.y >= l3_y && ms.y < l3_y + l3_h) {
                                open_app(ms.y < l3_y + 38 ? WIN_VOLUME : WIN_SOUNDREC);
                                start_open_menu(false); dirty = true; goto frame_keys;
                            }
                        } else if (g_submenu == SUBMENU_ACESSIBILIDADE) {
                            int l3_w = 230, l3_h = 168;
                            int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y + 38;
                            if (ms.x >= l3_x && ms.x < l3_x + l3_w && ms.y >= l3_y && ms.y < l3_y + l3_h) {
                                int idx = (ms.y - (l3_y + 10)) / 30;
                                win_app_t apps[5] = { WIN_MAGNIFIER, WIN_ACC_WIZARD, WIN_UTIL_MGR, WIN_NARRATOR, WIN_OSK };
                                if (idx >= 0 && idx < 5) open_app(apps[idx]);
                                start_open_menu(false); dirty = true; goto frame_keys;
                            }
                        } else if (g_submenu == SUBMENU_COMUNICACOES) {
                            int l3_w = 250, l3_h = 168;
                            int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y + 68;
                            if (ms.x >= l3_x && ms.x < l3_x + l3_w && ms.y >= l3_y && ms.y < l3_y + l3_h) {
                                int idx = (ms.y - (l3_y + 10)) / 30;
                                win_app_t apps[5] = { WIN_NET_WIZARD, WIN_CONN_WIZARD, WIN_RDP, WIN_HYPERTERM, WIN_NETMEETING };
                                if (idx >= 0 && idx < 5) open_app(apps[idx]);
                                start_open_menu(false); dirty = true; goto frame_keys;
                            }
                        } else if (g_submenu == SUBMENU_SISTEMA) {
                            int l3_w = 250, l3_h = 404;
                            int l3_x = clamp_popup_x(l2_x + l2_w + 2, l3_w, sw), l3_y = l2_y - 16;
                            if (l3_y < 8) l3_y = 8;
                            if (ms.x >= l3_x && ms.x < l3_x + l3_w && ms.y >= l3_y && ms.y < l3_y + l3_h) {
                                int idx = (ms.y - (l3_y + 8)) / 28;
                                win_app_t apps[14] = {
                                    WIN_FAST, WIN_BACKUP, WIN_SECURITY, WIN_DEFRAG, WIN_MONITOR,
                                    WIN_CLEANMGR, WIN_CHARMAP, WIN_SYSRESTORE, WIN_TASKS,
                                    WIN_HEXVIEW, WIN_CALENDAR, WIN_FRACTAL, WIN_BENCH, WIN_DEVMGR
                                };
                                if (idx >= 0 && idx < 14) open_app(apps[idx]);
                                start_open_menu(false); dirty = true; goto frame_keys;
                            }
                        }

                        /* 2b. Level 2 Acessorios */
                        int l2_h = 450;
                        if (ms.x >= l2_x && ms.x < l2_x + l2_w && ms.y >= l2_y && ms.y < l2_y + l2_h) {
                            if (ms.y < l2_y + 130) {
                                int idx = (ms.y - (l2_y + 8)) / 30;
                                if (idx == 0) g_submenu = SUBMENU_ENTRETENIMENTO;
                                else if (idx == 1) g_submenu = SUBMENU_ACESSIBILIDADE;
                                else if (idx == 2) g_submenu = SUBMENU_COMUNICACOES;
                                else if (idx == 3) g_submenu = SUBMENU_SISTEMA;
                                dirty = true; goto frame_keys;
                            } else {
                                int idx = (ms.y - (l2_y + 138)) / 30;
                                win_app_t apps[10] = { WIN_NOTEPAD, WIN_WORDPAD, WIN_PAINT, WIN_CALC, WIN_ADDRESSBOOK, WIN_CMD, WIN_FILES, WIN_SYNC, WIN_WINRAR, WIN_TOOLS };
                                if (idx >= 0 && idx < 10) open_app(apps[idx]);
                                start_open_menu(false); dirty = true; goto frame_keys;
                            }
                        }
                    } else if (g_submenu == SUBMENU_PRINCIPAIS) {
                        int l2_w = 230, l2_h = 240;
                        int l2_x = clamp_popup_x(l1_x + l1_w + 2, l2_w, sw), l2_y = l1_y;
                        if (ms.x >= l2_x && ms.x < l2_x + l2_w && ms.y >= l2_y && ms.y < l2_y + l2_h) {
                            int idx = (ms.y - (l2_y + 8)) / 32;
                            win_app_t apps[7] = { WIN_BROWSER, WIN_OUTLOOK, WIN_WMP, WIN_MSN, WIN_MOVIEMAKER, WIN_REMOTE_ASSIST, WIN_TOUR };
                            if (idx >= 0 && idx < 7) open_app(apps[idx]);
                            start_open_menu(false); dirty = true; goto frame_keys;
                        }
                    } else if (g_submenu == SUBMENU_JOGOS) {
                        int l2_w = 246, l2_h = 408;
                        int l2_x = clamp_popup_x(l1_x + l1_w + 2, l2_w, sw), l2_y = l1_y - 12;
                        if (ms.x >= l2_x && ms.x < l2_x + l2_w && ms.y >= l2_y && ms.y < l2_y + l2_h) {
                            int idx = (ms.y - (l2_y + 10)) / 28;
                            win_app_t apps[14] = {
                                WIN_MINES, WIN_HEARTS, WIN_FREECELL, WIN_SOLITAIRE, WIN_SPIDER,
                                WIN_PINBALL, WIN_MSNZONE, WIN_SNAKE, WIN_2048, WIN_BREAKOUT,
                                WIN_PONG, WIN_VIDA, WIN_PORT2, WIN_MPGAME
                            };
                            if (idx >= 0 && idx < 14) open_app(apps[idx]);
                            start_open_menu(false); dirty = true; goto frame_keys;
                        }
                    }

                    /* 3. Level 1 Submenu (Todos os Programas) */
                    if (g_submenu != SUBMENU_NONE) {
                        if (ms.x >= l1_x && ms.x < l1_x + l1_w && ms.y >= l1_y && ms.y < l1_y + l1_h) {
                            int idx = (ms.y - (l1_y + 8)) / 32;
                            if (idx == 0)      { g_submenu = SUBMENU_PRINCIPAIS; dirty = true; goto frame_keys; }
                            else if (idx == 1) { g_submenu = SUBMENU_ACESSORIOS; dirty = true; goto frame_keys; }
                            else if (idx == 2) { g_submenu = SUBMENU_JOGOS;      dirty = true; goto frame_keys; }
                            else if (idx == 4) { open_app(WIN_BROWSER); start_open_menu(false); dirty = true; goto frame_keys; }
                            else if (idx == 5) { open_app(WIN_OUTLOOK); start_open_menu(false); dirty = true; goto frame_keys; }
                            else if (idx == 6) { open_app(WIN_WMP);     start_open_menu(false); dirty = true; goto frame_keys; }
                            else if (idx == 7) { open_app(WIN_MSN);     start_open_menu(false); dirty = true; goto frame_keys; }
                        }
                    }

                    /* 4. Main 2-Column Start Panel */
                    if (ms.x >= sm_x && ms.x < sm_x + sm_w && ms.y >= sm_y && ms.y < sm_y + sm_h) {
                        /* Bottom-Right Desligar / Reiniciar */
                        if (ms.y >= sby && ms.y < sby + 28 && ms.x >= rx) {
                            if (ms.x < rx + 76) power_shutdown();
                            else power_reboot();
                            goto frame_keys;
                        }
                        /* Bottom-Left Search box click stays open */
                        if (ms.x >= lx && ms.x < lx + lw && ms.y >= sby && ms.y < sby + 28) {
                            dirty = true;
                            goto frame_keys;
                        }
                        /* Left Column Items */
                        if (ms.x >= lx && ms.x < lx + lw && ms.y >= ly && ms.y < ly + lh) {
                            if (g_start_qlen > 0) {
                                int idx = (ms.y - (ly + 30)) / 42;
                                if (idx >= 0 && idx < g_start_rcount) {
                                    launch_start_res(&g_start_res[idx]);
                                }
                                dirty = true;
                                goto frame_keys;
                            } else {
                                int ap_y = ly + lh - 36;
                                if (ms.y >= ap_y) {
                                    g_submenu = (g_submenu == SUBMENU_NONE) ? SUBMENU_ALL_PROGS : SUBMENU_NONE;
                                    dirty = true; goto frame_keys;
                                }
                                int row_h = (lh - 46) / 8;
                                if (row_h > 42) row_h = 42;
                                int idx = (ms.y - (ly + 6)) / row_h;
                                win_app_t pinned[8] = {
                                    WIN_BROWSER, WIN_MINICRAFT, WIN_FILES, WIN_NOTEPAD,
                                    WIN_CALC, WIN_PAINT, WIN_TETRIS, WIN_PIANO
                                };
                                if (idx >= 0 && idx < 8) {
                                    open_app(pinned[idx]);
                                    start_open_menu(false);
                                    dirty = true; goto frame_keys;
                                }
                            }
                        }
                        /* Right Column Quick Places */
                        if (ms.x >= rx && ms.x < rx + rw && ms.y >= ly + 84 && ms.y < sby) {
                            int idx = (ms.y - (ly + 84)) / 36;
                            if (idx == 0) { fat32_chdir("/"); files_refresh(); open_app(WIN_FILES); }
                            else if (idx == 1) { fat32_chdir("/DOCS"); files_refresh(); open_app(WIN_FILES); }
                            else if (idx == 2) open_app(WIN_CONTROL);
                            else if (idx == 3) open_app(WIN_TASKS);
                            else if (idx == 4) open_app(WIN_NET_OTA);
                            else if (idx == 5) open_app(WIN_MONITOR);
                            else if (idx == 6) { start_open_menu(false); g_want_term = true; }
                            dirty = true;
                            goto frame_keys;
                        }
                        dirty = true;
                        goto frame_keys;
                    }

                    start_open_menu(false);
                    dirty = true;
                    goto frame_keys;
                }

                /* Hit test windows top-down (Resize borders, Caption buttons, Title drag, Client) */
                int hit_w = -1;
                for (int zi = g_zcount - 1; zi >= 0; zi--) {
                    int wi = g_zorder[zi];
                    const gui_win_t *w = &g_wins[wi];
                    if (!w->open || w->minimized) continue;
                    if (ms.x >= w->x - 2 && ms.x < w->x + w->w + 2 &&
                        ms.y >= w->y - 2 && ms.y < w->y + w->h + 2) {
                        hit_w = wi;
                        break;
                    }
                }

                if (hit_w >= 0) {
                    int prev_top_click = top_win_index();
                    focus_win(hit_w);
                    gui_win_t *w = &g_wins[hit_w];

                    if (!w->maximized) {
                        uint8_t rmask = 0;
                        if (ms.x >= w->x + w->w - 6) rmask |= 1U;
                        if (ms.y >= w->y + w->h - 6) rmask |= 2U;
                        if (ms.x <= w->x + 5 && ms.y > w->y + TITLEBAR_H) rmask |= 4U;
                        if (rmask != 0) {
                            g_resize_win = hit_w;
                            g_resize_mask = rmask;
                            g_resize_sx = ms.x; g_resize_sy = ms.y;
                            g_resize_sw = w->w; g_resize_sh = w->h;
                            g_resize_ox = w->x;
                            dirty = true;
                            goto frame_keys;
                        }
                    }

                    if (ms.y < w->y + TITLEBAR_H) {
                        int bx_end = w->x + w->w - WIN_BORDER;
                        if (ms.x >= bx_end - 38 && ms.x < bx_end) {
                            close_win(hit_w);
                            g_last_tb_win = -1;
                        } else if (ms.x >= bx_end - 65 && ms.x < bx_end - 39) {
                            win_toggle_maximize(hit_w);
                            g_last_tb_win = -1;
                        } else if (ms.x >= bx_end - 92 && ms.x < bx_end - 66) {
                            gui_release_pointer_lock();
                            w->minimized = true;
                            g_last_tb_win = -1;
                        } else {
                            uint32_t now = timer_get_ms();
                            if (g_last_tb_win == hit_w && (now - g_last_tb_ms) < 450U) {
                                win_toggle_maximize(hit_w);
                                g_last_tb_win = -1;
                            } else {
                                g_last_tb_win = hit_w;
                                g_last_tb_ms  = now;
                                g_drag_win = hit_w;
                                g_drag_ox  = ms.x - w->x;
                                g_drag_oy  = ms.y - w->y;
                                g_snap_preview = 0;
                            }
                        }
                        dirty = true;
                    } else {
                        if (handle_app_mouse(w, &ms, &next_cursor)) {
                            if (prev_top_click == hit_w && !dirty && !g_start_open && !g_ctx_open && !g_pz_open && !g_hdd_modal) {
                                client_dirty = true;
                                client_win = hit_w;
                            } else {
                                dirty = true;
                            }
                        } else if (prev_top_click != hit_w) {
                            dirty = true;
                        }
                    }
                    goto frame_keys;
                }

                /* Desktop icon/folder click (select, drag to move, double-click to open) */
                bool hit_ic = false;
                int total_ic = desk_total_items();
                for (int i = total_ic - 1; i >= 0; i--) {
                    int ix, iy;
                    icon_rect(i, &ix, &iy);
                    if (g_icons_on && ms.x >= ix - 6 && ms.x < ix + 78 && ms.y >= iy - 4 && ms.y < iy + 76) {
                        hit_ic = true;
                        uint32_t now = timer_get_ms();
                        if (g_last_ic_idx == i && (now - g_last_ic_ms) < 550U) {
                            desk_open_item(i);
                            g_last_ic_idx = -1;
                            g_drag_ic = -1;
                        } else {
                            g_sel_icon      = i;
                            g_last_ic_idx   = i;
                            g_last_ic_ms    = now;
                            g_drag_ic       = i;
                            g_drag_ic_sx    = ms.x;
                            g_drag_ic_sy    = ms.y;
                            g_drag_ic_ox    = ms.x - ix;
                            g_drag_ic_oy    = ms.y - iy;
                            g_drag_ic_moved = false;
                        }
                        dirty = true;
                        break;
                    }
                }
                if (!hit_ic && g_sel_icon != -1) {
                    g_sel_icon = -1;
                    dirty = true;
                }
            } else {
                /* Continuous mouse hover / drag inside top focused window */
                int tw = top_win_index();
                if (tw >= 0) {
                    gui_win_t *w = &g_wins[tw];
                    int cx, cy, cw, ch;
                    win_client_rect(w, &cx, &cy, &cw, &ch);
                    if (ms.x >= cx && ms.x < cx + cw && ms.y >= cy && ms.y < cy + ch) {
                        if (handle_app_mouse(w, &ms, &next_cursor)) {
                            if (!dirty && !g_start_open && !g_ctx_open && !g_pz_open && !g_hdd_modal) {
                                client_dirty = true;
                                client_win = tw;
                            } else {
                                dirty = true;
                            }
                        }
                    }
                }
            }
        }

frame_keys:
        while (kbd_has_key()) {
            uint8_t k = kbd_getc_nonblock();

            if (k == KEY_WIN) {
                start_open_menu(!g_start_open);
                dirty = true;
                continue;
            }

            if (g_pz_open) {
                if (k == KEY_ESC) g_pz_open = false;
                dirty = true;
                continue;
            }

            /* Win7 Start Menu Live Search Keyboard Input */
            if (g_start_open) {
                if (k == KEY_ESC) {
                    if (g_start_qlen > 0) {
                        g_start_qlen = 0; g_start_query[0] = '\0';
                        start_rebuild_search();
                    } else {
                        start_open_menu(false);
                    }
                    dirty = true;
                    continue;
                } else if (k == KEY_DOWN) {
                    if (g_start_rcount > 0) g_start_rsel = (g_start_rsel + 1) % g_start_rcount;
                    dirty = true; continue;
                } else if (k == KEY_UP) {
                    if (g_start_rcount > 0) g_start_rsel = (g_start_rsel - 1 + g_start_rcount) % g_start_rcount;
                    dirty = true; continue;
                } else if (k == '\n') {
                    if (g_start_qlen > 0 && g_start_rcount > 0 && g_start_rsel >= 0 && g_start_rsel < g_start_rcount) {
                        launch_start_res(&g_start_res[g_start_rsel]);
                        dirty = true; continue;
                    }
                } else if (k == '\b') {
                    if (g_start_qlen > 0) {
                        g_start_query[--g_start_qlen] = '\0';
                        start_rebuild_search();
                        dirty = true;
                    }
                    continue;
                } else if (k_isprint((char)k) && g_start_qlen < START_SEARCH_MAX - 2) {
                    g_start_query[g_start_qlen++] = (char)k;
                    g_start_query[g_start_qlen] = '\0';
                    g_submenu = SUBMENU_NONE;
                    g_start_rsel = 0;
                    start_rebuild_search();
                    dirty = true;
                    continue;
                }
            }

            int tw = top_win_index();
            if (k == KEY_CTRL_Q && tw >= 0) {
                close_win(tw);
                dirty = true;
                continue;
            }
            int z_before = g_zcount;
            bool handled_focus = false;
            if (tw >= 0 && g_wins[tw].app == WIN_CALC && aex_key("CALC.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_BROWSER && aex_sub_key("CHROME.AEX", WIN_BROWSER, k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_NET_OTA && g_ota_editing) {
                if (k == '\n') {
                    g_ota_editing = false;
                    updater_set_url(g_ota_edit);
                } else if (k == 27) {
                    g_ota_editing = false;
                } else if (k == '\b') {
                    if (g_ota_edit_len > 0) g_ota_edit[--g_ota_edit_len] = '\0';
                } else if (k_isprint((char)k) && g_ota_edit_len < (int)sizeof(g_ota_edit) - 2) {
                    g_ota_edit[g_ota_edit_len++] = (char)k;
                    g_ota_edit[g_ota_edit_len] = '\0';
                }
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_FILES && g_f32_renaming) {
                int rlen = (int)k_strlen(g_f32_ren_buf);
                if (k == 27) {
                    g_f32_renaming = false;
                    k_strcpy(g_f32_msg, "Renomeacao cancelada");
                } else if (k == '\n') {
                    if (fat32_is_mounted() && g_file_sel >= 0 && g_file_sel < g_f32_count && g_f32_ren_buf[0]) {
                        fat32_vol_info_t vi;
                        fat32_get_vol_info(&vi);
                        if (disk_needs_confirmation(vi.dev_idx)) {
                            g_hdd_modal = true; g_hdd_modal_dev = vi.dev_idx;
                        } else if (fat32_rename(g_f32_entries[g_file_sel].name, g_f32_ren_buf)) {
                            files_refresh();
                            k_strcpy(g_f32_msg, "Renomeado no FAT32!");
                        } else {
                            k_strncpy(g_f32_msg, fat32_get_last_err(), sizeof(g_f32_msg) - 1U);
                        }
                    }
                    g_f32_renaming = false;
                } else if (k == '\b') {
                    if (rlen > 0) g_f32_ren_buf[rlen - 1] = '\0';
                } else if (k_isprint((char)k) && k != '/' && k != '\\' && rlen < FAT32_MAX_NAME - 2) {
                    g_f32_ren_buf[rlen] = (char)k;
                    g_f32_ren_buf[rlen + 1] = '\0';
                }
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_NOTEPAD && notepad_ensure_buf()) {
                if (g_note_name_ed) {
                    int nlen = (int)k_strlen(g_note_name);
                    if (k == '\n' || k == 27) {
                        g_note_name_ed = false;
                        k_strcpy(g_note_msg, "Nome definido");
                    } else if (k == '\b') {
                        if (nlen > 0) g_note_name[nlen - 1] = '\0';
                    } else if (k_isprint((char)k) && k != '/' && k != '\\' && nlen < FAT32_MAX_NAME - 2) {
                        g_note_name[nlen] = (char)k;
                        g_note_name[nlen + 1] = '\0';
                    }
                    handled_focus = true;
                } else if (k == KEY_UP) {
                    if (g_note_scroll > 0) g_note_scroll--;
                    handled_focus = true;
                } else if (k == KEY_DOWN) {
                    g_note_scroll++;
                    handled_focus = true;
                } else if (k == KEY_PGUP) {
                    g_note_scroll = g_note_scroll > 5 ? (g_note_scroll - 5) : 0;
                    handled_focus = true;
                } else if (k == KEY_PGDN) {
                    g_note_scroll += 5;
                    handled_focus = true;
                } else if (k == '\b') {
                    if (g_note_len > 0) g_note_buf[--g_note_len] = '\0';
                    handled_focus = true;
                } else if (k == '\n' && g_note_len < NOTE_BUF_MAX - 2) {
                    g_note_buf[g_note_len++] = '\n'; g_note_buf[g_note_len] = '\0';
                    handled_focus = true;
                } else if (k_isprint((char)k) && g_note_len < NOTE_BUF_MAX - 2) {
                    g_note_buf[g_note_len++] = (char)k; g_note_buf[g_note_len] = '\0';
                    handled_focus = true;
                }
            } else if (tw >= 0 && g_wins[tw].app == WIN_MINICRAFT && aex_key("MINICRAF.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && (g_wins[tw].app == WIN_TETRIS || g_wins[tw].app == WIN_FLAPPY ||
                                   g_wins[tw].app == WIN_PIANO || g_wins[tw].app == WIN_CONVERTER) &&
                       aex_sub_key("EXTRA.AEX", g_wins[tw].app, k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app >= WIN_SNAKE && g_wins[tw].app <= WIN_BENCH &&
                       aex_sub_key("MORE.AEX", g_wins[tw].app, k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_VIDA && aex_key("VIDA.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_PORT2 && aex_key("PORT2.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_WINRAR && aex_key("WINRAR.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_MPGAME && aex_key("MPGAME.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_TOOLS && aex_key("TOOLS.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_ARCADE && aex_key("ARCADE.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_STORE && aex_key("STORE.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_DOOM && aex_key("DOOM.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_CENTENA && aex_key("APPS100.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_CS && aex_key("CS.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_EXEPORTR && aex_key("EXEPORTR.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_FOTOS && aex_key("FOTOS.AEX", k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_DEVMGR && devmgr_handle_key(k)) {
                handled_focus = true;
            } else if (tw >= 0 && g_wins[tw].app == WIN_WIFI && wifi_gui_handle_key(k)) {
                handled_focus = true;
            } else if (tw >= 0 && app_uses_xpapps(g_wins[tw].app) &&
                       aex_sub_key("XPAPPS.AEX", g_wins[tw].app, k)) {
                handled_focus = true;
            }

            if (handled_focus) {
                if (!dirty && !g_start_open && !g_ctx_open && !g_pz_open && !g_hdd_modal &&
                    g_zcount == z_before && tw == top_win_index() && g_wins[tw].open) {
                    client_dirty = true;
                    client_win = tw;
                } else {
                    dirty = true;
                }
                continue;
            }
            if (k == '\n' && g_sel_icon >= 0 && g_sel_icon < desk_total_items()) {
                desk_open_item(g_sel_icon);
                dirty = true;
            } else if (k == KEY_DEL && g_sel_icon >= DESK_BUILTIN_COUNT && g_sel_icon < desk_total_items()) {
                desk_delete_folder(g_sel_icon - DESK_BUILTIN_COUNT);
                dirty = true;
            } else if (k == KEY_CTRL_Q && tw >= 0) {
                close_win(tw);
                dirty = true;
            } else if (k == KEY_ESC) {
                if (g_ctx_open) { g_ctx_open = false; g_ctx_folder_idx = -1; }
                else start_open_menu(!g_start_open);
                dirty = true;
            }
        }

        if (dirty) {
            render_desktop(ms.x, ms.y, next_cursor);
            dirty = false;
            client_dirty = false;
            prev_mx = ms.x;
            prev_my = ms.y;
            cur_cursor = next_cursor;
        } else if (client_dirty) {
            if (!g_start_open && !g_ctx_open && !g_pz_open && !g_hdd_modal &&
                client_win == top_win_index() && render_focused_client(client_win, ms.x, ms.y, next_cursor)) {
                client_dirty = false;
                prev_mx = ms.x;
                prev_my = ms.y;
                cur_cursor = next_cursor;
            } else {
                render_desktop(ms.x, ms.y, next_cursor);
                client_dirty = false;
                prev_mx = ms.x;
                prev_my = ms.y;
                cur_cursor = next_cursor;
            }
        } else if (mouse_moved || next_cursor != cur_cursor) {
            gfx_update_cursor_only(prev_mx, prev_my, ms.x, ms.y, next_cursor);
            prev_mx = ms.x;
            prev_my = ms.y;
            cur_cursor = next_cursor;
        } else {
            if (sched_need_resched()) sched_yield();
            if (!kbd_has_key()) power_idle_hlt();
        }
    }

    vga_set_gfx_mirror(true);
    vga_clear();
    return true;
}
