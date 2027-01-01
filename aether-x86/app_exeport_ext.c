/*
 * Aether-x86 OS v3.19 - EXEPORTR.AEX (AetherEXE: Analisador, Downloader FTP/LAN & Portador .EXE -> .AEX)
 * Real MZ/PE32/PE32+ binary header inspector, Import Table RVA parser (DLLs + Win32 APIs),
 * Direct FTP/HTTP LAN downloader (raw IP supported without HTTPS rewrite),
 * and Win32 -> aex_api_t C scaffold generator.
 * Pure freestanding 32-bit C (zero libc, zero float, zero 64-bit div).
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define C_BG      RGB(15, 23, 42)
#define C_BAR     RGB(22, 32, 52)
#define C_CARD    RGB(30, 41, 59)
#define C_CARD_HI RGB(40, 56, 82)
#define C_BORDER  RGB(71, 85, 105)
#define C_ACCENT  RGB(56, 189, 248)
#define C_GREEN   RGB(34, 197, 94)
#define C_YELLOW  RGB(250, 204, 21)
#define C_ORANGE  RGB(249, 115, 22)
#define C_RED     RGB(239, 68, 68)
#define C_PURPLE  RGB(168, 85, 247)
#define C_WHITE   RGB(248, 250, 252)
#define C_MUTED   RGB(148, 163, 184)

#define MAX_FILES    20
#define MAX_SECS     8
#define MAX_DLLS     12
#define MAX_APIS     10
#define BUF_CAP      262144U

typedef struct {
    char     path[128];
    char     name[24];
    uint32_t size;
    bool     is_ramfs;
    bool     is_remote_ftp;
    bool     is_dir;
} exe_file_t;

typedef struct {
    char     name[12];
    uint32_t vaddr;
    uint32_t vsize;
    uint32_t raw_off;
    uint32_t raw_size;
    uint32_t flags;
} pe_sec_t;

typedef struct {
    bool     valid;
    int      kind; /* 0=Desconhecido, 1=DOS MZ 16b, 2=PE32 x86, 3=PE32+ x64, 4=AEX1 Nativo, 5=ELF */
    uint16_t machine;
    uint16_t subsystem;
    uint16_t num_secs;
    uint32_t pe_off;
    uint32_t entry_rva;
    uint32_t image_base;
    uint32_t file_size;
    uint32_t ts;
    uint32_t imp_rva;
    bool     has_dotnet;
    bool     has_dx;
    bool     has_gl;
    bool     has_gui;
    bool     has_net;
    bool     has_audio;
    int      sec_count;
    pe_sec_t secs[MAX_SECS];
    int      dll_count;
    char     dlls[MAX_DLLS][20];
    int      api_count;
    char     apis[MAX_APIS][24];
    int      compat_pct;
    char     verdict[44];
    char     note[64];
    char     dos_preview[96];
} pe_info_t;

static const aex_api_t *g_api = NULL;
static bool g_inited = false;
static int  g_tab = 0; /* 0=Arquivos/FTP, 1=Analisar PE, 2=Portar .AEX, 3=API Win32 */
static exe_file_t g_files[MAX_FILES];
static int  g_file_count = 0;
static int  g_sel = -1;
static pe_info_t g_pe;
static char g_cur_path[64];
static char g_status[84];
static char g_last_out_path[48];
static char g_sandbox_out[160];
static char g_ftp_url[96] = "192.168.43.1:2121";
static bool g_url_edit = false;
static int  g_url_len = 17;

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
    .title       = "AetherEXE - Portador .EXE",
    .reserved    = { 0, 0 },
};

static uint16_t rd16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static bool hit_rect(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}

static bool is_exec_name(const char *nm) {
    int len = (int)g_api->k_strlen(nm);
    if (len < 4) return false;
    const char *ext = nm + len - 4;
    if (g_api->k_strcasecmp(ext, ".EXE") == 0) return true;
    if (g_api->k_strcasecmp(ext, ".COM") == 0) return true;
    if (g_api->k_strcasecmp(ext, ".DLL") == 0) return true;
    if (g_api->k_strcasecmp(ext, ".AEX") == 0) return true;
    if (g_api->k_strcasecmp(ext, ".BAT") == 0) return true;
    return false;
}

static void add_file_entry(const char *path, const char *name, uint32_t size,
                           bool is_ram, bool is_remote, bool is_dir) {
    if (g_file_count >= MAX_FILES) return;
    for (int i = 0; i < g_file_count; i++) {
        if (g_api->k_strcasecmp(g_files[i].path, path) == 0) return;
    }
    exe_file_t *f = &g_files[g_file_count++];
    g_api->k_strncpy(f->path, path, 127); f->path[127] = '\0';
    g_api->k_strncpy(f->name, name, 23); f->name[23] = '\0';
    f->size = size;
    f->is_ramfs = is_ram;
    f->is_remote_ftp = is_remote;
    f->is_dir = is_dir;
}

static void scan_dir(const char *dir) {
    if (!g_api->fat32_is_mounted || !g_api->fat32_is_mounted()) return;
    fat32_entry_t ents[24];
    int n = g_api->fat32_list(dir, ents, 24);
    for (int i = 0; i < n && g_file_count < MAX_FILES; i++) {
        if (ents[i].is_dir) continue;
        if (!is_exec_name(ents[i].name)) continue;
        char full[64];
        if (g_api->k_strcmp(dir, "/") == 0) {
            g_api->k_strcpy(full, "/");
            g_api->k_strcat(full, ents[i].name);
        } else {
            g_api->k_strcpy(full, dir);
            g_api->k_strcat(full, "/");
            g_api->k_strcat(full, ents[i].name);
        }
        add_file_entry(full, ents[i].name, ents[i].size, false, false, false);
    }
}

static void refresh_files(void) {
    g_file_count = 0;
    scan_dir("/EXE");
    scan_dir("/");
    scan_dir("/APPS");
    scan_dir("/DOOM");
    for (int i = 0; i < 16 && g_file_count < MAX_FILES; i++) {
        const ramfs_file_t *rf = g_api->ramfs_get(i);
        if (!rf || !rf->used) continue;
        if (is_exec_name(rf->name)) {
            add_file_entry(rf->name, rf->name, rf->size, true, false, false);
        }
    }
    if (g_sel >= g_file_count) g_sel = g_file_count - 1;
    if (g_sel < 0 && g_file_count > 0) g_sel = 0;
    if (g_file_count == 0) {
        g_api->k_strcpy(g_status, "Coloque .EXE em /EXE, use 'Criar DEMO.EXE' ou conecte via FTP!");
    } else {
        char nb[12];
        g_api->k_itoa(g_file_count, nb);
        g_api->k_strcpy(g_status, nb);
        g_api->k_strcat(g_status, " arquivo(s) local(is). Digite IP FTP acima p/ baixar .EXE.");
    }
}

