/*
 * Aether-x86 OS v3.14 - Real Persistent HTTPS/HTTP Auto-Updater
 * Downloads manifest + kernel + external apps bundle (apkg.bin) over TLS 1.2 or HTTP/1.1,
 * verifies binary entry signature + CRC32, writes permanently to boot drive (USB/HDD)
 * LBA 1..N (kernel) and LBA 800..N (apkg.bin) + persistent config LBA 1910 via BIOS INT 13h,
 * verifies read-back, and boots new kernel.
 * 100% Original Freestanding C + Assembly. Zero external libraries.
 */
#include "updater.h"
#include "net.h"
#include "tls.h"
#include "ramfs.h"
#include "vga.h"
#include "gfx.h"
#include "hda.h"
#include "mouse.h"
#include "usb_net.h"
#include "timer.h"
#include "power.h"
#include "cpu.h"
#include "keyboard.h"
#include "fat32.h"
#include "disk.h"
#include "string.h"
#include "io.h"

static bool is_uefi_boot(void) {
    uintptr_t drv_addr = 0x04F8U;
    __asm__ volatile("" : "+r"(drv_addr));
    return (*(volatile uint8_t *)drv_addr == 0xFEU);
}

#define OTA_STAGING_ADDR      0x00C00000U
#define OTA_APKG_STAGING_ADDR 0x00180000U
#define OTA_TRAMP_ADDR        0x00009000U
#define OTA_CFG_SECTOR_P      0x00008800U
#define OTA_STATUS_P          0x000004F9U
#define OTA_MAX_KERNEL        786432U
#define OTA_MAX_APKG          524288U

extern uint8_t ota_trampoline_start;
extern uint8_t ota_trampoline_end;

/* Persistent LBA 1910 sector layout (exactly 512 bytes) */
typedef struct {
    char     magic[4];      /* "AOTA" */
    uint8_t  auto_enabled;  /* 1 or 0 */
    uint8_t  reserved[3];
    uint32_t last_code;
    uint32_t last_crc32;
    char     url[160];
    uint32_t last_apkg_crc32;
    char     pad[332];
} __attribute__((packed)) ota_disk_cfg_t;

#define DEFAULT_OTA_URL "http://10.0.2.2:3000/ota/manifest.txt"

static char       g_ota_url[160] = DEFAULT_OTA_URL;

static bool is_valid_ota_url(const char *url) {
    if (!url) return false;
    if (k_strncmp(url, "https://", 8) != 0 && k_strncmp(url, "http://", 7) != 0) return false;
    uint32_t len = (uint32_t)k_strlen(url);
    if (len < 11 || len >= 158) return false;
    for (uint32_t i = 0; i < len; i++) {
        uint8_t c = (uint8_t)url[i];
        if (c < 33 || c > 126) return false;
    }
    return true;
}

static bool       g_auto_enabled = true;
static ota_info_t g_last;
static uint8_t    g_manifest_buf[8192];
static uint8_t    g_disk_status = 0;
static uint32_t   g_installed_code = AETHER_VERSION_CODE;
static uint32_t   g_installed_crc32 = 0;
static uint32_t   g_installed_apkg_crc32 = 0;

