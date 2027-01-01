/*
 * Aether-x86 OS - STORE.AEX (Central de Downloads / Loja Aether)
 * Launches built-in DOOM 3D / SNES-Lite / Ports / Tools, installs offline docs,
 * and downloads real HTTP files (ROMs .SMC/.SFC, .WAD, .AEX, docs) to FAT32/RAMFS.
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define C_BG      RGB(15, 23, 42)
#define C_BAR     RGB(22, 30, 48)
#define C_CARD    RGB(26, 36, 56)
#define C_BORDER  RGB(71, 85, 105)
#define C_ACCENT  RGB(56, 189, 248)
#define C_GREEN   RGB(34, 197, 94)
#define C_YELLOW  RGB(250, 204, 21)
#define C_RED     RGB(239, 68, 68)
#define C_PURPLE  RGB(147, 51, 234)
#define C_WHITE   RGB(248, 250, 252)
#define C_MUTED   RGB(148, 163, 184)

static const aex_api_t *g_api = NULL;
static bool g_inited = false;
static int  g_cat = 0; /* 0=Todos, 1=DOOM, 2=SNES, 3=Apps, 4=Docs */
static bool g_url_focus = false;
static char g_url[96] = "http://neverssl.com/";
static char g_status[80] = "Pronto! Escolha um item ou digite uma URL HTTP para baixar.";
static uint32_t g_last_dl_bytes = 0;

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr);

__attribute__((section(".aex_hdr"), used))
const aex_hdr_t g_aex_hdr = {
    .magic       = AEX_MAGIC,
    .abi_ver     = AEX_ABI_VER,
    .flags       = 0,
    .load_vaddr  = AEX_LOAD_VADDR,
    .entry_vaddr = (uint32_t)(uintptr_t)aex_main,
    .file_size   = 0,
    .bss_size    = AEX_BSS_PAD,
    .win_w       = 640,
    .win_h       = 468,
    .title       = "Central de Downloads",
    .reserved    = { 0, 0 },
};

enum {
    ACT_OPEN_ARCADE  = 1,
    ACT_OPEN_PORT2   = 2,
    ACT_OPEN_TOOLS   = 3,
    ACT_OPEN_WIFI    = 4,
    ACT_SAVE_REDE    = 5,
    ACT_SAVE_ROMS    = 6,
    ACT_HTTP_TEST    = 7,
    ACT_HTTP_FREEDM  = 8,
    ACT_OPEN_DOOM    = 9,
    ACT_OPEN_CENTENA = 10,
};

typedef struct {
    int         cat;
    const char *title;
    const char *desc;
    const char *btn;
    uint32_t    color;
    int         action;
} store_item_t;

static const store_item_t G_ITEMS[] = {
    { 1, "DOOM Real (id 1993 + WAD)",  "PureDOOM + DOOM1.WAD c/ som HDA",      "Jogar",    C_RED,           ACT_OPEN_DOOM },
    { 2, "Emulador SNES-Lite",         "65C816 + PPU + carregador .SMC/.SFC",  "Abrir",    C_PURPLE,        ACT_OPEN_ARCADE },
    { 3, "100 Apps+ Suite (Centena)",  "100 aplicativos interativos (.AEX)",   "Abrir",    RGB(2,132,199),  ACT_OPEN_CENTENA },
    { 1, "Freedoom (HTTP Info)",       "Baixa info em /DOOM/FREEDOOM.HTM",     "Baixar",   RGB(217,119,6),  ACT_HTTP_FREEDM },
    { 2, "Guia ROMs SNES (.SMC/.SFC)", "Salva /ROMS/LEIA_ME.TXT (offline)",    "Instalar", C_GREEN,         ACT_SAVE_ROMS },
    { 4, "Guia Rede & Drivers PC",     "Salva /DOCS/REDE.TXT (8811CU/RJ45)",   "Instalar", C_GREEN,         ACT_SAVE_REDE },
    { 4, "Teste HTTP Real (neverssl)", "Baixa http://neverssl.com/ no disco",  "Baixar",   RGB(37,99,235),  ACT_HTTP_TEST },
    { 3, "Ports GitHub (15 Jogos)",    "Suite de jogos open-source (.AEX)",    "Abrir",    RGB(14,165,233), ACT_OPEN_PORT2 },
    { 3, "Ferramentas GitHub (15)",    "Suite de utilitarios C (.AEX)",        "Abrir",    RGB(20,184,166), ACT_OPEN_TOOLS },
};
#define NUM_ITEMS 9