static void normalize_lan_url(const char *raw, char *out, int cap, bool *out_is_ftp) {
    char clean[96];
    g_api->k_strncpy(clean, raw, sizeof(clean) - 1);
    clean[sizeof(clean) - 1] = '\0';
    const char *tr = g_api->k_trim(clean);
    if (g_api->k_strncmp(tr, "ftp://", 6) == 0) {
        g_api->k_strncpy(out, tr, (uint32_t)cap);
        *out_is_ftp = true;
    } else if (g_api->k_strncmp(tr, "http://", 7) == 0 || g_api->k_strncmp(tr, "https://", 8) == 0) {
        g_api->k_strncpy(out, tr, (uint32_t)cap);
        *out_is_ftp = false;
    } else {
        /* Never auto-prepend https:// for IP/host in ExePorter; default to ftp:// */
        g_api->k_strcpy(out, "ftp://");
        int rem = cap - 7;
        if (rem > 0) g_api->k_strncpy(out + 6, tr, (uint32_t)rem);
        *out_is_ftp = true;
    }
}

static void save_downloaded_exe(const char *fname, const uint8_t *buf, uint32_t sz) {
    const char *bn = fname;
    for (const char *p = fname; *p; p++) if (*p == '/' && p[1]) bn = p + 1;
    char short_fn[24];
    g_api->k_strncpy(short_fn, bn[0] ? bn : "REMOTE.EXE", sizeof(short_fn) - 1);
    short_fn[sizeof(short_fn) - 1] = '\0';

    char save_path[48];
    bool saved = false;
    if (g_api->fat32_is_mounted && g_api->fat32_is_mounted()) {
        if (g_api->fat32_mkdir) g_api->fat32_mkdir("/EXE");
        g_api->k_strcpy(save_path, "/EXE/");
        g_api->k_strcat(save_path, short_fn);
        saved = g_api->fat32_write_file(save_path, buf, sz);
    }
    if (!saved && g_api->ramfs_write) {
        g_api->k_strcpy(save_path, short_fn);
        saved = g_api->ramfs_write(save_path, buf, sz, false);
    }
    refresh_files();
    for (int i = 0; i < g_file_count; i++) {
        if (g_api->k_strcasecmp(g_files[i].name, short_fn) == 0) {
            g_sel = i;
            break;
        }
    }
    char nb[12];
    g_api->k_utoa(sz, nb, 10);
    g_api->k_strcpy(g_status, saved ? "Baixado e salvo: " : "Baixado (RAM tmp): ");
    g_api->k_strcat(g_status, save_path);
    g_api->k_strcat(g_status, " ("); g_api->k_strcat(g_status, nb); g_api->k_strcat(g_status, " B)");
}

static void fetch_from_lan_url(const char *raw_url) {
    if (!g_api->net_link_up || !g_api->net_link_up()) {
        g_api->k_strcpy(g_status, "Sem link de rede! Conecte RJ-45, Wi-Fi ou USB.");
        return;
    }
    if (!g_api->net_get_config || g_api->net_get_config()->ip == 0) {
        if (g_api->net_dhcp_discover) g_api->net_dhcp_discover(false);
    }
    if (g_api->net_get_config()->ip == 0) {
        g_api->k_strcpy(g_status, "Sem IP DHCP! Rode 'dhcp' ou conecte Wi-Fi/USB.");
        return;
    }

    char full[128];
    bool is_ftp = true;
    normalize_lan_url(raw_url, full, sizeof(full), &is_ftp);

    uint8_t *buf = (uint8_t *)g_api->kmalloc(BUF_CAP);
    if (!buf) { g_api->k_strcpy(g_status, "Memoria heap insuficiente."); return; }

    uint32_t rx = 0;
    if (is_ftp) {
        bool is_dir = false;
        g_api->k_strcpy(g_status, "Conectando FTP LAN (PASV)...");
        if (!g_api->net_ftp_fetch || !g_api->net_ftp_fetch(full, buf, BUF_CAP - 1U, &rx, &is_dir, false, false)) {
            g_api->kfree(buf);
            const char *err = g_api->net_get_last_tcp_err ? g_api->net_get_last_tcp_err() : "Falha FTP";
            g_api->k_strncpy(g_status, err, sizeof(g_status) - 1);
            return;
        }
        buf[rx < BUF_CAP ? rx : BUF_CAP - 1U] = '\0';
        if (is_dir) {
            g_file_count = 0;
            g_sel = -1;
            char base[112];
            g_api->k_strncpy(base, full, sizeof(base) - 2);
            if (base[g_api->k_strlen(base) - 1] != '/') g_api->k_strcat(base, "/");
            const char *ls = (const char *)buf;
            while (*ls && g_file_count < MAX_FILES) {
                char ln[160];
                int li = 0;
                while (*ls && *ls != '\n' && li < 158) {
                    if (*ls != '\r') ln[li++] = *ls;
                    ls++;
                }
                if (*ls == '\n') ls++;
                ln[li] = '\0';
                if (!ln[0]) continue;
                bool entry_dir = (ln[0] == 'd' || ln[0] == 'D' || g_api->k_strstr(ln, "<DIR>") != NULL);
                const char *fn = ln;
                if (ln[0] == '-' || ln[0] == 'd' || ln[0] == 'l') {
                    int sp = 0; const char *p = ln;
                    while (*p && sp < 8) {
                        while (*p && *p != ' ') p++;
                        while (*p == ' ') p++;
                        sp++;
                    }
                    if (*p) fn = p;
                }
                if (g_api->k_strcmp(fn, ".") == 0 || g_api->k_strcmp(fn, "..") == 0) continue;
                char item_url[128];
                g_api->k_strcpy(item_url, base);
                int rem = (int)sizeof(item_url) - (int)g_api->k_strlen(item_url) - 3;
                if (rem > 0) g_api->k_strncpy(item_url + g_api->k_strlen(item_url), fn, (uint32_t)rem);
                if (entry_dir && g_api->k_strlen(item_url) + 1 < sizeof(item_url)) g_api->k_strcat(item_url, "/");
                add_file_entry(item_url, fn, 0, false, true, entry_dir);
            }
            if (g_file_count > 0) g_sel = 0;
            g_api->k_strcpy(g_status, g_file_count > 0 ? "Pasta FTP listada! Clique no arquivo para baixar." : "Pasta FTP vazia.");
        } else {
            save_downloaded_exe(full, buf, rx);
        }
    } else {
        int st = 0;
        g_api->k_strcpy(g_status, "Baixando via HTTP...");
        if (!g_api->net_http_download(full, buf, BUF_CAP - 1U, &rx, &st, true, false) || rx == 0) {
            g_api->kfree(buf);
            const char *err = g_api->net_get_last_tcp_err ? g_api->net_get_last_tcp_err() : "Falha HTTP";
            g_api->k_strncpy(g_status, err, sizeof(g_status) - 1);
            return;
        }
        save_downloaded_exe(full, buf, rx);
    }
    g_api->kfree(buf);
}