static void ota_ui_progress(const char *step, const char *detail, int pct, bool is_err) {
    if (!gfx_is_active()) return;
    int sw = gfx_width();
    int sh = gfx_height();
    int w = 500;
    int h = 158;
    int x = (sw - w) / 2;
    int y = (sh - h) / 2;

    gfx_reset_clip();
    gfx_draw_shadow_soft(x, y, w, h);
    gfx_fill_rounded_rect(x, y, w, h, 8, RGB(242, 246, 252));
    gfx_fill_grad_v(x + 1, y + 1, w - 2, 32, RGB(34, 92, 168), RGB(20, 64, 128));
    gfx_rect(x, y, w, h, RGB(60, 110, 178));
    gfx_draw_text_bold(x + 14, y + 9, "Aether Update (OTA) - v" AETHER_VERSION_STR, RGB(255, 255, 255));

    uint32_t title_col = is_err ? RGB(180, 32, 32) : RGB(18, 42, 74);
    gfx_draw_text_bold(x + 18, y + 46, step ? step : "", title_col);
    if (detail && detail[0]) {
        char sub[60];
        k_strncpy(sub, detail, sizeof(sub));
        gfx_draw_text(x + 18, y + 70, sub, RGB(70, 82, 98));
    }

    int p = pct;
    if (p < 0) p = 0;
    if (p > 100) p = 100;
    int bx = x + 18, by = y + 104, bw = w - 36, bh = 24;
    gfx_fill_rect(bx, by, bw, bh, RGB(222, 229, 238));
    gfx_rect(bx, by, bw, bh, RGB(150, 166, 188));
    int fill_w = ((bw - 2) * p) / 100;
    if (fill_w > 0) {
        uint32_t c_top = is_err ? RGB(224, 72, 72) : (p >= 100 ? RGB(54, 188, 92) : RGB(48, 164, 240));
        uint32_t c_bot = is_err ? RGB(178, 34, 34) : (p >= 100 ? RGB(28, 138, 60) : RGB(22, 116, 198));
        gfx_fill_grad_v(bx + 1, by + 1, fill_w, bh - 2, c_top, c_bot);
    }

    char pbuf[16];
    k_utoa((uint32_t)p, pbuf, 10);
    k_strcat(pbuf, "%");
    gfx_draw_text_bold(bx + bw / 2 - 14, by + 4, pbuf, RGB(20, 32, 48));
    gfx_present_full(-20, -20, CURSOR_ARROW);
}

static void write_cfg_to_sector_buf(uint32_t code, uint32_t crc, uint32_t apkg_crc) {
    ota_disk_cfg_t *dc = (ota_disk_cfg_t *)(uintptr_t)OTA_CFG_SECTOR_P;
    memset(dc, 0, 512);
    dc->magic[0] = 'A'; dc->magic[1] = 'O'; dc->magic[2] = 'T'; dc->magic[3] = 'A';
    dc->auto_enabled = g_auto_enabled ? 1 : 0;
    dc->last_code = code;
    dc->last_crc32 = crc;
    dc->last_apkg_crc32 = apkg_crc;
    k_strncpy(dc->url, g_ota_url, sizeof(dc->url));
}

static void save_cfg(void) {
    char buf[260];
    k_strcpy(buf, "AUTO=");
    k_strcat(buf, g_auto_enabled ? "1\n" : "0\n");
    k_strcat(buf, "URL=");
    k_strcat(buf, g_ota_url);
    k_strcat(buf, "\n");
    ramfs_write("OTA.CFG", buf, (uint32_t)k_strlen(buf), false);
    write_cfg_to_sector_buf(g_installed_code, g_installed_crc32, g_installed_apkg_crc32);
}

static void load_cfg(void) {
    /* 1. First load persisted config from boot disk sector LBA 1910 (loaded by vbe_setup.s to 0x8800) */
    const ota_disk_cfg_t *dc = (const ota_disk_cfg_t *)(uintptr_t)OTA_CFG_SECTOR_P;
    if (dc->magic[0] == 'A' && dc->magic[1] == 'O' && dc->magic[2] == 'T' && dc->magic[3] == 'A') {
        g_auto_enabled = (dc->auto_enabled != 0);
        if (dc->last_code > 0) g_installed_code = dc->last_code;
        if (dc->last_crc32 != 0) g_installed_crc32 = dc->last_crc32;
        if (dc->last_apkg_crc32 != 0) g_installed_apkg_crc32 = dc->last_apkg_crc32;
        if (is_valid_ota_url(dc->url)) {
            k_strncpy(g_ota_url, dc->url, sizeof(g_ota_url));
        }
    }

    /* 2. RAMFS override if user edited it during this session */
    int idx = ramfs_find("OTA.CFG");
    if (idx < 0) {
        save_cfg();
        return;
    }
    const ramfs_file_t *f = ramfs_get(idx);
    if (!f) return;
    char line[176];
    uint32_t i = 0;
    while (i < f->size) {
        int li = 0;
        while (i < f->size && f->data[i] != '\n' && li < 174) {
            char c = (char)f->data[i++];
            if (c != '\r') line[li++] = c;
        }
        line[li] = '\0';
        if (i < f->size && f->data[i] == '\n') i++;

        if (k_strncmp(line, "AUTO=", 5) == 0) {
            g_auto_enabled = (line[5] == '1');
        } else if (k_strncmp(line, "URL=", 4) == 0 && is_valid_ota_url(line + 4)) {
            k_strncpy(g_ota_url, line + 4, sizeof(g_ota_url));
        }
    }
}