static bool hit_rect(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}

static bool save_payload(const char *path, const char *ram_name, const void *data, uint32_t size) {
    if (g_api->fat32_is_mounted && g_api->fat32_is_mounted()) {
        if (g_api->fat32_mkdir) {
            if (g_api->k_strncmp(path, "/ROMS/", 6) == 0) g_api->fat32_mkdir("/ROMS");
            else if (g_api->k_strncmp(path, "/DOOM/", 6) == 0) g_api->fat32_mkdir("/DOOM");
            else if (g_api->k_strncmp(path, "/APPS/", 6) == 0) g_api->fat32_mkdir("/APPS");
            else if (g_api->k_strncmp(path, "/DOCS/", 6) == 0) g_api->fat32_mkdir("/DOCS");
        }
        if (g_api->fat32_write_file(path, data, size)) {
            g_api->k_strcpy(g_status, "Salvo em FAT32: ");
            g_api->k_strcat(g_status, path);
            return true;
        }
    }
    if (g_api->ramfs_write && g_api->ramfs_write(ram_name, data, size, false)) {
        g_api->k_strcpy(g_status, "Salvo em RAMFS (FAT32 offline): ");
        g_api->k_strcat(g_status, ram_name);
        return true;
    }
    g_api->k_strcpy(g_status, "Erro ao gravar arquivo no disco/RAMFS.");
    return false;
}

static void pick_dest_for_url(const char *url, char *out_path, char *out_ram) {
    const char *slash = url;
    for (const char *p = url; *p; p++) {
        if (*p == '/') slash = p + 1;
    }
    char fname[24];
    int k = 0;
    for (int i = 0; slash[i] && slash[i] != '?' && slash[i] != '#' && k < 18; i++) {
        char c = slash[i];
        if (c >= 'a' && c <= 'z') c = (char)(c - 32);
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-')
            fname[k++] = c;
    }
    fname[k] = '\0';
    if (k == 0) g_api->k_strcpy(fname, "DOWNLOAD.BIN");
    g_api->k_strcpy(out_ram, fname);

    const char *dir = "/DOCS/";
    if (g_api->k_strstr(fname, ".SMC") || g_api->k_strstr(fname, ".SFC")) dir = "/ROMS/";
    else if (g_api->k_strstr(fname, ".WAD")) dir = "/DOOM/";
    else if (g_api->k_strstr(fname, ".AEX")) dir = "/APPS/";

    g_api->k_strcpy(out_path, dir);
    g_api->k_strcat(out_path, fname);
}

static void do_http_download(const char *url) {
    if (!g_api->net_link_up || !g_api->net_link_up()) {
        g_api->k_strcpy(g_status, "Sem rede! Conecte cabo RJ-45 (DHCP) ou USB Android abaixo.");
        return;
    }
    uint32_t cap = 65536U;
    uint8_t *buf = (uint8_t *)g_api->kmalloc(cap);
    if (!buf) { g_api->k_strcpy(g_status, "Sem RAM livre para download HTTP."); return; }

    g_api->k_strcpy(g_status, "Baixando via HTTP...");
    uint32_t got = 0;
    int http_st = 0;
    bool ok = g_api->net_http_download(url, buf, cap, &got, &http_st, true, false);
    if (!ok || got == 0) {
        g_api->kfree(buf);
        char nb[12];
        g_api->k_strcpy(g_status, "Falha HTTP (status=");
        g_api->k_itoa(http_st, nb); g_api->k_strcat(g_status, nb);
        g_api->k_strcat(g_status, "). Verifique URL http://.");
        return;
    }
    g_last_dl_bytes = got;
    char path[40], rname[28];
    pick_dest_for_url(url, path, rname);
    save_payload(path, rname, buf, got);
    g_api->kfree(buf);
}