/* Creates a tiny valid MZ+PE32 demo .EXE file in /EXE/DEMO.EXE (or RAMFS) */
static void create_demo_exe(void) {
    uint8_t *buf = (uint8_t *)g_api->kzalloc(1024);
    if (!buf) { g_api->k_strcpy(g_status, "Sem memoria para criar DEMO.EXE"); return; }

    /* DOS Header (MZ) */
    buf[0] = 'M'; buf[1] = 'Z';
    wr32(buf + 0x3C, 0x80); /* e_lfanew = 0x80 */
    const char *dos_msg = "Ola do DEMO.EXE! (Stub DOS 16-bit -> Aether-x86)$";
    g_api->k_strcpy((char *)(buf + 0x40), dos_msg);

    /* PE Signature */
    uint8_t *pe = buf + 0x80;
    pe[0] = 'P'; pe[1] = 'E'; pe[2] = 0; pe[3] = 0;
    wr16(pe + 4, 0x014C);  /* IMAGE_FILE_MACHINE_I386 */
    wr16(pe + 6, 2);       /* NumberOfSections = 2 */
    wr32(pe + 8, 0x6955A000U);
    wr16(pe + 20, 0x00E0); /* SizeOfOptionalHeader = 224 (PE32) */
    wr16(pe + 22, 0x0102); /* EXEC | 32BIT */

    uint8_t *opt = pe + 24;
    wr16(opt + 0, 0x010B);      /* PE32 Magic */
    wr32(opt + 16, 0x1000);     /* AddressOfEntryPoint */
    wr32(opt + 28, 0x00400000); /* ImageBase */
    wr16(opt + 68, 3);          /* Subsystem = CUI Console (3) */

    uint8_t *s0 = opt + 224;
    g_api->k_strcpy((char *)s0, ".text");
    wr32(s0 + 8, 0x100); wr32(s0 + 12, 0x1000); wr32(s0 + 16, 0x200); wr32(s0 + 20, 0x200); wr32(s0 + 36, 0x60000020U);

    uint8_t *s1 = s0 + 40;
    g_api->k_strcpy((char *)s1, ".idata");
    wr32(s1 + 8, 0x80);  wr32(s1 + 12, 0x2000); wr32(s1 + 16, 0x100); wr32(s1 + 20, 0x240); wr32(s1 + 36, 0x40000040U);

    uint8_t *imp = buf + 0x240;
    static const char dll_txt[] = "KERNEL32.dll\0USER32.dll\0GDI32.dll\0WS2_32.dll\0WINMM.dll\0";
    memcpy(imp, dll_txt, sizeof(dll_txt));

    bool saved = false;
    if (g_api->fat32_is_mounted && g_api->fat32_is_mounted()) {
        if (g_api->fat32_mkdir) g_api->fat32_mkdir("/EXE");
        if (g_api->fat32_write_file("/EXE/DEMO.EXE", buf, 1024)) {
            g_api->k_strcpy(g_status, "Criado /EXE/DEMO.EXE (PE32 x86 real com 5 DLLs)!");
            saved = true;
        }
    }
    if (!saved && g_api->ramfs_write && g_api->ramfs_write("DEMO.EXE", buf, 1024, false)) {
        g_api->k_strcpy(g_status, "Criado DEMO.EXE em RAMFS (FAT32 nao gravavel).");
        saved = true;
    }
    g_api->kfree(buf);
    refresh_files();
}

static bool has_dll_ci(const char *dll) {
    for (int i = 0; i < g_pe.dll_count; i++) {
        if (g_api->k_strcasecmp(g_pe.dlls[i], dll) == 0) return true;
    }
    return false;
}

static void add_dll(const char *dll) {
    if (!dll || !dll[0] || g_pe.dll_count >= MAX_DLLS || has_dll_ci(dll)) return;
    g_api->k_strncpy(g_pe.dlls[g_pe.dll_count], dll, 19);
    g_pe.dlls[g_pe.dll_count][19] = '\0';
    g_pe.dll_count++;
    if (g_api->k_strcasecmp(dll, "MSCOREE.DLL") == 0) g_pe.has_dotnet = true;
    if (g_api->k_strcasecmp(dll, "D3D9.DLL") == 0 || g_api->k_strcasecmp(dll, "D3D11.DLL") == 0 ||
        g_api->k_strcasecmp(dll, "D3D8.DLL") == 0 || g_api->k_strcasecmp(dll, "DDRAW.DLL") == 0) g_pe.has_dx = true;
    if (g_api->k_strcasecmp(dll, "OPENGL32.DLL") == 0) g_pe.has_gl = true;
    if (g_api->k_strcasecmp(dll, "USER32.DLL") == 0 || g_api->k_strcasecmp(dll, "GDI32.DLL") == 0) g_pe.has_gui = true;
    if (g_api->k_strcasecmp(dll, "WS2_32.DLL") == 0 || g_api->k_strcasecmp(dll, "WSOCK32.DLL") == 0) g_pe.has_net = true;
    if (g_api->k_strcasecmp(dll, "WINMM.DLL") == 0 || g_api->k_strcasecmp(dll, "DSOUND.DLL") == 0) g_pe.has_audio = true;
}

static void add_api_sym(const char *sym) {
    if (!sym || !sym[0] || g_pe.api_count >= MAX_APIS) return;
    for (int i = 0; i < g_pe.api_count; i++) {
        if (g_api->k_strcmp(g_pe.apis[i], sym) == 0) return;
    }
    g_api->k_strncpy(g_pe.apis[g_pe.api_count], sym, 23);
    g_pe.apis[g_pe.api_count][23] = '\0';
    g_pe.api_count++;
}

static uint32_t rva_to_off(uint32_t rva) {
    for (int i = 0; i < g_pe.sec_count; i++) {
        uint32_t va = g_pe.secs[i].vaddr;
        uint32_t span = g_pe.secs[i].vsize > g_pe.secs[i].raw_size ? g_pe.secs[i].vsize : g_pe.secs[i].raw_size;
        if (rva >= va && rva < va + span) {
            return g_pe.secs[i].raw_off + (rva - va);
        }
    }
    return rva;
}