uint8_t updater_get_disk_status_code(void) {
    return g_disk_status;
}

uint32_t updater_get_installed_crc32(void) {
    return g_installed_crc32;
}

uint32_t updater_get_installed_apkg_crc32(void) {
    return g_installed_apkg_crc32;
}

const char *updater_get_disk_status_msg(void) {
    if (g_disk_status == 1) {
        return is_uefi_boot()
            ? "Gravado na particao EFI GPT (/AETHER/KERNEL.BIN)!"
            : "Gravado no disco (LBA 1 kernel + LBA 800 apps + LBA 1910 OK)!";
    }
    if (g_disk_status == 2) return "Abortado (MBR diferente) - rodou apenas em RAM.";
    if (g_disk_status == 3) return "Erro/Protecao de escrita no disco - rodou em RAM.";
    if (g_disk_status == 4) return "Kernel OK, erro ao gravar apps (LBA 800) no disco.";
    return "Boot normal (nenhuma gravacao OTA nesta sessao).";
}

void updater_init(void) {
    memset(&g_last, 0, sizeof(g_last));
    g_last.status = OTA_STATUS_IDLE;
    uintptr_t st_addr = OTA_STATUS_P;
    uint8_t st_val = 0;
    __asm__ volatile ("movb (%1), %0" : "=r"(st_val) : "r"(st_addr) : "memory");
    g_disk_status = st_val;
    if (g_disk_status == 1) {
        k_strcpy(g_last.last_msg, is_uefi_boot()
            ? "Atualizacao gravada na ESP UEFI (/AETHER/KERNEL.BIN + APKG)!"
            : "Atualizacao gravada e verificada no disco (kernel + apps)!");
    } else if (g_disk_status == 3) {
        k_strcpy(g_last.last_msg, "Atualizado em RAM (disco recusou gravacao).");
    } else if (g_disk_status == 4) {
        k_strcpy(g_last.last_msg, "Kernel gravado, mas houve erro ao gravar apkg.bin (LBA 800).");
    } else {
        k_strcpy(g_last.last_msg, "Pronto para verificar atualizacoes via rede.");
    }
    load_cfg();
}

bool updater_is_auto_enabled(void) { return g_auto_enabled; }
void updater_set_auto_enabled(bool enabled) {
    g_auto_enabled = enabled;
    save_cfg();
}

const char *updater_get_url(void) { return g_ota_url; }

void updater_set_url(const char *url) {
    if (!is_valid_ota_url(url)) return;
    k_strncpy(g_ota_url, url, sizeof(g_ota_url));
    save_cfg();
}

void updater_reset_url(void) {
    k_strncpy(g_ota_url, DEFAULT_OTA_URL, sizeof(g_ota_url));
    save_cfg();
}

const ota_info_t *updater_get_last(void) { return &g_last; }