static void run_action(int act) {
    switch (act) {
        case ACT_OPEN_ARCADE:
            if (g_api->gui_open_app) g_api->gui_open_app(WIN_ARCADE);
            break;
        case ACT_OPEN_DOOM:
            if (g_api->gui_open_app) g_api->gui_open_app(WIN_DOOM);
            break;
        case ACT_OPEN_CENTENA:
            if (g_api->gui_open_app) g_api->gui_open_app(WIN_CENTENA);
            break;
        case ACT_OPEN_PORT2:
            if (g_api->gui_open_app) g_api->gui_open_app(WIN_PORT2);
            break;
        case ACT_OPEN_TOOLS:
            if (g_api->gui_open_app) g_api->gui_open_app(WIN_TOOLS);
            break;
        case ACT_OPEN_WIFI:
            if (g_api->gui_open_app) g_api->gui_open_app(WIN_WIFI);
            break;
        case ACT_SAVE_REDE: {
            static const char doc[] =
                "=== REDE & DRIVERS AETHER-X86 ===\r\n"
                "Ethernet RJ-45: Realtek PCIe FE (suportado via rtl8169.c)\r\n"
                "USB Tethering: Android RNDIS / CDC-ECM via EHCI\r\n"
                "Wi-Fi USB: Realtek 8811CU (0BDA:C811 + eject ZeroCD 1A2B).\r\n"
                "Nota: Associacao 802.11ac exige firmware proprietario RTW88.\r\n"
                "Audio: Intel 5-Series HDA (8086:3B56) + sonda NVIDIA HDMI.\r\n";
            save_payload("/DOCS/REDE.TXT", "REDE.TXT", doc, (uint32_t)g_api->k_strlen(doc));
            break;
        }
        case ACT_SAVE_ROMS: {
            static const char doc[] =
                "=== COMO CARREGAR ROMS SNES NO AETHER-X86 ===\r\n"
                "1. Copie arquivos .SMC ou .SFC (LoROM) para a pasta /ROMS\r\n"
                "2. Abra 'DOOM 3D & Emulador SNES' -> aba 'Emulador SNES'\r\n"
                "3. Clique em 'Abrir .SMC' (cabecalho de 512B e removido auto).\r\n"
                "4. Tambem inclui o homebrew nativo Aether Star Runner (65C816).\r\n";
            save_payload("/ROMS/LEIA_ME.TXT", "ROMS_INFO.TXT", doc, (uint32_t)g_api->k_strlen(doc));
            break;
        }
        case ACT_HTTP_TEST:
            do_http_download("http://neverssl.com/");
            break;
        case ACT_HTTP_FREEDM:
            do_http_download("http://freedoom.github.io/");
            break;
        default: break;
    }
}