static void parse_import_directory(const uint8_t *buf, uint32_t len, uint32_t imp_rva) {
    if (!imp_rva) return;
    uint32_t off = rva_to_off(imp_rva);
    for (int d = 0; d < 24 && off + 20 <= len; d++, off += 20) {
        uint32_t orig_thunk = rd32(buf + off + 0);
        uint32_t name_rva   = rd32(buf + off + 12);
        uint32_t first_thunk = rd32(buf + off + 16);
        if (orig_thunk == 0 && name_rva == 0 && first_thunk == 0) break;
        if (name_rva) {
            uint32_t noff = rva_to_off(name_rva);
            if (noff < len) {
                char dn[24]; int k = 0;
                while (noff + (uint32_t)k < len && buf[noff + (uint32_t)k] && k < 19) {
                    char c = (char)buf[noff + (uint32_t)k];
                    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
                    dn[k++] = c;
                }
                dn[k] = '\0';
                add_dll(dn);
            }
        }
        uint32_t trva = orig_thunk ? orig_thunk : first_thunk;
        if (trva && g_pe.kind == 2) {
            uint32_t toff = rva_to_off(trva);
            for (int t = 0; t < 16 && toff + 4 <= len && g_pe.api_count < MAX_APIS; t++, toff += 4) {
                uint32_t tv = rd32(buf + toff);
                if (tv == 0) break;
                if (tv & 0x80000000U) continue; /* ordinal */
                uint32_t hoff = rva_to_off(tv);
                if (hoff + 3 < len) {
                    char an[24]; int k = 0;
                    uint32_t s = hoff + 2;
                    while (s + (uint32_t)k < len && buf[s + (uint32_t)k] && k < 23) {
                        an[k] = (char)buf[s + (uint32_t)k]; k++;
                    }
                    an[k] = '\0';
                    add_api_sym(an);
                }
            }
        }
    }
}

static void scan_known_dlls(const uint8_t *buf, uint32_t len) {
    static const char *known[] = {
        "KERNEL32.DLL", "USER32.DLL", "GDI32.DLL", "WS2_32.DLL",
        "WINMM.DLL", "MSVCRT.DLL", "ADVAPI32.DLL", "SHELL32.DLL",
        "NTDLL.DLL", "D3D9.DLL", "D3D11.DLL", "OPENGL32.DLL",
        "MSCOREE.DLL", "VCRUNTIME140.DLL", "SDL.DLL", "DSOUND.DLL",
    };
    for (int k = 0; k < 16; k++) {
        const char *nd = known[k];
        int nl = (int)g_api->k_strlen(nd);
        if ((uint32_t)nl >= len) continue;
        for (uint32_t i = 0; i + (uint32_t)nl <= len; i++) {
            bool ok = true;
            for (int j = 0; j < nl; j++) {
                uint8_t c = buf[i + (uint32_t)j];
                if (c >= 'a' && c <= 'z') c = (uint8_t)(c - 32);
                if (c != (uint8_t)nd[j]) { ok = false; break; }
            }
            if (ok) { add_dll(nd); break; }
        }
    }
}

static void analyze_file(int idx) {
    if (idx < 0 || idx >= g_file_count) return;
    exe_file_t *fe = &g_files[idx];

    /* If remote FTP entry: click downloads file or opens folder */
    if (fe->is_remote_ftp) {
        g_api->k_strncpy(g_ftp_url, fe->path, sizeof(g_ftp_url) - 1);
        g_url_len = (int)g_api->k_strlen(g_ftp_url);
        fetch_from_lan_url(fe->path);
        return;
    }

    memset(&g_pe, 0, sizeof(g_pe));
    g_api->k_strncpy(g_cur_path, fe->path, sizeof(g_cur_path) - 1);

    uint8_t *buf = (uint8_t *)g_api->kmalloc(BUF_CAP);
    if (!buf) { g_api->k_strcpy(g_status, "Sem memoria para ler executavel."); return; }

    uint32_t got = 0;
    bool ok = false;
    if (fe->is_ramfs) {
        int ridx = g_api->ramfs_find(fe->path);
        const ramfs_file_t *rf = ridx >= 0 ? g_api->ramfs_get(ridx) : NULL;
        if (rf) {
            got = rf->size > BUF_CAP ? BUF_CAP : rf->size;
            memcpy(buf, rf->data, got);
            ok = true;
        }
    } else if (g_api->fat32_read_file) {
        ok = g_api->fat32_read_file(fe->path, buf, BUF_CAP, &got);
    }

    if (!ok || got < 2) {
        g_api->kfree(buf);
        g_api->k_strcpy(g_status, "Erro ao ler arquivo do disco.");
        return;
    }

    g_pe.valid = true;
    g_pe.file_size = fe->size ? fe->size : got;

    int p = 0;
    for (uint32_t i = 0x40; i < got && i < 0xA0 && p < 60; i++) {
        uint8_t ch = buf[i];
        if (ch == '$') break;
        if (ch >= 32 && ch <= 126) g_pe.dos_preview[p++] = (char)ch;
        else if (p > 0) break;
    }
    g_pe.dos_preview[p] = '\0';

    if (got >= 4 && rd32(buf) == AEX_MAGIC) {
        g_pe.kind = 4; /* AEX1 */
        g_pe.compat_pct = 100;
        g_api->k_strcpy(g_pe.verdict, "NATIVO Aether-x86 (.AEX)");
        g_api->k_strcpy(g_pe.note, "Executa direto no kernel 32-bit em 0x10000000!");
    } else if (got >= 4 && buf[0] == 0x7F && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F') {
        g_pe.kind = 5;
        g_pe.compat_pct = 35;
        g_api->k_strcpy(g_pe.verdict, "ELF Linux (Recompilar p/ .AEX)");
        g_api->k_strcpy(g_pe.note, "Precisa recompilar com aex_abi.h (sem libc).");
    } else if (got >= 2 && buf[0] == 'M' && buf[1] == 'Z') {
        uint32_t pe_off = (got >= 0x40) ? rd32(buf + 0x3C) : 0;
        g_pe.pe_off = pe_off;
        if (pe_off >= 0x40 && pe_off + 24 <= got &&
            buf[pe_off] == 'P' && buf[pe_off + 1] == 'E' &&
            buf[pe_off + 2] == 0 && buf[pe_off + 3] == 0) {
            g_pe.machine = rd16(buf + pe_off + 4);
            g_pe.num_secs = rd16(buf + pe_off + 6);
            g_pe.ts = rd32(buf + pe_off + 8);
            uint16_t opt_sz = rd16(buf + pe_off + 20);
            uint32_t opt_off = pe_off + 24;
            if (opt_off + 72 <= got) {
                uint16_t magic = rd16(buf + opt_off);
                g_pe.kind = (magic == 0x020B) ? 3 : 2;
                g_pe.entry_rva = rd32(buf + opt_off + 16);
                g_pe.image_base = (magic == 0x020B) ? rd32(buf + opt_off + 24) : rd32(buf + opt_off + 28);
                g_pe.subsystem = rd16(buf + opt_off + 68);
                uint32_t dd_imp_off = opt_off + ((magic == 0x020B) ? 120U : 104U);
                if (dd_imp_off + 8 <= opt_off + opt_sz && dd_imp_off + 8 <= got) {
                    g_pe.imp_rva = rd32(buf + dd_imp_off);
                }
            } else {
                g_pe.kind = 2;
            }
            uint32_t sec_off = opt_off + opt_sz;
            for (int s = 0; s < g_pe.num_secs && s < MAX_SECS && sec_off + 40 <= got; s++) {
                memcpy(g_pe.secs[s].name, buf + sec_off, 8);
                g_pe.secs[s].name[8] = '\0';
                g_pe.secs[s].vsize = rd32(buf + sec_off + 8);
                g_pe.secs[s].vaddr = rd32(buf + sec_off + 12);
                g_pe.secs[s].raw_size = rd32(buf + sec_off + 16);
                g_pe.secs[s].raw_off = rd32(buf + sec_off + 20);
                g_pe.secs[s].flags = rd32(buf + sec_off + 36);
                g_pe.sec_count++;
                sec_off += 40;
            }
            parse_import_directory(buf, got, g_pe.imp_rva);
            scan_known_dlls(buf, got);

            if (g_pe.kind == 3) {
                g_pe.compat_pct = 10;
                g_api->k_strcpy(g_pe.verdict, "PE32+ x64 (Incompativel 32-bit)");
                g_api->k_strcpy(g_pe.note, "Kernel atual e x86 32-bit protegido.");
            } else if (g_pe.has_dotnet) {
                g_pe.compat_pct = 15;
                g_api->k_strcpy(g_pe.verdict, ".NET/CLR (Exige runtime Mono/.NET)");
                g_api->k_strcpy(g_pe.note, "Binario gerenciado; nao roda bare-metal.");
            } else if (g_pe.has_dx) {
                g_pe.compat_pct = 20;
                g_api->k_strcpy(g_pe.verdict, "DirectX Win32 (Exige Wine/DXVK)");
                g_api->k_strcpy(g_pe.note, "Requer traducao GPU 3D e centenas de DLLs.");
            } else if (g_pe.subsystem == 3) {
                g_pe.compat_pct = 62;
                g_api->k_strcpy(g_pe.verdict, "Console Win32 x86 (Portavel c/ C)");
                g_api->k_strcpy(g_pe.note, "Use o esqueleto .AEX gerado na aba Portar.");
            } else {
                g_pe.compat_pct = 42;
                g_api->k_strcpy(g_pe.verdict, "GUI Win32 x86 (Stub/Port manual)");
                g_api->k_strcpy(g_pe.note, "DLLs e APIs mapeadas p/ aex_api_t abaixo.");
            }
        } else {
            g_pe.kind = 1;
            g_pe.compat_pct = 55;
            g_api->k_strcpy(g_pe.verdict, "DOS 16-bit Real Mode (MZ)");
            g_api->k_strcpy(g_pe.note, "Pode testar stub/texto no sandbox seguro.");
        }
    } else {
        g_pe.kind = 0;
        g_pe.compat_pct = 5;
        g_api->k_strcpy(g_pe.verdict, "Formato desconhecido / Script");
        g_api->k_strcpy(g_pe.note, "Arquivo nao possui assinatura MZ/PE/AEX1.");
    }

    g_api->kfree(buf);
    g_api->k_strcpy(g_status, "Analisado: ");
    g_api->k_strcat(g_status, g_cur_path);
}