static void resolve_url_against(const char *base, const char *rel, char *out, uint32_t cap) {
    if (!rel || !rel[0]) { out[0] = '\0'; return; }
    if (k_strncmp(rel, "http://", 7) == 0 || k_strncmp(rel, "https://", 8) == 0) {
        k_strncpy(out, rel, cap);
        return;
    }
    /* Preserve scheme (https:// or http://) and host[:port] from base URL */
    uint32_t i = 0;
    const char *u = base;
    if (k_strncmp(u, "https://", 8) == 0) {
        k_strncpy(out, "https://", cap);
        i = 8; u += 8;
    } else if (k_strncmp(u, "http://", 7) == 0) {
        k_strncpy(out, "http://", cap);
        i = 7; u += 7;
    } else {
        k_strncpy(out, "https://", cap);
        i = 8;
    }
    while (*u && *u != '/' && i + 2 < cap) out[i++] = *u++;
    out[i] = '\0';

    if (rel[0] == '/') {
        k_strncpy(out + i, rel, cap - i);
    } else {
        if (i + 1 < cap) out[i++] = '/';
        k_strncpy(out + i, rel, cap - i);
    }
}

static bool extract_location_header(const char *hdr, uint32_t len, char *out, uint32_t cap) {
    uint32_t i = 0;
    while (i + 10 < len) {
        if ((hdr[i] == 'L' || hdr[i] == 'l') && (hdr[i+1] == 'o' || hdr[i+1] == 'O') &&
            (hdr[i+2] == 'c' || hdr[i+2] == 'C') && (hdr[i+3] == 'a' || hdr[i+3] == 'A') &&
            (hdr[i+4] == 't' || hdr[i+4] == 'T') && (hdr[i+5] == 'i' || hdr[i+5] == 'I') &&
            (hdr[i+6] == 'o' || hdr[i+6] == 'O') && (hdr[i+7] == 'n' || hdr[i+7] == 'N') &&
            hdr[i+8] == ':') {
            uint32_t p = i + 9;
            while (p < len && (hdr[p] == ' ' || hdr[p] == '\t')) p++;
            uint32_t w = 0;
            while (p < len && hdr[p] != '\r' && hdr[p] != '\n' && w + 1 < cap) {
                out[w++] = hdr[p++];
            }
            out[w] = '\0';
            return w > 0;
        }
        while (i < len && hdr[i] != '\n') i++;
        if (i < len) i++;
    }
    return false;
}

static bool download_follow_redirects(const char *start_url, uint8_t *buf, uint32_t max_len,
                                      uint32_t *out_len, int *out_status, bool verbose) {
    char cur[224];
    k_strncpy(cur, start_url, sizeof(cur));

    for (int hop = 0; hop < 4; hop++) {
        uint32_t rx_len = 0;
        int st = 0;
        if (!net_http_download(cur, buf, max_len, &rx_len, &st, true, verbose)) {
            if (out_status) *out_status = st;
            return false;
        }
        if (st == 301 || st == 302 || st == 303 || st == 307 || st == 308) {
            char loc[200];
            if (!extract_location_header((const char *)buf, rx_len, loc, sizeof(loc))) {
                if (out_status) *out_status = st;
                if (out_len) *out_len = rx_len;
                return true;
            }
            char next_url[224];
            resolve_url_against(cur, loc, next_url, sizeof(next_url));
            k_strncpy(cur, next_url, sizeof(cur));
            if (verbose) {
                vga_puts("[OTA] Redirecionando para: ");
                vga_puts(cur); vga_putc('\n');
            }
            continue;
        }
        if (out_status) *out_status = st;
        if (out_len) *out_len = rx_len;
        return true;
    }
    return false;
}

static void parse_manifest(const char *txt, ota_info_t *out) {
    char line[180];
    uint32_t i = 0;
    while (txt[i]) {
        int li = 0;
        while (txt[i] && txt[i] != '\n' && li < 178) {
            char c = txt[i++];
            if (c != '\r') line[li++] = c;
        }
        line[li] = '\0';
        if (txt[i] == '\n') i++;

        char *tr = k_trim(line);
        if (k_strncmp(tr, "CODE=", 5) == 0) {
            out->remote_code = (uint32_t)k_atoi(tr + 5);
        } else if (k_strncmp(tr, "VERSION=", 8) == 0) {
            k_strncpy(out->remote_version, tr + 8, sizeof(out->remote_version));
        } else if (k_strncmp(tr, "BIN_URL=", 8) == 0) {
            k_strncpy(out->bin_url, tr + 8, sizeof(out->bin_url));
        } else if (k_strncmp(tr, "APKG_URL=", 9) == 0) {
            k_strncpy(out->apkg_url, tr + 9, sizeof(out->apkg_url));
        } else if (k_strncmp(tr, "CHANGELOG=", 10) == 0) {
            k_strncpy(out->changelog, tr + 10, sizeof(out->changelog));
        } else if (k_strncmp(tr, "CRC32=", 6) == 0) {
            out->expected_crc32 = k_atoh(tr + 6);
        } else if (k_strncmp(tr, "APKG_CRC32=", 11) == 0) {
            out->expected_apkg_crc32 = k_atoh(tr + 11);
        }
    }
}