static void draw_store(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);

    /* Header */
    g_api->gfx_fill_rect(cx, cy, cw, 38, C_BAR);
    g_api->gfx_line(cx, cy + 38, cx + cw, cy + 38, C_ACCENT);
    g_api->gfx_draw_text_bold(cx + 14, cy + 12, "Central de Downloads / Loja Aether", C_WHITE);
    g_api->gfx_fill_rounded_rect(cx + cw - 122, cy + 7, 108, 24, 4, RGB(37, 99, 235));
    g_api->gfx_draw_text_bold(cx + cw - 108, cy + 12, "Wi-Fi / Rede", C_WHITE);

    /* Category tabs */
    static const char *cats[5] = { "Todos", "DOOM", "SNES", "Apps", "Docs" };
    for (int i = 0; i < 5; i++) {
        int tx = cx + 12 + i * 86;
        g_api->gfx_fill_rounded_rect(tx, cy + 46, 78, 24, 4, g_cat == i ? C_ACCENT : C_CARD);
        g_api->gfx_draw_text_bold(tx + 14, cy + 51, cats[i], g_cat == i ? RGB(10, 14, 24) : C_WHITE);
    }

    /* Custom URL Bar */
    int uy = cy + 78;
    g_api->gfx_draw_text(cx + 14, uy + 6, "URL:", C_MUTED);
    g_api->gfx_fill_rect(cx + 48, uy, cw - 166, 26, RGB(12, 18, 30));
    g_api->gfx_rect(cx + 48, uy, cw - 166, 26, g_url_focus ? C_ACCENT : C_BORDER);
    g_api->gfx_draw_text(cx + 56, uy + 6, g_url, C_WHITE);
    g_api->gfx_fill_rounded_rect(cx + cw - 110, uy, 96, 26, 4, C_GREEN);
    g_api->gfx_draw_text_bold(cx + cw - 100, uy + 6, "Baixar URL", RGB(10, 20, 14));

    /* Catalog grid (2 columns, fits up to 10 cards / 5 rows) */
    int shown = 0;
    int col_w = (cw - 36) / 2;
    int y0 = cy + 110;
    for (int i = 0; i < NUM_ITEMS; i++) {
        if (g_cat != 0 && G_ITEMS[i].cat != g_cat) continue;
        int col = shown % 2;
        int row = shown / 2;
        int x = cx + 12 + col * (col_w + 12);
        int y = y0 + row * 54;
        if (y + 48 > cy + ch - 68) break;
        g_api->gfx_fill_rounded_rect(x, y, col_w, 48, 5, C_CARD);
        g_api->gfx_rect(x, y, col_w, 48, C_BORDER);
        g_api->gfx_fill_rect(x + 2, y + 6, 4, 36, G_ITEMS[i].color);
        g_api->gfx_draw_text_bold(x + 12, y + 6, G_ITEMS[i].title, C_WHITE);
        g_api->gfx_draw_text(x + 12, y + 25, G_ITEMS[i].desc, C_MUTED);
        g_api->gfx_fill_rounded_rect(x + col_w - 76, y + 11, 68, 26, 4, G_ITEMS[i].color);
        g_api->gfx_draw_text_bold(x + col_w - 68, y + 16, G_ITEMS[i].btn, C_WHITE);
        shown++;
    }

    /* Footer Network Status & Quick Connect */
    int fy = cy + ch - 64;
    g_api->gfx_fill_rect(cx, fy, cw, 64, C_BAR);
    g_api->gfx_line(cx, fy, cx + cw, fy, C_BORDER);

    char netline[64];
    const net_config_t *nc = g_api->net_get_config ? g_api->net_get_config() : NULL;
    if (g_api->net_link_up && g_api->net_link_up() && nc && nc->ip != 0) {
        char ipb[20];
        g_api->k_format_ip(nc->ip, ipb);
        g_api->k_strcpy(netline, "Online: ");
        g_api->k_strcat(netline, nc->nic_name);
        g_api->k_strcat(netline, " ("); g_api->k_strcat(netline, ipb); g_api->k_strcat(netline, ")");
    } else {
        g_api->k_strcpy(netline, "Offline (use Realtek RJ-45 DHCP ou USB Android)");
    }
    g_api->gfx_draw_text_bold(cx + 12, fy + 8, netline, (nc && nc->ip) ? C_GREEN : C_YELLOW);
    g_api->gfx_draw_text(cx + 12, fy + 28, g_status, C_ACCENT);

    if (g_last_dl_bytes > 0) {
        char bs[28], nb[12];
        g_api->k_strcpy(bs, "Ultimo: "); g_api->k_utoa(g_last_dl_bytes, nb, 10);
        g_api->k_strcat(bs, nb); g_api->k_strcat(bs, " B");
        g_api->gfx_draw_text(cx + 12, fy + 45, bs, C_MUTED);
    }

    g_api->gfx_fill_rounded_rect(cx + cw - 248, fy + 16, 114, 28, 4, RGB(37, 99, 235));
    g_api->gfx_draw_text_bold(cx + cw - 238, fy + 23, "Conectar DHCP", C_WHITE);
    g_api->gfx_fill_rounded_rect(cx + cw - 126, fy + 16, 114, 28, 4, C_GREEN);
    g_api->gfx_draw_text_bold(cx + cw - 114, fy + 23, "USB Android", RGB(10, 20, 14));
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    if (!g_inited) g_inited = true;

    switch (op) {
        case AEX_OP_INIT: g_inited = true; return 1;
        case AEX_OP_DRAW: draw_store(a, b, c, d); return 1;
        case AEX_OP_MOUSE: {
            const mouse_state_t *ms = (const mouse_state_t *)ptr;
            if (!ms || !ms->left_pressed) return 0;
            int cx = a, cy = b, cw = c, ch = d;

            if (hit_rect(ms, cx + cw - 122, cy + 7, 108, 24)) { run_action(ACT_OPEN_WIFI); return 1; }
            for (int i = 0; i < 5; i++) {
                if (hit_rect(ms, cx + 12 + i * 86, cy + 46, 78, 24)) { g_cat = i; return 1; }
            }
            int uy = cy + 78;
            if (hit_rect(ms, cx + 48, uy, cw - 166, 26)) { g_url_focus = true; return 1; }
            g_url_focus = false;
            if (hit_rect(ms, cx + cw - 110, uy, 96, 26)) { do_http_download(g_url); return 1; }

            int shown = 0, col_w = (cw - 36) / 2, y0 = cy + 110;
            for (int i = 0; i < NUM_ITEMS; i++) {
                if (g_cat != 0 && G_ITEMS[i].cat != g_cat) continue;
                int x = cx + 12 + (shown % 2) * (col_w + 12);
                int y = y0 + (shown / 2) * 54;
                if (y + 48 <= cy + ch - 68 && hit_rect(ms, x + col_w - 76, y + 11, 68, 26)) {
                    run_action(G_ITEMS[i].action);
                    return 1;
                }
                shown++;
            }

            int fy = cy + ch - 64;
            if (hit_rect(ms, cx + cw - 248, fy + 16, 114, 28)) {
                bool ok = g_api->net_dhcp_discover && g_api->net_dhcp_discover(false);
                g_api->k_strcpy(g_status, ok ? "DHCP OK! Internet RJ-45 pronta." : "Sem resposta DHCP.");
                return 1;
            }
            if (hit_rect(ms, cx + cw - 126, fy + 16, 114, 28)) {
                bool ok = g_api->net_try_usb_tether && g_api->net_try_usb_tether(false);
                if (ok && g_api->net_dhcp_discover) g_api->net_dhcp_discover(false);
                g_api->k_strcpy(g_status, ok ? "USB Android conectado!" : "Nenhum Android em modo Tether USB.");
                return 1;
            }
            return 0;
        }
        case AEX_OP_KEY: {
            if (!g_url_focus) return 0;
            uint8_t k = (uint8_t)a;
            int len = (int)g_api->k_strlen(g_url);
            if (k == '\n' || k == '\r') { do_http_download(g_url); return 1; }
            if (k == '\b' || k == 127) { if (len > 0) g_url[len - 1] = '\0'; return 1; }
            if (k >= 32 && k < 127 && len + 1 < (int)sizeof(g_url)) {
                g_url[len] = (char)k;
                g_url[len + 1] = '\0';
                return 1;
            }
            return 0;
        }
        default: return 0;
    }
}