static void generate_aex_scaffold(void) {
    if (!g_pe.valid) { g_api->k_strcpy(g_status, "Selecione e analise um .EXE primeiro!"); return; }
    char *out = (char *)g_api->kzalloc(2048);
    if (!out) return;
    char nb[16];

    g_api->k_strcpy(out, "/* Gerado por AetherEXE Portador v3.19\n * Origem: ");
    g_api->k_strcat(out, g_cur_path);
    g_api->k_strcat(out, "\n * Veredicto: ");
    g_api->k_strcat(out, g_pe.verdict);
    g_api->k_strcat(out, "\n * DLLs: ");
    if (g_pe.dll_count == 0) g_api->k_strcat(out, "nenhuma");
    for (int i = 0; i < g_pe.dll_count; i++) {
        if (i) g_api->k_strcat(out, ", ");
        g_api->k_strcat(out, g_pe.dlls[i]);
    }
    if (g_pe.api_count > 0) {
        g_api->k_strcat(out, "\n * APIs Win32: ");
        for (int i = 0; i < g_pe.api_count; i++) {
            if (i) g_api->k_strcat(out, ", ");
            g_api->k_strcat(out, g_pe.apis[i]);
        }
    }
    g_api->k_strcat(out, "\n * Maquina: 0x");
    g_api->k_utoa(g_pe.machine, nb, 16); g_api->k_strcat(out, nb);
    g_api->k_strcat(out, " | Subsys: ");
    g_api->k_utoa(g_pe.subsystem, nb, 10); g_api->k_strcat(out, nb);
    g_api->k_strcat(out, "\n */\n#include \"aex_abi.h\"\n\n");
    g_api->k_strcat(out, "int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {\n");
    g_api->k_strcat(out, "    (void)ptr;\n");
    g_api->k_strcat(out, "    if (op == AEX_OP_DRAW) {\n");
    g_api->k_strcat(out, "        api->gfx_fill_rect(a, b, c, d, 0x0F172A);\n");
    g_api->k_strcat(out, "        api->gfx_draw_text_bold(a+16, b+20, \"Port stub: ");
    g_api->k_strcat(out, g_cur_path);
    g_api->k_strcat(out, "\", 0x38BDF8);\n");
    g_api->k_strcat(out, "        api->gfx_draw_text(a+16, b+44, \"Use api->gfx_*, api->net_*, api->hda_*\", 0xE2E8F0);\n");
    g_api->k_strcat(out, "        return 1;\n    }\n    return 0;\n}\n");

    const char *save_path = "/EXE/PORTADO.C";
    bool ok = false;
    if (g_api->fat32_is_mounted && g_api->fat32_is_mounted()) {
        if (g_api->fat32_mkdir) g_api->fat32_mkdir("/EXE");
        ok = g_api->fat32_write_file(save_path, out, (uint32_t)g_api->k_strlen(out));
    }
    if (!ok && g_api->ramfs_write) {
        save_path = "PORTADO.C";
        ok = g_api->ramfs_write(save_path, out, (uint32_t)g_api->k_strlen(out), false);
    }
    g_api->k_strcpy(g_last_out_path, save_path);
    g_api->k_strcpy(g_status, ok ? "Scaffold C salvo em " : "Erro ao salvar scaffold.");
    if (ok) g_api->k_strcat(g_status, save_path);
    g_api->kfree(out);
}