static bool apply_kernel_and_reboot(const char *bin_url, const char *apkg_url,
                                    uint32_t new_code, uint32_t expected_crc,
                                    uint32_t expected_apkg_crc, bool verbose) {
    const vga_theme_t *t = vga_get_theme();
    if (cpu_get_info()->ram_usable_kb < 8192) {
        k_strcpy(g_last.last_msg, "RAM insuficiente (<8MB) para staging OTA duplo.");
        if (verbose) vga_puts_color("[OTA] RAM insuficiente para staging (<8MB).\n", t->err);
        return false;
    }

    char full_k_url[224];
    resolve_url_against(g_ota_url, bin_url, full_k_url, sizeof(full_k_url));

    ota_ui_progress("1/3 Baixando kernel.bin...", full_k_url, 28, false);
    if (verbose) {
        vga_puts_color("[OTA] Baixando kernel...\n", t->accent);
        vga_puts("      URL: "); vga_puts(full_k_url); vga_putc('\n');
    }

    uint8_t *staging_k = (uint8_t *)(uintptr_t)OTA_STAGING_ADDR;
    uint32_t dl_len = 0;
    int http_status = 0;
    if (!download_follow_redirects(full_k_url, staging_k, OTA_MAX_KERNEL + 2048U, &dl_len, &http_status, verbose) ||
        http_status != 200) {
        const tls_info_t *ti = tls_get_last_info();
        if (ti->error_msg[0]) {
            k_strncpy(g_last.last_msg, ti->error_msg, sizeof(g_last.last_msg));
        } else {
            k_strcpy(g_last.last_msg, "Falha ao baixar kernel.bin (servidor/rede offline).");
        }
        ota_ui_progress("Falha ao baixar kernel!", g_last.last_msg, 28, true);
        timer_sleep_ms(1500);
        return false;
    }

    g_last.downloaded_bytes = dl_len;

    /* Validate kernel size and entry signature */
    if (dl_len < 16384U || dl_len > OTA_MAX_KERNEL) {
        k_strcpy(g_last.last_msg, "Tamanho de kernel invalido (>384KB ou <16KB).");
        ota_ui_progress("Erro no kernel!", g_last.last_msg, 40, true);
        timer_sleep_ms(1500);
        return false;
    }

    if (staging_k[0] != 0xFA || staging_k[1] != 0x66 || staging_k[2] != 0xB8 ||
        staging_k[3] != 0x10 || staging_k[4] != 0x00) {
        k_strcpy(g_last.last_msg, "Binario invalido (assinatura _start ausente).");
        ota_ui_progress("Erro no binario!", g_last.last_msg, 40, true);
        timer_sleep_ms(1500);
        return false;
    }

    uint32_t actual_crc = k_crc32(staging_k, dl_len);
    if (expected_crc != 0 && actual_crc != expected_crc) {
        k_strcpy(g_last.last_msg, "CRC32 do kernel nao confere! Atualizacao cancelada.");
        ota_ui_progress("CRC32 invalido!", g_last.last_msg, 40, true);
        timer_sleep_ms(1500);
        return false;
    }

    /* Optional second payload: apkg.bin (apps externos) */
    uint8_t *staging_apkg = (uint8_t *)(uintptr_t)OTA_APKG_STAGING_ADDR;
    uint32_t dl_apkg_len = 0;
    uint32_t actual_apkg_crc = g_installed_apkg_crc32;
    if (apkg_url && apkg_url[0]) {
        char full_a_url[224];
        resolve_url_against(g_ota_url, apkg_url, full_a_url, sizeof(full_a_url));
        ota_ui_progress("2/3 Baixando programas (apkg.bin)...", full_a_url, 60, false);
        if (verbose) {
            vga_puts_color("[OTA] Baixando pacote de programas externos...\n", t->accent);
            vga_puts("      URL: "); vga_puts(full_a_url); vga_putc('\n');
        }

        int a_st = 0;
        bool apkg_dl_ok = download_follow_redirects(full_a_url, staging_apkg, OTA_MAX_APKG + 2048U, &dl_apkg_len, &a_st, verbose);
        if (!apkg_dl_ok || a_st != 200 || dl_apkg_len < 64U || dl_apkg_len > OTA_MAX_APKG) {
            k_strcpy(g_last.last_msg, "Falha ao baixar apkg.bin! Atualizacao cancelada.");
            ota_ui_progress("Erro no apkg.bin!", g_last.last_msg, 60, true);
            timer_sleep_ms(1500);
            return false;
        }
        /* Verify APKG magic "APKG" */
        if (staging_apkg[0] != 'A' || staging_apkg[1] != 'P' ||
            staging_apkg[2] != 'K' || staging_apkg[3] != 'G') {
            k_strcpy(g_last.last_msg, "apkg.bin invalido (assinatura APKG ausente).");
            ota_ui_progress("apkg.bin invalido!", g_last.last_msg, 60, true);
            timer_sleep_ms(1500);
            return false;
        }
        actual_apkg_crc = k_crc32(staging_apkg, dl_apkg_len);
        if (expected_apkg_crc != 0 && actual_apkg_crc != expected_apkg_crc) {
            k_strcpy(g_last.last_msg, "CRC32 do apkg.bin nao confere! Cancelado.");
            ota_ui_progress("CRC32 APKG invalido!", g_last.last_msg, 60, true);
            timer_sleep_ms(1500);
            return false;
        }
        g_last.downloaded_apkg_bytes = dl_apkg_len;
    }

    /* Prepare persistent LBA 1910 config sector before jumping to trampoline */
    g_installed_code = (new_code > 0) ? new_code : AETHER_VERSION_CODE;
    g_installed_crc32 = actual_crc;
    g_installed_apkg_crc32 = actual_apkg_crc;
    write_cfg_to_sector_buf(g_installed_code, g_installed_crc32, g_installed_apkg_crc32);

    uint32_t edx_mode = 1U;
    if (is_uefi_boot()) {
        bool saved_esp = false;
        fat32_vol_info_t vi;
        fat32_get_vol_info(&vi);
        if (vi.mounted && !vi.read_only) {
            fat32_entry_t dir_ent;
            if (fat32_stat("/AETHER", &dir_ent) && dir_ent.is_dir) {
                if (fat32_write_file("/AETHER/KERNEL.BIN", staging_k, dl_len)) {
                    saved_esp = true;
                    if (dl_apkg_len > 0) {
                        (void)fat32_write_file("/AETHER/APKG.BIN", staging_apkg, dl_apkg_len);
                    }
                }
            }
        }
        edx_mode = saved_esp ? 2U : 0U;
        ota_ui_progress(
            saved_esp ? "3/3 Gravado na ESP GPT e reiniciando kernel..." : "3/3 Modo UEFI (RAM): reiniciando kernel...",
            saved_esp ? "Atualizou /AETHER/KERNEL.BIN na particao EFI GPT" : "Aplicando atualizacao direto na memoria RAM",
            95, false);
        if (verbose) {
            vga_puts_color(saved_esp
                ? "[OTA] Gravado em /AETHER (GPT FAT32)! Reiniciando kernel...\n"
                : "[OTA] Modo UEFI ativo: aplicando novo kernel em RAM...\n", t->prompt);
            vga_flush_gfx();
        }
    } else {
        ota_ui_progress("3/3 Gravando no pendrive USB e reiniciando...",
                        "Gravando LBA 1 (kernel) + LBA 800 (apps) + LBA 1910 via BIOS", 95, false);
        if (verbose) {
            vga_puts_color("[OTA] Binarios validados! Gravando no pendrive USB e reiniciando...\n", t->prompt);
            vga_flush_gfx();
        }
    }

    speaker_beep(880, 80);
    speaker_beep(1174, 100);
    timer_sleep_ms(600);

    /* Quiesce EHCI/USB, NIC DMA, HDA, PS/2 Mouse, and PIT BEFORE jumping to OTA trampoline */
    usbnet_release_for_bios();
    net_stop_dma();
    timer_sleep_ms(80);
    hda_shutdown();
    mouse_shutdown();
    if (edx_mode == 1U) {
        timer_restore_bios_18hz();
    }
    cpu_cli();
    outb(0x21, 0xFF);
    outb(0xA1, 0xFF);

    uintptr_t tramp_sz = (uintptr_t)&ota_trampoline_end - (uintptr_t)&ota_trampoline_start;
    memcpy((void *)(uintptr_t)OTA_TRAMP_ADDR, &ota_trampoline_start, tramp_sz);

    /* Jump cleanly to persistent trampoline:
     * esi = staging_k, ecx = dl_len, edx = 1 (BIOS persist) / 2 (UEFI saved) / 0 (RAM-only)
     * ebx = staging_apkg, edi = dl_apkg_len
     */
    __asm__ volatile (
        "jmp *%0"
        :
        : "r"((uint32_t)OTA_TRAMP_ADDR),
          "S"(OTA_STAGING_ADDR),
          "c"(dl_len),
          "d"(edx_mode),
          "b"(dl_apkg_len > 0 ? (uint32_t)OTA_APKG_STAGING_ADDR : 0U),
          "D"(dl_apkg_len)
    );

    return true;
}