static void run_safe_sandbox(void) {
    if (!g_pe.valid) { g_api->k_strcpy(g_sandbox_out, "Analise um arquivo primeiro."); return; }
    if (g_pe.kind == 4) {
        g_api->k_strcpy(g_sandbox_out, "AEX1 nativo! Abra pelo Desktop ou FAT32 /APPS.");
    } else if (g_pe.dos_preview[0]) {
        g_api->k_strcpy(g_sandbox_out, "[Sandbox DOS Stub] ");
        g_api->k_strcat(g_sandbox_out, g_pe.dos_preview);
    } else if (g_pe.kind == 3) {
        g_api->k_strcpy(g_sandbox_out, "Bloqueado: PE32+ x64 nao pode rodar em CPU 32-bit protegida.");
    } else {
        g_api->k_strcpy(g_sandbox_out, "Bloqueado por seguranca: Win32 exige DLLs (kernel32/user32/ntdll).");
    }
    g_api->k_strcpy(g_status, "Simulacao segura concluida (sem triple-fault).");
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 4, bg);
    g_api->gfx_draw_text_bold(x + 8, y + (h - 14) / 2, lbl, fg);
}

static void draw_tab_files(int cx, int cy, int cw, int ch) {
    /* Row 1: Action buttons */
    draw_btn(cx + 12, cy + 36, 108, 24, "Locais", C_CARD_HI, C_WHITE);
    draw_btn(cx + 128, cy + 36, 134, 24, "Criar DEMO.EXE", RGB(22, 163, 74), C_WHITE);
    draw_btn(cx + 270, cy + 36, 134, 24, "Analisar Selecao", RGB(37, 99, 235), C_WHITE);
    g_api->gfx_draw_text(cx + 414, cy + 40, "Coloque .EXE em /EXE", C_MUTED);

    /* Row 2: Direct LAN IP / FTP Server Bar (never auto-HTTPS!) */
    int fy = cy + 66;
    g_api->gfx_draw_text_bold(cx + 12, fy + 4, "FTP/IP LAN:", C_ACCENT);
    g_api->gfx_fill_rect(cx + 104, fy, cw - 246, 22, g_url_edit ? RGB(20, 30, 48) : C_CARD);
    g_api->gfx_rect(cx + 104, fy, cw - 246, 22, g_url_edit ? C_ACCENT : C_BORDER);
    g_api->gfx_draw_text(cx + 110, fy + 4, g_ftp_url, C_WHITE);
    if (g_url_edit) {
        int curx = cx + 110 + g_url_len * 8;
        if (curx < cx + cw - 146) g_api->gfx_fill_rect(curx, fy + 3, 2, 16, C_YELLOW);
    }
    draw_btn(cx + cw - 134, fy, 122, 22, "Baixar FTP/IP", RGB(124, 58, 237), C_WHITE);

    int y = cy + 94;
    int max_rows = (ch - 126) / 24;
    if (max_rows > 12) max_rows = 12;
    for (int i = 0; i < g_file_count && i < max_rows; i++) {
        int ry = y + i * 24;
        bool sel = (i == g_sel);
        g_api->gfx_fill_rect(cx + 12, ry, cw - 24, 22, sel ? RGB(30, 64, 175) : C_CARD);
        g_api->gfx_rect(cx + 12, ry, cw - 24, 22, sel ? C_ACCENT : C_BORDER);
        g_api->gfx_draw_text_bold(cx + 20, ry + 3,
                                  g_files[i].is_remote_ftp ? g_files[i].name : g_files[i].path,
                                  g_files[i].is_dir ? C_YELLOW : C_WHITE);
        if (g_files[i].is_remote_ftp) {
            g_api->gfx_draw_text(cx + cw - 178, ry + 3,
                                 g_files[i].is_dir ? "FTP DIR" : "FTP BAIXAR", C_ACCENT);
        } else {
            char sb[24], nb[16];
            g_api->k_utoa(g_files[i].size, nb, 10);
            g_api->k_strcpy(sb, nb); g_api->k_strcat(sb, " B");
            g_api->gfx_draw_text(cx + cw - 118, ry + 3, sb, C_MUTED);
            g_api->gfx_draw_text(cx + cw - 208, ry + 3, g_files[i].is_ramfs ? "RAMFS" : "FAT32", C_YELLOW);
        }
    }
    if (g_file_count == 0) {
        g_api->gfx_fill_rect(cx + 12, y + 10, cw - 24, 68, C_CARD);
        g_api->gfx_draw_text_bold(cx + 24, y + 22, "Nenhum arquivo .EXE/.COM/.DLL local encontrado.", C_YELLOW);
        g_api->gfx_draw_text(cx + 24, y + 44, "Digite IP:porta (ex: 192.168.43.1:2121) e clique 'Baixar FTP/IP'.", C_MUTED);
    }
}

static void draw_tab_analyze(int cx, int cy, int cw, int ch) {
    (void)ch;
    int px = cx + 12, py = cy + 38, pw = cw - 24;
    if (!g_pe.valid) {
        g_api->gfx_fill_rect(px, py, pw, 68, C_CARD);
        g_api->gfx_draw_text_bold(px + 14, py + 16, "Nenhum executavel analisado ainda.", C_YELLOW);
        g_api->gfx_draw_text(px + 14, py + 40, "Va em 'Arquivos', baixe ou escolha um .EXE e clique 'Analisar Selecao'.", C_MUTED);
        return;
    }

    char line[80], nb[16];
    g_api->gfx_fill_rect(px, py, pw, 92, C_CARD);
    g_api->gfx_rect(px, py, pw, 92, C_BORDER);
    g_api->gfx_draw_text_bold(px + 12, py + 8, g_cur_path, C_ACCENT);
    g_api->k_strcpy(line, "Veredicto: "); g_api->k_strcat(line, g_pe.verdict);
    g_api->gfx_draw_text_bold(px + 12, py + 28, line, g_pe.compat_pct >= 50 ? C_GREEN : C_ORANGE);

    const char *mstr = (g_pe.machine == 0x014C) ? "i386 (32b)" :
                       (g_pe.machine == 0x8664) ? "AMD64 (64b)" :
                       (g_pe.machine == 0x01C0 || g_pe.machine == 0xAA64) ? "ARM" : "DOS/Outro";
    g_api->k_strcpy(line, "Arq: "); g_api->k_strcat(line, mstr);
    g_api->k_strcat(line, " | Subsys: ");
    g_api->k_strcat(line, g_pe.subsystem == 2 ? "GUI Win32" : (g_pe.subsystem == 3 ? "CUI Console" : "Outro"));
    g_api->k_strcat(line, " | Entry: 0x");
    g_api->k_utoa(g_pe.entry_rva, nb, 16); g_api->k_strcat(line, nb);
    g_api->gfx_draw_text(px + 12, py + 50, line, C_WHITE);
    g_api->gfx_draw_text(px + 12, py + 70, g_pe.note, C_MUTED);

    /* Sections table */
    g_api->gfx_fill_rect(px, py + 102, pw / 2 - 6, 178, C_CARD);
    g_api->gfx_rect(px, py + 102, pw / 2 - 6, 178, C_BORDER);
    g_api->gfx_draw_text_bold(px + 10, py + 108, "Secoes PE (.text/.data)", C_YELLOW);
    for (int i = 0; i < g_pe.sec_count && i < 8; i++) {
        char sr[40];
        g_api->k_strcpy(sr, g_pe.secs[i].name);
        g_api->k_strcat(sr, " RVA=0x");
        g_api->k_utoa(g_pe.secs[i].vaddr, nb, 16); g_api->k_strcat(sr, nb);
        g_api->gfx_draw_text(px + 10, py + 130 + i * 18, sr, C_WHITE);
    }

    /* Imported DLLs + APIs */
    int dx = px + pw / 2 + 6;
    g_api->gfx_fill_rect(dx, py + 102, pw / 2 - 6, 178, C_CARD);
    g_api->gfx_rect(dx, py + 102, pw / 2 - 6, 178, C_BORDER);
    g_api->gfx_draw_text_bold(dx + 10, py + 108, "DLLs & APIs Importadas", C_YELLOW);
    for (int i = 0; i < g_pe.dll_count && i < 5; i++) {
        uint32_t dc = (g_api->k_strcasecmp(g_pe.dlls[i], "D3D9.DLL") == 0 ||
                       g_api->k_strcasecmp(g_pe.dlls[i], "D3D11.DLL") == 0 ||
                       g_api->k_strcasecmp(g_pe.dlls[i], "MSCOREE.DLL") == 0) ? C_RED : C_GREEN;
        g_api->gfx_draw_text(dx + 10, py + 130 + i * 18, g_pe.dlls[i], dc);
    }
    for (int i = 0; i < g_pe.api_count && i < 3; i++) {
        g_api->gfx_draw_text(dx + 10, py + 224 + i * 16, g_pe.apis[i], C_ACCENT);
    }
    if (g_pe.dll_count == 0) g_api->gfx_draw_text(dx + 10, py + 134, "Nenhuma DLL padrao vista.", C_MUTED);

    /* Compat meter */
    g_api->gfx_fill_rect(px, py + 292, pw, 22, RGB(20, 26, 36));
    g_api->gfx_fill_rect(px, py + 292, (pw * g_pe.compat_pct) / 100, 22,
                         g_pe.compat_pct >= 55 ? C_GREEN : (g_pe.compat_pct >= 30 ? C_ORANGE : C_RED));
    g_api->gfx_rect(px, py + 292, pw, 22, C_BORDER);
    g_api->k_strcpy(line, "Compatibilidade estimada: ");
    g_api->k_itoa(g_pe.compat_pct, nb); g_api->k_strcat(line, nb); g_api->k_strcat(line, "%");
    g_api->gfx_draw_text_bold(px + 12, py + 295, line, C_WHITE);
}

static void draw_tab_port(int cx, int cy, int cw, int ch) {
    (void)ch;
    int px = cx + 12, py = cy + 38, pw = cw - 24;
    g_api->gfx_fill_rect(px, py, pw, 88, C_CARD);
    g_api->gfx_rect(px, py, pw, 88, C_BORDER);
    g_api->gfx_draw_text_bold(px + 12, py + 10, "Portabilidade Honesta (.EXE -> .AEX)", C_ACCENT);
    g_api->gfx_draw_text(px + 12, py + 32, "Nenhum OS bare-metal roda QUALQUER .EXE Win64/DirectX/.NET sem Wine.", C_WHITE);
    g_api->gfx_draw_text(px + 12, py + 50, "Aqui voce baixa via FTP LAN, inspeciona PE32 e gera /EXE/PORTADO.C!", C_MUTED);
    g_api->gfx_draw_text(px + 12, py + 68, "Compile o /EXE/PORTADO.C no Aether-x86 Studio para virar app nativo.", C_YELLOW);

    draw_btn(px, py + 100, 210, 28, "Gerar /EXE/PORTADO.C", RGB(22, 163, 74), C_WHITE);
    draw_btn(px + 224, py + 100, 210, 28, "Executar Sandbox Seguro", RGB(37, 99, 235), C_WHITE);

    g_api->gfx_fill_rect(px, py + 140, pw, 72, RGB(10, 14, 22));
    g_api->gfx_rect(px, py + 140, pw, 72, C_BORDER);
    g_api->gfx_draw_text_bold(px + 10, py + 148, "Saida do Sandbox:", C_YELLOW);
    g_api->gfx_draw_text(px + 10, py + 170, g_sandbox_out[0] ? g_sandbox_out : "(Clique 'Executar Sandbox Seguro')", C_GREEN);

    g_api->gfx_fill_rect(px, py + 224, pw, 96, C_CARD);
    g_api->gfx_rect(px, py + 224, pw, 96, C_BORDER);
    g_api->gfx_draw_text_bold(px + 10, py + 232, "Mapeamento Win32 -> Aether aex_api_t:", C_WHITE);
    g_api->gfx_draw_text(px + 10, py + 254, "kernel32.dll -> kmalloc / fat32_* / timer_get_ms", C_MUTED);
    g_api->gfx_draw_text(px + 10, py + 272, "user32/gdi32 -> gfx_* / gui_open_app / mouse / kbd", C_MUTED);
    g_api->gfx_draw_text(px + 10, py + 290, "ws2_32/winmm -> net_tcp/udp / net_ftp / hda_play_sfx", C_MUTED);
}