bool updater_run_ex(bool verbose, bool auto_apply, bool force) {
    const vga_theme_t *t = vga_get_theme();
    memset(&g_last, 0, sizeof(g_last));
    load_cfg();

    const net_config_t *nc = net_get_config();
    if (!nc->nic_present || !net_link_up()) {
        g_last.status = OTA_STATUS_NO_NET;
        k_strcpy(g_last.last_msg, "Sem cabo RJ-45 ou celular USB conectado.");
        if (verbose) vga_puts_color("[OTA] Sem conexao Ethernet/USB.\n", t->warn);
        return false;
    }

    if (nc->ip == 0) {
        if (verbose) vga_puts("[OTA] Obtendo IP via DHCP...\n");
        if (!net_dhcp_discover(verbose)) {
            g_last.status = OTA_STATUS_NO_NET;
            k_strcpy(g_last.last_msg, "Falha ao obter IP via DHCP.");
            return false;
        }
    }

    if (verbose) {
        vga_puts_color("[OTA] Verificando servidor: ", t->accent);
        vga_puts(g_ota_url); vga_putc('\n');
    }
    ota_ui_progress("Verificando manifesto OTA...", g_ota_url, 15, false);

    uint32_t rx_len = 0;
    int status = 0;
    if (!download_follow_redirects(g_ota_url, g_manifest_buf, sizeof(g_manifest_buf) - 1U, &rx_len, &status, verbose)) {
        const tls_info_t *ti = tls_get_last_info();
        g_last.status = OTA_STATUS_ERROR;
        if (ti->error_msg[0]) {
            k_strncpy(g_last.last_msg, ti->error_msg, sizeof(g_last.last_msg));
        } else {
            k_strcpy(g_last.last_msg, "Servidor OTA inacessivel (verifique IP/URL).");
        }
        if (verbose) vga_puts_color("[OTA] Nao foi possivel conectar ao servidor.\n", t->warn);
        ota_ui_progress("Servidor inacessivel!", g_last.last_msg, 15, true);
        timer_sleep_ms(1200);
        return false;
    }

    g_last.last_http_status = status;
    g_manifest_buf[rx_len < sizeof(g_manifest_buf) - 1U ? rx_len : sizeof(g_manifest_buf) - 1U] = '\0';

    if (status == 200) {
        parse_manifest((const char *)g_manifest_buf, &g_last);
        uint32_t eff_code = (g_installed_code > AETHER_VERSION_CODE) ? g_installed_code : AETHER_VERSION_CODE;
        bool ver_newer = (g_last.remote_code > eff_code);
        bool kernel_changed = (g_last.expected_crc32 != 0 && g_installed_crc32 != 0 &&
                               g_last.expected_crc32 != g_installed_crc32);
        bool apkg_changed = (g_last.expected_apkg_crc32 != 0 && g_installed_apkg_crc32 != 0 &&
                             g_last.expected_apkg_crc32 != g_installed_apkg_crc32);
        bool legacy_upgrade = (auto_apply && g_installed_crc32 == 0 && g_last.expected_crc32 != 0);
        bool needs_update = (force || ver_newer || kernel_changed || apkg_changed || legacy_upgrade);

        if (needs_update && g_last.bin_url[0]) {
            g_last.status = OTA_STATUS_AVAILABLE;
            if (force) {
                k_strcpy(g_last.last_msg, "Reinstalando build v");
            } else if (kernel_changed || apkg_changed) {
                k_strcpy(g_last.last_msg, "Nova build detectada (CRC diferente): v");
            } else {
                k_strcpy(g_last.last_msg, "Nova versao encontrada: v");
            }
            k_strcat(g_last.last_msg, g_last.remote_version[0] ? g_last.remote_version : AETHER_VERSION_STR);
            if (verbose) {
                vga_puts_color("[OTA] Atualizacao pronta: v", t->prompt);
                vga_puts(g_last.remote_version); vga_putc('\n');
                if (g_last.changelog[0]) {
                    vga_puts("      Novidades: "); vga_puts(g_last.changelog); vga_putc('\n');
                }
            }
            if (auto_apply) {
                return apply_kernel_and_reboot(g_last.bin_url, g_last.apkg_url,
                                              g_last.remote_code, g_last.expected_crc32,
                                              g_last.expected_apkg_crc32, verbose);
            }
            return true;
        } else if (g_last.bin_url[0]) {
            g_last.status = OTA_STATUS_UP_TO_DATE;
            k_strcpy(g_last.last_msg, "Sistema em dia (kernel + apps identicos ao servidor)!");
            if (verbose) vga_puts_color("[OTA] Sistema ja esta na build mais recente!\n", t->prompt);
            return false;
        }
    }

    char sc[12];
    k_utoa((uint32_t)status, sc, 10);
    g_last.status = OTA_STATUS_INTERNET_OK_NO_SERVER;
    if (status == 302 || status == 301 || status == 401 || status == 403) {
        k_strcpy(g_last.last_msg, "URL exige login (use rede local ou app publicado ais-pre).");
    } else if (status == 404) {
        k_strcpy(g_last.last_msg, "HTTP 404: manifesto nao encontrado (publique o app ou use PC local).");
    } else {
        k_strcpy(g_last.last_msg, "Servidor respondeu HTTP ");
        k_strcat(g_last.last_msg, sc);
        k_strcat(g_last.last_msg, " (manifesto nao encontrado).");
    }
    if (verbose) {
        vga_puts_color("[OTA] ", t->warn);
        vga_puts(g_last.last_msg);
        vga_putc('\n');
    }
    return false;
}

bool updater_check_only(bool verbose) {
    return updater_run_ex(verbose, false, false);
}

bool updater_apply_now(bool verbose, bool force) {
    return updater_run_ex(verbose, true, force);
}

bool updater_run(bool verbose, bool auto_apply) {
    return updater_run_ex(verbose, auto_apply, false);
}

void updater_boot_autocheck(void) {
    load_cfg();
    if (!g_auto_enabled) return;
    if (!net_link_up() || net_get_config()->ip == 0) return;

    vga_puts_color("[OTA] Conexao ativa! Verificando atualizacoes...\n", VGA_LIGHT_CYAN);
    updater_run(true, true);
}