static void draw_tab_matrix(int cx, int cy, int cw, int ch) {
    (void)ch;
    static const struct { const char *dll; const char *st; const char *note; uint32_t col; } rows[] = {
        { "AEX1 (.AEX)",  "NATIVO",  "Executa direto em 0x10000000 (32-bit)",  C_GREEN },
        { "kernel32.dll", "PARCIAL", "RAM, FAT32 e timers mapeaveis",          C_YELLOW },
        { "user32.dll",   "PARCIAL", "Janelas/mouse/teclado via gui_*",        C_YELLOW },
        { "gdi32.dll",    "PARCIAL", "Desenho 2D via gfx_fill_rect/text",      C_YELLOW },
        { "ws2_32.dll",   "PARCIAL", "Sockets TCP/UDP/FTP via net_*",          C_YELLOW },
        { "winmm.dll",    "PARCIAL", "Audio SFX/HDA basico",                   C_YELLOW },
        { "DOS MZ 16b",   "STUB",    "Leitura cabecalho + preview seguro",     C_ORANGE },
        { "d3d9 / d3d11", "NAO",     "Requer GPU 3D + DXVK/Wine completo",     C_RED },
        { ".NET / CLR",   "NAO",     "Requer runtime Mono/.NET",               C_RED },
        { "PE32+ (x64)",  "NAO",     "CPU/kernel atual e x86 32-bit",          C_RED },
    };
    int px = cx + 12, py = cy + 38, pw = cw - 24;
    for (int i = 0; i < 10; i++) {
        int ry = py + i * 31;
        g_api->gfx_fill_rect(px, ry, pw, 27, C_CARD);
        g_api->gfx_rect(px, ry, pw, 27, C_BORDER);
        g_api->gfx_draw_text_bold(px + 10, ry + 6, rows[i].dll, C_WHITE);
        g_api->gfx_draw_text_bold(px + 146, ry + 6, rows[i].st, rows[i].col);
        g_api->gfx_draw_text(px + 230, ry + 6, rows[i].note, C_MUTED);
    }
}

static void ep_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    g_api->gfx_fill_rect(cx, cy, cw, 30, C_BAR);

    static const char *tabs[4] = { "Arquivos", "Analisar PE", "Portar .AEX", "API Win32" };
    for (int i = 0; i < 4; i++) {
        int tx = cx + 10 + i * 116;
        g_api->gfx_fill_rounded_rect(tx, cy + 4, 110, 22, 4, g_tab == i ? RGB(37, 99, 235) : C_CARD);
        g_api->gfx_draw_text_bold(tx + 12, cy + 8, tabs[i], g_tab == i ? C_WHITE : C_MUTED);
    }

    if (g_tab == 0) draw_tab_files(cx, cy, cw, ch);
    else if (g_tab == 1) draw_tab_analyze(cx, cy, cw, ch);
    else if (g_tab == 2) draw_tab_port(cx, cy, cw, ch);
    else draw_tab_matrix(cx, cy, cw, ch);

    g_api->gfx_fill_rect(cx, cy + ch - 24, cw, 24, C_BAR);
    g_api->gfx_fill_rect(cx, cy + ch - 24, cw, 1, C_BORDER);
    g_api->gfx_draw_text(cx + 10, cy + ch - 20, g_status, C_WHITE);
}

static bool ep_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    if (!ms->left_pressed) return false;
    for (int i = 0; i < 4; i++) {
        if (hit_rect(ms, cx + 10 + i * 116, cy + 4, 110, 22)) {
            g_url_edit = false;
            g_tab = i;
            return true;
        }
    }
    if (g_tab == 0) {
        int fy = cy + 66;
        if (hit_rect(ms, cx + 104, fy, cw - 246, 22)) {
            g_url_edit = true;
            g_url_len = (int)g_api->k_strlen(g_ftp_url);
            return true;
        }
        g_url_edit = false;
        if (hit_rect(ms, cx + cw - 134, fy, 122, 22)) {
            fetch_from_lan_url(g_ftp_url);
            return true;
        }
        if (hit_rect(ms, cx + 12, cy + 36, 108, 24)) { refresh_files(); return true; }
        if (hit_rect(ms, cx + 128, cy + 36, 134, 24)) { create_demo_exe(); return true; }
        if (hit_rect(ms, cx + 270, cy + 36, 134, 24)) {
            if (g_sel >= 0) {
                analyze_file(g_sel);
                if (!g_files[g_sel].is_remote_ftp) g_tab = 1;
            }
            return true;
        }
        int y = cy + 94;
        int max_rows = (ch - 126) / 24;
        if (max_rows > 12) max_rows = 12;
        for (int i = 0; i < g_file_count && i < max_rows; i++) {
            if (hit_rect(ms, cx + 12, y + i * 24, cw - 24, 22)) {
                g_sel = i;
                analyze_file(i);
                return true;
            }
        }
    } else if (g_tab == 2) {
        int px = cx + 12, py = cy + 38;
        if (hit_rect(ms, px, py + 100, 210, 28)) { generate_aex_scaffold(); return true; }
        if (hit_rect(ms, px + 224, py + 100, 210, 28)) { run_safe_sandbox(); return true; }
    }
    return false;
}

static bool ep_key(uint8_t k) {
    if (g_url_edit && g_tab == 0) {
        if (k == '\n') {
            g_url_edit = false;
            fetch_from_lan_url(g_ftp_url);
            return true;
        }
        if (k == 27) { g_url_edit = false; return true; }
        if (k == '\b') { if (g_url_len > 0) g_ftp_url[--g_url_len] = '\0'; return true; }
        if (k >= 32 && k <= 126 && g_url_len < (int)sizeof(g_ftp_url) - 2) {
            g_ftp_url[g_url_len++] = (char)k;
            g_ftp_url[g_url_len] = '\0';
            return true;
        }
        return true;
    }
    if (k >= '1' && k <= '4') { g_tab = (int)(k - '1'); return true; }
    if (g_tab == 0 && g_file_count > 0) {
        if (k == KEY_UP && g_sel > 0) { g_sel--; return true; }
        if (k == KEY_DOWN && g_sel < g_file_count - 1) { g_sel++; return true; }
        if (k == '\n') {
            analyze_file(g_sel);
            if (g_sel >= 0 && g_sel < g_file_count && !g_files[g_sel].is_remote_ftp) g_tab = 1;
            return true;
        }
    }
    return false;
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    if (!api) return 0;
    g_api = api;
    if (!g_inited) {
        g_inited = true;
        g_url_len = (int)g_api->k_strlen(g_ftp_url);
        g_api->k_strcpy(g_status, "Pronto. Digite IP FTP (ex: 192.168.43.1:2121) ou clique 'Criar DEMO.EXE'.");
        refresh_files();
    }
    switch (op) {
        case AEX_OP_INIT: refresh_files(); return 1;
        case AEX_OP_DRAW: ep_draw(a, b, c, d); return 1;
        case AEX_OP_MOUSE: return ptr ? (ep_mouse(a, b, c, d, (const mouse_state_t *)ptr) ? 1 : 0) : 0;
        case AEX_OP_KEY: return ep_key((uint8_t)a) ? 1 : 0;
        default: return 0;
    }
}
