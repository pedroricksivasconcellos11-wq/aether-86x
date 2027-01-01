/*
 * Aether-x86 OS v3.5 - Interactive Windows XP Native Apps & Games Suite
 * 100% Freestanding C. Zero external libraries. Zero 64-bit integer divisions.
 */
#include "xp_apps.h"
#include "gfx.h"
#include "string.h"
#include "timer.h"
#include "cpu.h"
#include "net.h"
#include "ramfs.h"
#include "updater.h"
#include "mouse.h"
#include "power.h"
#include "hda.h"
#include "keyboard.h"
#include "fat32.h"
#include "disk.h"
#include "sched.h"
#include "kheap.h"
#include "paging.h"
#include "ata.h"
#include "c700_drv.h"

#ifdef AEX_APP
#include "aex_sdk.h"
#endif

/* ---------------- Shared Helpers & Clipboard ---------------- */
static char g_clip[64] = "";

static bool hit(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}

static void draw_btn(int x, int y, int w, int h, const char *label, uint32_t bg, uint32_t fg) {
    gfx_fill_rect(x, y, w, h, bg);
    gfx_rect(x, y, w, h, RGB(148, 163, 184));
    int tw = (int)k_strlen(label) * 8;
    int tx = x + (w - tw) / 2;
    if (tx < x + 4) tx = x + 4;
    gfx_draw_text(tx, y + (h - 14) / 2, label, fg);
}

static void draw_panel(int x, int y, int w, int h, uint32_t bg, uint32_t border) {
    gfx_fill_rect(x, y, w, h, bg);
    gfx_rect(x, y, w, h, border);
}

static void draw_card(int x, int y, int w, int h, uint8_t card, bool selected, bool face_down) {
    if (face_down) {
        gfx_fill_rect(x, y, w, h, RGB(37, 99, 235));
        gfx_rect(x, y, w, h, RGB(255, 255, 255));
        gfx_rect(x + 3, y + 3, w - 6, h - 6, RGB(147, 197, 253));
        return;
    }
    uint32_t bg = selected ? RGB(254, 249, 195) : RGB(255, 255, 255);
    uint32_t bd = selected ? RGB(234, 179, 8) : RGB(71, 85, 105);
    gfx_fill_rect(x, y, w, h, bg);
    gfx_rect(x, y, w, h, bd);
    if (selected) gfx_rect(x + 1, y + 1, w - 2, h - 2, RGB(202, 138, 4));
    int suit = card >> 4;
    int rank = card & 0x0F;
    bool red = (suit == 1 || suit == 2);
    uint32_t fg = red ? RGB(220, 38, 38) : RGB(15, 23, 42);
    static const char *rstr[14] = {"","A","2","3","4","5","6","7","8","9","10","J","Q","K"};
    static const char *sstr[4]  = {"E","C","O","P"}; /* Espadas, Copas, Ouros, Paus */
    if (rank >= 1 && rank <= 13) {
        char lbl[6];
        k_strcpy(lbl, rstr[rank]);
        k_strcat(lbl, sstr[suit & 3]);
        gfx_draw_text_bold(x + 3, y + 3, lbl, fg);
        if (h >= 40) gfx_draw_text_bold(x + w / 2 - 4, y + h / 2 - 6, sstr[suit & 3], fg);
    }
}

static uint32_t g_rng = 0x5A3C9E17U;
static uint32_t xrand(void) {
    uint32_t x = g_rng ^ timer_get_ticks();
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x ? x : 0x12345679U;
    return g_rng;
}

static void append_char(char *buf, int cap, char c) {
    int l = (int)k_strlen(buf);
    if (c == '\b') {
        if (l > 0) buf[l - 1] = '\0';
        return;
    }
    if (k_isprint(c) && l + 1 < cap) {
        buf[l] = c;
        buf[l + 1] = '\0';
    }
}

/* ---------------- App Metadata ---------------- */
void xp_app_get_meta(win_app_t app, char *out_title, int *out_w, int *out_h) {
    int w = 520, h = 360;
    const char *t = "Aplicativo Aether";
    switch (app) {
        case WIN_BROWSER:       t = "AetherChrome v" AETHER_VERSION_STR " - Navegador"; w = 780; h = 480; break;
        case WIN_OUTLOOK:       t = "Outlook Express";                     w = 600; h = 390; break;
        case WIN_WMP:           t = "Windows Media Player";                w = 500; h = 390; break;
        case WIN_MSN:           t = "Windows Messenger";                   w = 480; h = 370; break;
        case WIN_MOVIEMAKER:    t = "Windows Movie Maker";                 w = 600; h = 370; break;
        case WIN_REMOTE_ASSIST: t = "Assistencia Remota";                  w = 480; h = 320; break;
        case WIN_TOUR:          t = "Tour pelo Aether-x86 v" AETHER_VERSION_STR; w = 560; h = 360; break;
        case WIN_NOTEPAD:       t = "Bloco de Notas";                      w = 540; h = 380; break;
        case WIN_WORDPAD:       t = "WordPad - Documento.rtf";             w = 580; h = 380; break;
        case WIN_PAINT:         t = "Paint 32-bit";                        w = 520; h = 400; break;
        case WIN_CALC:          t = "Calculadora";                         w = 296; h = 358; break;
        case WIN_ADDRESSBOOK:   t = "Catalogo de Enderecos";               w = 520; h = 350; break;
        case WIN_CMD:           t = "Terminal / Prompt (FAT32)";           w = 600; h = 380; break;
        case WIN_FILES:         t = "Explorador de Arquivos";              w = 640; h = 424; break;
        case WIN_SYNC:          t = "Sincronizar Arquivos Offline";        w = 480; h = 290; break;
        case WIN_VOLUME:        t = "Controle de Volume";                  w = 440; h = 312; break;
        case WIN_SOUNDREC:      t = "Gravador de Som";                     w = 410; h = 230; break;
        case WIN_MAGNIFIER:     t = "Ampliador (Lupa)";                    w = 400; h = 270; break;
        case WIN_ACC_WIZARD:    t = "Assistente de Acessibilidade";        w = 480; h = 310; break;
        case WIN_UTIL_MGR:      t = "Gerenciador de Utilitarios";          w = 460; h = 280; break;
        case WIN_NARRATOR:      t = "Narrador";                            w = 440; h = 250; break;
        case WIN_OSK:           t = "Teclado Virtual (OSK)";               w = 600; h = 275; break;
        case WIN_NET_WIZARD:    t = "Assistente de Configuracao de Rede";  w = 500; h = 310; break;
        case WIN_CONN_WIZARD:   t = "Assistente para Nova Conexao";        w = 500; h = 310; break;
        case WIN_RDP:           t = "Conexao Area de Trabalho Remota";     w = 460; h = 285; break;
        case WIN_HYPERTERM:     t = "HyperTerminal";                       w = 520; h = 320; break;
        case WIN_NETMEETING:    t = "NetMeeting";                          w = 560; h = 360; break;
        case WIN_FAST:          t = "Transferencia de Arquivos (FAST)";    w = 490; h = 300; break;
        case WIN_BACKUP:        t = "Utilitario de Backup";                w = 500; h = 320; break;
        case WIN_SECURITY:      t = "Central de Seguranca";                w = 530; h = 340; break;
        case WIN_DEFRAG:        t = "Desfragmentador de Disco";            w = 540; h = 330; break;
        case WIN_MONITOR:       t = "Informacoes do Sistema (msinfo32)";   w = 440; h = 300; break;
        case WIN_CLEANMGR:      t = "Limpeza de Disco";                    w = 460; h = 320; break;
        case WIN_CHARMAP:       t = "Mapa de Caracteres";                  w = 480; h = 340; break;
        case WIN_SYSRESTORE:    t = "Restauracao do Sistema";              w = 500; h = 320; break;
        case WIN_TASKS:         t = "Gerenciador de Tarefas";              w = 560; h = 376; break;
        case WIN_MINES:         t = "Campo Minado";                        w = 348; h = 300; break;
        case WIN_HEARTS:        t = "Copas (Hearts)";                      w = 580; h = 380; break;
        case WIN_FREECELL:      t = "FreeCell";                            w = 600; h = 390; break;
        case WIN_SOLITAIRE:     t = "Paciencia (Solitaire)";               w = 600; h = 390; break;
        case WIN_SPIDER:        t = "Paciencia Spider";                    w = 620; h = 390; break;
        case WIN_PINBALL:       t = "3D Pinball - Space Cadet";            w = 460; h = 440; break;
        case WIN_MSNZONE:       t = "MSN Gaming Zone - Jogos Online";      w = 520; h = 340; break;
        case WIN_NET_OTA:       t = "Rede USB / Atualizador Persistente";  w = 560; h = 370; break;
        case WIN_VELHA:         t = "Jogo da Velha";                       w = 290; h = 320; break;
        case WIN_CONTROL:       t = "Painel de Controle";                  w = 580; h = 482; break;
        default: break;
    }
    k_strncpy(out_title, t, 40);
    *out_w = w;
    *out_h = h;
}

/* ========================================================================== */
/* App States                                                                 */
/* ========================================================================== */

/* 1. Outlook Express */
typedef struct {
    bool used;
    uint8_t folder; /* 0=Entrada, 1=Saida, 2=Enviados, 3=Excluidos */
    char from[28];
    char subj[40];
    char body[112];
} mail_t;
static mail_t g_mails[10];
static bool g_mail_init = false;
static int g_mail_folder = 0, g_mail_sel = 0;
static bool g_mail_compose = false;
static char g_mail_to[32] = "contato@aether-os.local";
static char g_mail_subj[40] = "Ola do Aether-x86!";
static char g_mail_body[96] = "Enviado pelo Outlook Express nativo.";
static int g_mail_focus = 0; /* 0=to, 1=subj, 2=body */
static char g_mail_stat[48] = "Pronto";

static void mail_ensure_init(void) {
    if (g_mail_init) return;
    g_mail_init = true;
    memset(g_mails, 0, sizeof(g_mails));
    g_mails[0].used = true; g_mails[0].folder = 0;
    k_strcpy(g_mails[0].from, "Equipe Aether-x86");
    k_strcpy(g_mails[0].subj, "Bem-vindo ao v3.5!");
    k_strcpy(g_mails[0].body, "HTTPS/TLS 1.2, AetherChrome com abas e OTA persistente ativos.");
    g_mails[1].used = true; g_mails[1].folder = 0;
    k_strcpy(g_mails[1].from, "Sistema OTA");
    k_strcpy(g_mails[1].subj, "Atualizador Persistente");
    k_strcpy(g_mails[1].body, "As atualizacoes agora gravam direto no USB/HDD via BIOS INT 13h.");
    g_mails[2].used = true; g_mails[2].folder = 2;
    k_strcpy(g_mails[2].from, "Pedro (C700)");
    k_strcpy(g_mails[2].subj, "Teste de Rede");
    k_strcpy(g_mails[2].body, "Driver Realtek + USB Tether funcionando em 2.5x mouse.");
}

/* 2. WMP */
static int g_wmp_track = 0, g_wmp_pos = 18;
static bool g_wmp_playing = true;
static uint32_t g_wmp_last_ms = 0;
static const char *g_wmp_tracks[4] = {
    "01. Aether Boot Chime.wav",
    "02. Synthwave C700 Mix.mp3",
    "03. Space Cadet Theme.mid",
    "04. Windows XP Welcome.wma"
};

/* 3. Messenger */
static int g_msn_contact = 0, g_msn_cnt = 2;
static char g_msn_input[64] = "";
static char g_msn_log[8][64] = {
    "Suporte: Ola! HTTPS/TLS 1.2 e OTA estao ativos.",
    "Voce: Legal! Vou testar o AetherChrome e o Pinball."
};

/* 4. Movie Maker */
static int g_mm_clip = 0, g_mm_pos = 0;
static bool g_mm_playing = false;
static uint32_t g_mm_last_ms = 0;
static const char *g_mm_clips[3] = {"Cena 1: Boot VESA", "Cena 2: AetherChrome", "Cena 3: Pinball"};

/* 5. Remote Assist & Tour */
static bool g_ra_invite = false;
static char g_ra_status[56] = "Aguardando criacao de convite...";
static int g_tour_slide = 0;

/* 6. WordPad */
static char g_wp_buf[360] = "Aether-x86 WordPad v3.5\nDigite aqui e use os botoes B / I / U.\nClique em Salvar para gravar WORDPAD.RTF no RAMFS!";
static bool g_wp_bold = false, g_wp_italic = false, g_wp_under = false;
static int g_wp_align = 0; /* 0=L,1=C,2=R */
static char g_wp_stat[48] = "Pronto";

/* 7. Address Book */
static char g_ab_names[8][28] = {"Pedro (Voce)", "Suporte Aether", "Servidor OTA"};
static char g_ab_mails[8][36] = {"pedro@presario.c700", "suporte@aether-os.dev", "ota@aether-os.dev"};
static int g_ab_cnt = 3, g_ab_sel = 0;

/* 8. Terminal / Prompt (FAT32 + Kernel + History) */
static char g_cmd_in[72] = "";
static char g_cmd_out[15][72];
static int  g_cmd_lines = 0;
static bool g_cmd_init = false;
static char g_cmd_hist[8][72];
static int  g_cmd_hist_cnt = 0;
static int  g_cmd_hist_pos = -1;

static void cmd_push(const char *s) {
    if (g_cmd_lines < 15) {
        k_strncpy(g_cmd_out[g_cmd_lines++], s, 71);
    } else {
        for (int i = 0; i < 14; i++) k_strcpy(g_cmd_out[i], g_cmd_out[i + 1]);
        k_strncpy(g_cmd_out[14], s, 71);
    }
}

static bool starts_ci(const char *s, const char *prefix) {
    while (*prefix) {
        char a = *s++, b = *prefix++;
        if (a >= 'A' && a <= 'Z') a = (char)(a + 32);
        if (b >= 'A' && b <= 'Z') b = (char)(b + 32);
        if (a != b) return false;
    }
    return true;
}

static bool cmd_check_write_guard(void) {
    if (!fat32_is_mounted()) return true;
    fat32_vol_info_t vi;
    fat32_get_vol_info(&vi);
    if (disk_needs_confirmation(vi.dev_idx)) {
        char msg[72];
        k_strcpy(msg, "Bloqueado! HD protegido. Use 'unlock ");
        k_strcat(msg, vi.dev_name);
        k_strcat(msg, "' para confirmar.");
        cmd_push(msg);
        return false;
    }
    return true;
}

static void cmd_exec(const char *raw) {
    char prompt[88];
    k_strcpy(prompt, fat32_is_mounted() ? "FAT32:" : "RAM:");
    k_strncpy(prompt + k_strlen(prompt), fat32_is_mounted() ? fat32_getcwd() : "/", 20);
    k_strcat(prompt, "> ");
    k_strncpy(prompt + k_strlen(prompt), raw, 44);
    cmd_push(prompt);

    char line[72];
    k_strncpy(line, raw, 71);
    char *cmd = k_trim(line);
    if (!cmd[0]) return;

    if (g_cmd_hist_cnt == 0 || k_strcmp(g_cmd_hist[g_cmd_hist_cnt - 1], cmd) != 0) {
        if (g_cmd_hist_cnt < 8) {
            k_strncpy(g_cmd_hist[g_cmd_hist_cnt++], cmd, 71);
        } else {
            for (int i = 0; i < 7; i++) k_strcpy(g_cmd_hist[i], g_cmd_hist[i + 1]);
            k_strncpy(g_cmd_hist[7], cmd, 71);
        }
    }
    g_cmd_hist_pos = -1;

    if (k_strcasecmp(cmd, "help") == 0) {
        cmd_push("Disk: ls/dir, pwd, cd <p>, mkdir <p>, rmdir <p>, cat <f>, write <f> <txt>");
        cmd_push("Sys:  rm <f>, disks, unlock <dev>, ps, mem, sysinfo, ver, cls, exit");
        cmd_push("Net:  ipconfig, dhcp, usb, update, open <app>, echo <txt>");
    } else if (k_strcasecmp(cmd, "exit") == 0 || k_strcasecmp(cmd, "quit") == 0) {
        gui_task_win_t wins[12];
        int wc = gui_list_open_wins(wins, 12);
        for (int i = 0; i < wc; i++) {
            if (wins[i].active || k_strstr(wins[i].title, "Terminal") != NULL) {
                gui_close_win_idx(wins[i].idx);
                break;
            }
        }
    } else if (k_strcasecmp(cmd, "ver") == 0) {
        cmd_push("Aether-x86 OS v" AETHER_VERSION_STR " (Etapa 4: Apps + FAT32 + TLS 1.2)");
    } else if (k_strcasecmp(cmd, "cls") == 0 || k_strcasecmp(cmd, "clear") == 0) {
        g_cmd_lines = 0;
    } else if (k_strcasecmp(cmd, "whoami") == 0) {
        cmd_push("presario-c700\\pedro (Administrador)");
    } else if (k_strcasecmp(cmd, "pwd") == 0) {
        if (fat32_is_mounted()) {
            fat32_vol_info_t vi;
            fat32_get_vol_info(&vi);
            char pbuf[72];
            k_strcpy(pbuf, vi.dev_name);
            k_strcat(pbuf, ":");
            k_strncpy(pbuf + k_strlen(pbuf), fat32_getcwd(), 56);
            cmd_push(pbuf);
        } else {
            cmd_push("ramfs:/");
        }
    } else if (starts_ci(cmd, "cd ")) {
        if (!fat32_is_mounted()) {
            cmd_push("FAT32 nao montado (somente RAMFS).");
        } else if (fat32_chdir(cmd + 3)) {
            cmd_push(fat32_getcwd());
        } else {
            cmd_push(fat32_get_last_err());
        }
    } else if (k_strcasecmp(cmd, "dir") == 0 || k_strcasecmp(cmd, "ls") == 0) {
        if (fat32_is_mounted()) {
            fat32_entry_t *ents = (fat32_entry_t *)kmalloc(sizeof(fat32_entry_t) * 16U);
            if (!ents) { cmd_push("Sem memoria"); return; }
            int n = fat32_list(NULL, ents, 16);
            if (n <= 0) cmd_push("  (Pasta vazia)");
            for (int i = 0; i < n && i < 10; i++) {
                char row[72], sz[16];
                if (ents[i].is_dir) {
                    k_strcpy(row, "  [DIR]  ");
                    k_strncpy(row + 9, ents[i].name, 58);
                } else {
                    k_utoa(ents[i].size, sz, 10);
                    k_strcpy(row, "  ");
                    k_strncpy(row + 2, ents[i].name, 42);
                    k_strcat(row, "  ("); k_strcat(row, sz); k_strcat(row, " B)");
                }
                cmd_push(row);
            }
            if (n > 10) cmd_push("  ... (+ arquivos; abra Explorador)");
            kfree(ents);
        } else {
            int found = 0;
            for (int i = 0; i < RAMFS_MAX_FILES; i++) {
                const ramfs_file_t *f = ramfs_get(i);
                if (!f || !f->used) continue;
                char row[72], sz[16];
                k_utoa(f->size, sz, 10);
                k_strcpy(row, "  ");
                k_strncpy(row + 2, f->name, 42);
                k_strcat(row, "  ("); k_strcat(row, sz); k_strcat(row, " B)");
                cmd_push(row);
                if (++found >= 8) break;
            }
            if (!found) cmd_push("  (RAMFS vazio)");
        }
    } else if (starts_ci(cmd, "mkdir ")) {
        if (!fat32_is_mounted()) cmd_push("FAT32 nao montado.");
        else if (cmd_check_write_guard()) {
            cmd_push(fat32_mkdir(cmd + 6) ? "Pasta criada no FAT32." : fat32_get_last_err());
        }
    } else if (starts_ci(cmd, "rmdir ")) {
        if (!fat32_is_mounted()) cmd_push("FAT32 nao montado.");
        else if (cmd_check_write_guard()) {
            cmd_push(fat32_rmdir(cmd + 6) ? "Pasta removida." : fat32_get_last_err());
        }
    } else if (starts_ci(cmd, "type ") || starts_ci(cmd, "cat ")) {
        const char *fn = starts_ci(cmd, "type ") ? (cmd + 5) : (cmd + 4);
        if (fat32_is_mounted()) {
            char buf[204];
            uint32_t got = 0;
            if (!fat32_read_file(fn, buf, 200U, &got)) {
                cmd_push(fat32_get_last_err());
            } else {
                buf[got] = '\0';
                uint32_t pos = 0;
                for (int ln = 0; ln < 3 && pos < got; ln++) {
                    char chunk[70];
                    int k = 0;
                    while (pos < got && buf[pos] != '\n' && k < 68) {
                        if (k_isprint(buf[pos])) chunk[k++] = buf[pos];
                        pos++;
                    }
                    if (pos < got && buf[pos] == '\n') pos++;
                    chunk[k] = '\0';
                    cmd_push(chunk[0] ? chunk : " ");
                }
            }
        } else {
            int idx = ramfs_find(fn);
            if (idx < 0) cmd_push("Arquivo nao encontrado.");
            else {
                const ramfs_file_t *f = ramfs_get(idx);
                char chunk[70];
                int l = f->size < 68 ? (int)f->size : 68;
                memcpy(chunk, f->data, (uint32_t)l);
                chunk[l] = '\0';
                cmd_push(chunk);
            }
        }
    } else if (starts_ci(cmd, "write ")) {
        char *sp = cmd + 6;
        while (*sp == ' ') sp++;
        char fname[36];
        int fi = 0;
        while (*sp && *sp != ' ' && fi < 34) fname[fi++] = *sp++;
        fname[fi] = '\0';
        while (*sp == ' ') sp++;
        if (!fname[0]) { cmd_push("Uso: write <arquivo> <texto>"); return; }
        if (fat32_is_mounted()) {
            if (cmd_check_write_guard()) {
                cmd_push(fat32_write_file(fname, sp, (uint32_t)k_strlen(sp)) ? "Gravado no FAT32!" : fat32_get_last_err());
            }
        } else {
            ramfs_write(fname, sp, (uint32_t)k_strlen(sp), false);
            cmd_push("Gravado no RAMFS.");
        }
    } else if (starts_ci(cmd, "rm ")) {
        if (fat32_is_mounted()) {
            if (cmd_check_write_guard()) {
                cmd_push(fat32_delete(cmd + 3) ? "Arquivo apagado." : fat32_get_last_err());
            }
        } else {
            cmd_push(ramfs_delete(cmd + 3) ? "Apagado do RAMFS." : "Nao encontrado.");
        }
    } else if (k_strcasecmp(cmd, "disks") == 0) {
        int dc = disk_count();
        if (dc == 0) cmd_push("Nenhum disco ATA detectado.");
        for (int i = 0; i < dc; i++) {
            const disk_dev_t *d = disk_get(i);
            if (!d) continue;
            char row[72], nb[16];
            k_strcpy(row, d->name); k_strcat(row, " ");
            k_utoa(d->total_mb, nb, 10); k_strcat(row, nb); k_strcat(row, "MB ");
            k_strcat(row, d->has_fat32 ? "FAT32 " : "RAW   ");
            k_strcat(row, disk_can_write(i) ? "[R/W] " : "[RO-Prot] ");
            k_strncpy(row + k_strlen(row), d->model, 24);
            cmd_push(row);
        }
    } else if (starts_ci(cmd, "unlock ")) {
        const char *target = cmd + 7;
        int dc = disk_count();
        bool found = false;
        for (int i = 0; i < dc; i++) {
            const disk_dev_t *d = disk_get(i);
            if (d && (k_strcasecmp(d->name, target) == 0 || (target[0] == (char)('0' + i) && !target[1]))) {
                disk_confirm_internal_write(i, true);
                cmd_push("Escrita confirmada para este disco!");
                found = true;
                break;
            }
        }
        if (!found) cmd_push("Disco nao encontrado. Use 'disks'.");
    } else if (k_strcasecmp(cmd, "ps") == 0) {
        int tc = sched_get_count();
        for (int i = 0; i < tc && i < 8; i++) {
            task_info_t ti;
            if (!sched_get_info(i, &ti) || ti.state == TASK_UNUSED) continue;
            char row[72], nb[16];
            k_strcpy(row, "#"); k_utoa((uint32_t)ti.pid, nb, 10); k_strcat(row, nb);
            k_strcat(row, " "); k_strcat(row, ti.name);
            k_strcat(row, ti.state == TASK_RUNNING ? " [RUN] " : (ti.state == TASK_READY ? " [RDY] " : " [SLP] "));
            k_utoa(ti.cpu_ticks, nb, 10); k_strcat(row, nb); k_strcat(row, "t");
            cmd_push(row);
        }
    } else if (k_strcasecmp(cmd, "mem") == 0) {
        kheap_stats_t hs;
        kheap_get_stats(&hs);
        char row[72], nb[16];
        k_strcpy(row, "Heap: "); k_utoa(hs.used_bytes / 1024U, nb, 10); k_strcat(row, nb);
        k_strcat(row, "/"); k_utoa(hs.total_bytes / 1024U, nb, 10); k_strcat(row, " KB | Paginas 4K: ");
        k_utoa(paging_get_mapped_pages(), nb, 10); k_strcat(row, nb);
        cmd_push(row);
    } else if (k_strcasecmp(cmd, "ipconfig") == 0) {
        const net_config_t *nc = net_get_config();
        char row[72], ipb[24];
        k_strcpy(row, "NIC: ");
        k_strcat(row, nc->nic_present ? nc->nic_name : "Nenhuma");
        cmd_push(row);
        if (nc->ip != 0) {
            k_format_ip(nc->ip, ipb);
            k_strcpy(row, "IPv4: "); k_strcat(row, ipb);
            cmd_push(row);
        } else {
            cmd_push("IPv4: 0.0.0.0 (use 'dhcp' ou 'usb')");
        }
    } else if (k_strcasecmp(cmd, "dhcp") == 0) {
        cmd_push(net_dhcp_discover(false) ? "DHCP OK!" : "Falha DHCP (sem cabo/link).");
    } else if (k_strcasecmp(cmd, "usb") == 0) {
        cmd_push(net_try_usb_tether(false) ? "USB Tether detectado!" : "Nenhum USB Android.");
    } else if (k_strcasecmp(cmd, "update") == 0) {
        updater_run(false, true);
        cmd_push(updater_get_last()->last_msg);
    } else if (k_strcasecmp(cmd, "sysinfo") == 0) {
        char row[72], mb[16];
        k_utoa(cpu_get_info()->ram_usable_kb / 1024U, mb, 10);
        k_strcpy(row, "RAM: "); k_strcat(row, mb); k_strcat(row, " MB | Video: ");
        k_utoa((uint32_t)gfx_width(), mb, 10); k_strcat(row, mb); k_strcat(row, "x");
        k_utoa((uint32_t)gfx_height(), mb, 10); k_strcat(row, mb);
        cmd_push(row);
    } else if (starts_ci(cmd, "echo ")) {
        cmd_push(cmd + 5);
    } else if (starts_ci(cmd, "open ")) {
        const char *a = cmd + 5;
        if (k_strcasecmp(a, "chrome") == 0 || k_strcasecmp(a, "ie") == 0) { gui_open_app(WIN_BROWSER); cmd_push("Abrindo AetherChrome..."); }
        else if (k_strcasecmp(a, "files") == 0) { gui_open_app(WIN_FILES); cmd_push("Abrindo Explorador..."); }
        else if (k_strcasecmp(a, "notepad") == 0) { gui_open_app(WIN_NOTEPAD); cmd_push("Abrindo Bloco de Notas..."); }
        else if (k_strcasecmp(a, "paint") == 0) { gui_open_app(WIN_PAINT); cmd_push("Abrindo Paint..."); }
        else if (k_strcasecmp(a, "calc") == 0) { gui_open_app(WIN_CALC); cmd_push("Abrindo Calculadora..."); }
        else if (k_strcasecmp(a, "tasks") == 0) { gui_open_app(WIN_TASKS); cmd_push("Abrindo Gerenciador de Tarefas..."); }
        else if (k_strcasecmp(a, "control") == 0) { gui_open_app(WIN_CONTROL); cmd_push("Abrindo Painel de Controle..."); }
        else if (k_strcasecmp(a, "ota") == 0) { gui_open_app(WIN_NET_OTA); cmd_push("Abrindo Atualizador OTA..."); }
        else if (k_strcasecmp(a, "pinball") == 0) { gui_open_app(WIN_PINBALL); cmd_push("Abrindo Pinball..."); }
        else if (k_strcasecmp(a, "minicraft") == 0) { gui_open_app(WIN_MINICRAFT); cmd_push("Abrindo Minicraft 3D..."); }
        else if (k_strcasecmp(a, "tetris") == 0) { gui_open_app(WIN_TETRIS); cmd_push("Abrindo Tetris..."); }
        else if (k_strcasecmp(a, "flappy") == 0) { gui_open_app(WIN_FLAPPY); cmd_push("Abrindo Flappy..."); }
        else if (k_strcasecmp(a, "piano") == 0) { gui_open_app(WIN_PIANO); cmd_push("Abrindo Piano..."); }
        else if (k_strcasecmp(a, "snake") == 0) { gui_open_app(WIN_SNAKE); cmd_push("Abrindo Snake Pro..."); }
        else if (k_strcasecmp(a, "2048") == 0) { gui_open_app(WIN_2048); cmd_push("Abrindo 2048 Puzzle..."); }
        else if (k_strcasecmp(a, "breakout") == 0) { gui_open_app(WIN_BREAKOUT); cmd_push("Abrindo Breakout..."); }
        else if (k_strcasecmp(a, "pong") == 0) { gui_open_app(WIN_PONG); cmd_push("Abrindo Pong Classic..."); }
        else if (k_strcasecmp(a, "hex") == 0) { gui_open_app(WIN_HEXVIEW); cmd_push("Abrindo Inspetor Hex..."); }
        else if (k_strcasecmp(a, "calendario") == 0 || k_strcasecmp(a, "cal") == 0) { gui_open_app(WIN_CALENDAR); cmd_push("Abrindo Calendario..."); }
        else if (k_strcasecmp(a, "fractal") == 0) { gui_open_app(WIN_FRACTAL); cmd_push("Abrindo Fractais 32-bit..."); }
        else if (k_strcasecmp(a, "bench") == 0) { gui_open_app(WIN_BENCH); cmd_push("Abrindo Benchmark..."); }
        else if (k_strcasecmp(a, "drivers") == 0 || k_strcasecmp(a, "hardware") == 0) { gui_open_app(WIN_DEVMGR); cmd_push("Abrindo Gerenciador de Dispositivos..."); }
        else if (k_strcasecmp(a, "doom") == 0) { gui_open_app(WIN_DOOM); cmd_push("Abrindo DOOM Real..."); }
        else if (k_strcasecmp(a, "apps100") == 0 || k_strcasecmp(a, "100apps") == 0 || k_strcasecmp(a, "centena") == 0) { gui_open_app(WIN_CENTENA); cmd_push("Abrindo 100 Apps+..."); }
        else if (k_strcasecmp(a, "rar") == 0 || k_strcasecmp(a, "winrar") == 0) { gui_open_app(WIN_WINRAR); cmd_push("Abrindo AetherRAR..."); }
        else if (k_strcasecmp(a, "arcade") == 0 || k_strcasecmp(a, "snes") == 0) { gui_open_app(WIN_ARCADE); cmd_push("Abrindo SNES Arcade..."); }
        else if (k_strcasecmp(a, "store") == 0 || k_strcasecmp(a, "loja") == 0) { gui_open_app(WIN_STORE); cmd_push("Abrindo AetherStore..."); }
        else if (k_strcasecmp(a, "tools") == 0 || k_strcasecmp(a, "ferramentas") == 0) { gui_open_app(WIN_TOOLS); cmd_push("Abrindo Ferramentas..."); }
        else if (k_strcasecmp(a, "mpgame") == 0 || k_strcasecmp(a, "multiplayer") == 0 || k_strcasecmp(a, "online") == 0) { gui_open_app(WIN_MPGAME); cmd_push("Abrindo Jogos Online..."); }
        else if (k_strcasecmp(a, "vida") == 0) { gui_open_app(WIN_VIDA); cmd_push("Abrindo Vida..."); }
        else if (k_strcasecmp(a, "port2") == 0 || k_strcasecmp(a, "ports") == 0) { gui_open_app(WIN_PORT2); cmd_push("Abrindo Ports C..."); }
        else if (k_strcasecmp(a, "wifi") == 0) { gui_open_app(WIN_WIFI); cmd_push("Abrindo Wi-Fi C700..."); }
        else cmd_push("Apps: chrome files notepad paint calc tasks control drivers doom apps100 rar arcade store tools mpgame wifi");
    } else if (k_strcasecmp(cmd, "drivers") == 0 || k_strcasecmp(cmd, "dispositivos") == 0) {
        const c700_hw_t *h = c700_get_hw();
        char msg[80], nb[12];
        k_utoa((uint32_t)h->active_drivers, nb, 10);
        k_strcpy(msg, "C700: "); k_strcat(msg, nb); k_strcat(msg, " drivers | ACPI=");
        k_strcat(msg, h->acpi_ok ? h->oem_id : "FB");
        k_strcat(msg, " UHCI="); k_utoa(h->uhci_count, nb, 10); k_strcat(msg, nb);
        k_strcat(msg, " EHCI="); k_utoa(h->ehci_count, nb, 10); k_strcat(msg, nb);
        cmd_push(msg);
        cmd_push("Use 'open drivers' para abrir Gerenciador de Dispositivos.");
    } else if (k_strcasecmp(cmd, "bateria") == 0) {
        c700_refresh();
        cmd_push(c700_get_hw()->power_desc);
    } else if (k_strcasecmp(cmd, "brilho") == 0) {
        char msg[48], nb[12];
        k_utoa((uint32_t)c700_get_backlight(), nb, 10);
        k_strcpy(msg, "Brilho LCD: "); k_strcat(msg, nb); k_strcat(msg, "% (use: brilho 15..100)");
        cmd_push(msg);
    } else if (starts_ci(cmd, "brilho ")) {
        int pct = k_atoi(cmd + 7);
        c700_set_backlight(pct);
        cmd_push(c700_get_hw()->last_msg);
    } else if (k_strcasecmp(cmd, "ejetar") == 0) {
        if (atapi_drive_count() > 0 && atapi_eject(0)) cmd_push("DVD-RW ejetado!");
        else cmd_push("Nenhum drive optico ATAPI detectado.");
    } else if (k_strcasecmp(cmd, "acpi") == 0) {
        const c700_hw_t *h = c700_get_hw();
        char msg[72], nb[12];
        k_strcpy(msg, "ACPI: "); k_strcat(msg, h->acpi_ok ? h->oem_id : "Fallback");
        k_strcat(msg, " | PM1a=0x"); k_utoa(h->pm1a_cnt, nb, 16); k_strcat(msg, nb);
        cmd_push(msg);
    } else if (k_strcasecmp(cmd, "fonte") == 0) {
        char msg[64];
        k_strcpy(msg, "Fonte atual: ");
        k_strcat(msg, gfx_font_style_name(gfx_get_font_style()));
        cmd_push(msg);
        cmd_push("Use: fonte 0 (Moderna) | 1 (Mono) | 2 (Elegante) | 3 (Classica)");
    } else if (starts_ci(cmd, "fonte ")) {
        int id = k_atoi(cmd + 6);
        if (id >= 0 && id < FONT_STYLE_COUNT) {
            gfx_set_font_style(id);
            char msg[48];
            k_strcpy(msg, "Fonte alterada para: ");
            k_strcat(msg, gfx_font_style_name(id));
            cmd_push(msg);
        } else {
            cmd_push("Use: fonte 0..3");
        }
    } else {
        cmd_push("Comando invalido. Digite 'help'.");
    }
}

/* 9. Sync / Volume / SoundRec / Magnifier / Acc / Narrator / OSK */
static char g_sync_msg[56] = "Clique em Sincronizar Tudo para atualizar.";
static int g_vol[4] = {80, 65, 50, 70};
static bool g_mute[4] = {false, false, false, false};
static int g_sr_mode = 0; /* 0=stop,1=rec,2=play */
static int g_sr_sec = 0;
static uint32_t g_sr_last_ms = 0;
static int g_mag_zoom = 2;
static bool g_mag_follow = true;
static bool g_acc_chk[4] = {false, true, false, true};
static char g_acc_msg[48] = "Configuracao padrao.";
static int g_nar_idx = 0;
static const char *g_nar_msgs[4] = {
    "Area de trabalho Aether-x86 ativa.",
    "AetherChrome v3.5 com HTTPS/TLS 1.2 pronto.",
    "Atualizador persistente USB/HDD operacional.",
    "Todos os 43 aplicativos estao interativos."
};
static char g_osk_buf[64] = "";

/* 10. Communications */
static char g_nw_msg[64] = "Pronto para configurar rede Ethernet ou USB.";
static int g_cw_opt = 0;
static char g_cw_msg[56] = "Selecione um tipo de conexao e clique Avancar.";
static char g_rdp_host[40] = "192.168.0.10";
static bool g_rdp_edit = false;
static char g_rdp_msg[60] = "Informe o IP/host e clique Conectar (porta 3389).";
static char g_ht_in[40] = "AT";
static bool g_ht_conn = false;
static char g_ht_log[6][56] = {"HyperTerminal v3.5 (COM1 115200 8N1)", "Digite AT, ATZ, ATI ou AT+CSQ + Enter."};
static int g_ht_cnt = 2;
static bool g_nm_wb[24][44]; /* real drawable whiteboard */
static bool g_nm_call = false;

/* 11. System Tools */
static char g_fast_msg[56] = "Nenhum assistente executado.";
static char g_bak_msg[56] = "Ultimo backup: nenhum.";
static bool g_sec_fw = true, g_sec_av = true;
static char g_sec_msg[60] = "Central pronta. Clique Verificar OTA para checar.";
static uint8_t g_df_map[48];
static bool g_df_init = false, g_df_running = false;
static int g_df_pct = 38;
static uint32_t g_df_last_ms = 0;
static bool g_cm_chk[4] = {true, true, false, true};
static int g_cm_freed = 0;
static int g_cm_sel_char = 32;
static char g_sr_points[4][40] = {"Ponto inicial Aether-x86 v3.5", "Instalacao USB Mouse 2.5x"};
static int g_sr_pts = 2;
static char g_sr_pmsg[56] = "Selecione ou crie um ponto de restauracao.";
static int      g_tm_tab = 0; /* 0=Aplicativos, 1=Processos, 2=Desempenho */
static int      g_tm_sel_win = 0;
static int      g_tm_sel_proc = 0;
static uint32_t g_tm_last_ms = 0;
static char     g_tm_msg[64] = "Monitor em tempo real ativo (500ms).";
static char     g_ctl_msg[64] = "Alteracoes aplicadas diretamente nos drivers.";

/* 12. 3D Pinball Space Cadet (real physics!) */
static int g_pb_bx = 210, g_pb_by = 280, g_pb_vx = 3, g_pb_vy = -9;
static int g_pb_score = 0, g_pb_balls = 3;
static bool g_pb_launched = false, g_pb_over = false;
static bool g_pb_lflip = false, g_pb_rflip = false;
static int g_pb_flash[3] = {0, 0, 0};
static uint32_t g_pb_last_ms = 0;

static void pb_reset_ball(void) {
    g_pb_bx = 210; g_pb_by = 290; g_pb_vx = -2; g_pb_vy = 0;
    g_pb_launched = false;
}

/* 13. Playable Card Games */
/* Solitaire */
static uint8_t g_sol_col[7][12];
static int g_sol_cnt[7];
static int g_sol_face[7]; /* first face-up index */
static uint8_t g_sol_stock[24];
static int g_sol_st_cnt = 0, g_sol_st_pos = -1;
static uint8_t g_sol_fnd[4]; /* top rank per suit */
static int g_sol_sel_col = -1; /* -1 none, 7 = waste */
static bool g_sol_init = false;
static int g_sol_moves = 0;

static void sol_new(void) {
    uint8_t deck[52];
    int n = 0;
    for (int s = 0; s < 4; s++)
        for (int r = 1; r <= 13; r++)
            deck[n++] = (uint8_t)((s << 4) | r);
    for (int i = 51; i > 0; i--) {
        int j = (int)(xrand() % (uint32_t)(i + 1));
        uint8_t tmp = deck[i]; deck[i] = deck[j]; deck[j] = tmp;
    }
    int p = 0;
    for (int c = 0; c < 7; c++) {
        g_sol_cnt[c] = c + 1;
        g_sol_face[c] = c;
        for (int r = 0; r <= c; r++) g_sol_col[c][r] = deck[p++];
    }
    g_sol_st_cnt = 24;
    for (int i = 0; i < 24; i++) g_sol_stock[i] = deck[p++];
    g_sol_st_pos = -1;
    for (int i = 0; i < 4; i++) g_sol_fnd[i] = 0;
    g_sol_sel_col = -1;
    g_sol_moves = 0;
    g_sol_init = true;
}

/* FreeCell */
static uint8_t g_fc_col[8][10];
static int g_fc_cnt[8];
static uint8_t g_fc_free[4];
static uint8_t g_fc_fnd[4];
static int g_fc_sel = -1; /* 0..7 col, 8..11 free */
static bool g_fc_init = false;

static void fc_new(void) {
    uint8_t deck[52];
    int n = 0;
    for (int s = 0; s < 4; s++)
        for (int r = 1; r <= 13; r++)
            deck[n++] = (uint8_t)((s << 4) | r);
    for (int i = 51; i > 0; i--) {
        int j = (int)(xrand() % (uint32_t)(i + 1));
        uint8_t tmp = deck[i]; deck[i] = deck[j]; deck[j] = tmp;
    }
    for (int c = 0; c < 8; c++) g_fc_cnt[c] = 0;
    for (int i = 0; i < 52; i++) {
        int c = i % 8;
        g_fc_col[c][g_fc_cnt[c]++] = deck[i];
    }
    for (int i = 0; i < 4; i++) { g_fc_free[i] = 0; g_fc_fnd[i] = 0; }
    g_fc_sel = -1;
    g_fc_init = true;
}

/* Hearts */
static uint8_t g_ht_hand[13];
static int g_ht_hcnt = 0, g_ht_pts = 0, g_ht_cpu[3] = {0, 0, 0};
static uint8_t g_ht_trick[4] = {0, 0, 0, 0};
static char g_ht_msg[52] = "Clique em uma carta para jogar a vaza!";
static bool g_ht_init = false;

static void ht_new(void) {
    uint8_t deck[52];
    int n = 0;
    for (int s = 0; s < 4; s++)
        for (int r = 1; r <= 13; r++)
            deck[n++] = (uint8_t)((s << 4) | r);
    for (int i = 51; i > 0; i--) {
        int j = (int)(xrand() % (uint32_t)(i + 1));
        uint8_t tmp = deck[i]; deck[i] = deck[j]; deck[j] = tmp;
    }
    g_ht_hcnt = 13;
    for (int i = 0; i < 13; i++) g_ht_hand[i] = deck[i];
    for (int i = 0; i < 4; i++) g_ht_trick[i] = 0;
    g_ht_pts = 0; g_ht_cpu[0] = g_ht_cpu[1] = g_ht_cpu[2] = 0;
    k_strcpy(g_ht_msg, "Clique em uma carta para jogar a vaza!");
    g_ht_init = true;
}

/* Spider */
static uint8_t g_sp_col[8][10];
static int g_sp_cnt[8];
static int g_sp_sel = -1, g_sp_score = 500, g_sp_deals = 3;
static bool g_sp_init = false;

static void sp_new(void) {
    for (int c = 0; c < 8; c++) {
        g_sp_cnt[c] = 4;
        for (int r = 0; r < 4; r++) {
            g_sp_col[c][r] = (uint8_t)((0 << 4) | (1 + (int)(xrand() % 13U)));
        }
    }
    g_sp_sel = -1; g_sp_score = 500; g_sp_deals = 3;
    g_sp_init = true;
}

/* ========================================================================== */
/* Drawing                                                                    */
/* ========================================================================== */
void xp_app_draw(win_app_t app, int cx, int cy, int cw, int ch) {
    gfx_fill_rect(cx, cy, cw, ch, RGB(241, 245, 249));

    switch (app) {
        case WIN_OUTLOOK: {
            mail_ensure_init();
            draw_panel(cx + 8, cy + 8, cw - 16, 32, RGB(226, 232, 240), RGB(148, 163, 184));
            draw_btn(cx + 14, cy + 12, 92, 24, "Novo Email", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 112, cy + 12, 108, 24, "Enviar/Receb", RGB(255, 255, 255), RGB(15, 23, 42));
            draw_btn(cx + 226, cy + 12, 76, 24, "Excluir", RGB(254, 226, 226), RGB(153, 27, 27));
            draw_btn(cx + 308, cy + 12, 86, 24, "Contatos", RGB(255, 255, 255), RGB(15, 23, 42));
            gfx_draw_text(cx + 404, cy + 17, g_mail_stat, RGB(30, 64, 175));

            draw_panel(cx + 8, cy + 46, 126, ch - 56, RGB(255, 255, 255), RGB(148, 163, 184));
            static const char *fnames[4] = {"Entrada", "Saida", "Enviados", "Excluidos"};
            for (int f = 0; f < 4; f++) {
                int fy = cy + 54 + f * 28;
                if (g_mail_folder == f) gfx_fill_rect(cx + 10, fy, 122, 24, RGB(219, 234, 254));
                gfx_draw_text(cx + 18, fy + 5, fnames[f], RGB(15, 23, 42));
            }

            if (g_mail_compose) {
                draw_panel(cx + 142, cy + 46, cw - 150, ch - 56, RGB(255, 255, 255), RGB(148, 163, 184));
                gfx_draw_text_bold(cx + 152, cy + 56, "Compor Nova Mensagem", RGB(30, 58, 138));
                gfx_draw_text(cx + 152, cy + 84, "Para:", RGB(51, 65, 85));
                draw_panel(cx + 216, cy + 80, cw - 236, 22, g_mail_focus == 0 ? RGB(239, 246, 255) : RGB(248, 250, 252), RGB(100, 116, 139));
                gfx_draw_text(cx + 222, cy + 84, g_mail_to, RGB(15, 23, 42));
                gfx_draw_text(cx + 152, cy + 114, "Assunto:", RGB(51, 65, 85));
                draw_panel(cx + 216, cy + 110, cw - 236, 22, g_mail_focus == 1 ? RGB(239, 246, 255) : RGB(248, 250, 252), RGB(100, 116, 139));
                gfx_draw_text(cx + 222, cy + 114, g_mail_subj, RGB(15, 23, 42));
                gfx_draw_text(cx + 152, cy + 144, "Texto:", RGB(51, 65, 85));
                draw_panel(cx + 152, cy + 162, cw - 172, 110, g_mail_focus == 2 ? RGB(239, 246, 255) : RGB(248, 250, 252), RGB(100, 116, 139));
                gfx_draw_text(cx + 158, cy + 170, g_mail_body, RGB(15, 23, 42));
                draw_btn(cx + 152, cy + 286, 100, 26, "Enviar", RGB(22, 163, 74), RGB(255, 255, 255));
                draw_btn(cx + 260, cy + 286, 92, 26, "Cancelar", RGB(226, 232, 240), RGB(15, 23, 42));
            } else {
                draw_panel(cx + 142, cy + 46, cw - 150, 140, RGB(255, 255, 255), RGB(148, 163, 184));
                int row = 0, sel_idx = -1;
                for (int i = 0; i < 10; i++) {
                    if (!g_mails[i].used || g_mails[i].folder != g_mail_folder) continue;
                    int ry = cy + 52 + row * 24;
                    if (row == g_mail_sel) { gfx_fill_rect(cx + 144, ry, cw - 154, 22, RGB(219, 234, 254)); sel_idx = i; }
                    gfx_draw_text(cx + 150, ry + 4, g_mails[i].from, RGB(15, 23, 42));
                    gfx_draw_text(cx + 318, ry + 4, g_mails[i].subj, RGB(30, 64, 175));
                    row++;
                }
                if (row == 0) gfx_draw_text(cx + 154, cy + 68, "(Pasta vazia)", RGB(100, 116, 139));
                draw_panel(cx + 142, cy + 194, cw - 150, ch - 204, RGB(255, 255, 255), RGB(148, 163, 184));
                if (sel_idx >= 0) {
                    gfx_draw_text_bold(cx + 152, cy + 206, g_mails[sel_idx].subj, RGB(15, 23, 42));
                    gfx_draw_text(cx + 152, cy + 228, g_mails[sel_idx].from, RGB(71, 85, 105));
                    gfx_draw_text(cx + 152, cy + 256, g_mails[sel_idx].body, RGB(30, 41, 59));
                }
            }
            break;
        }
        case WIN_WMP: {
            gfx_fill_rect(cx, cy, cw, ch, RGB(15, 23, 42));
            gfx_fill_rect(cx + 14, cy + 14, cw - 28, 130, RGB(2, 6, 23));
            gfx_rect(cx + 14, cy + 14, cw - 28, 130, RGB(56, 189, 248));
            for (int i = 0; i < 22; i++) {
                int bh = g_wmp_playing ? (18 + (int)((timer_get_ticks() * (uint32_t)(i + 3) + (uint32_t)(i * 19)) % 88U)) : 12;
                gfx_fill_rect(cx + 30 + i * 20, cy + 134 - bh, 14, bh, g_wmp_playing ? RGB(34, 197, 94) : RGB(71, 85, 105));
            }
            gfx_draw_text_bold(cx + 18, cy + 154, g_wmp_tracks[g_wmp_track], RGB(224, 242, 254));
            gfx_fill_rect(cx + 18, cy + 180, cw - 36, 10, RGB(51, 65, 85));
            gfx_fill_rect(cx + 18, cy + 180, ((cw - 36) * g_wmp_pos) / 100, 10, RGB(56, 189, 248));
            draw_btn(cx + 18, cy + 204, 68, 28, "<<Ant", RGB(30, 41, 59), RGB(255, 255, 255));
            draw_btn(cx + 92, cy + 204, 84, 28, g_wmp_playing ? "Pausar" : "Tocar", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 182, cy + 204, 64, 28, "Parar", RGB(71, 85, 105), RGB(255, 255, 255));
            draw_btn(cx + 252, cy + 204, 68, 28, "Prox>>", RGB(30, 41, 59), RGB(255, 255, 255));
            draw_btn(cx + 326, cy + 204, 72, 28, "Testar", RGB(22, 163, 74), RGB(255, 255, 255));
            draw_btn(cx + 404, cy + 204, 78, 28, hda_get_mode_name(), RGB(14, 116, 144), RGB(255, 255, 255));
            for (int i = 0; i < 4; i++) {
                int py = cy + 244 + i * 20;
                if (i == g_wmp_track) gfx_fill_rect(cx + 18, py, cw - 36, 19, RGB(30, 58, 138));
                gfx_draw_text(cx + 24, py + 3, g_wmp_tracks[i], i == g_wmp_track ? RGB(255, 255, 255) : RGB(148, 163, 184));
            }
            gfx_fill_rect(cx + 18, cy + 332, cw - 36, 22, RGB(2, 6, 23));
            gfx_draw_text(cx + 24, cy + 336, hda_get_status(), hda_is_running() ? RGB(74, 222, 128) : RGB(250, 204, 21));
            break;
        }
        case WIN_MSN: {
            draw_panel(cx + 8, cy + 8, 136, ch - 16, RGB(255, 255, 255), RGB(148, 163, 184));
            static const char *ct[3] = {"Suporte OTA", "Pedro Mobile", "Grupo C700"};
            for (int i = 0; i < 3; i++) {
                int ry = cy + 16 + i * 34;
                if (i == g_msn_contact) gfx_fill_rect(cx + 10, ry, 132, 30, RGB(219, 234, 254));
                gfx_fill_circle(cx + 22, ry + 14, 5, RGB(34, 197, 94));
                gfx_draw_text(cx + 34, ry + 7, ct[i], RGB(15, 23, 42));
            }
            draw_panel(cx + 152, cy + 8, cw - 160, ch - 60, RGB(255, 255, 255), RGB(148, 163, 184));
            for (int i = 0; i < g_msn_cnt; i++) {
                gfx_draw_text(cx + 160, cy + 18 + i * 28, g_msn_log[i], RGB(30, 41, 59));
            }
            draw_panel(cx + 152, cy + ch - 44, cw - 246, 30, RGB(255, 255, 255), RGB(37, 99, 235));
            gfx_draw_text(cx + 158, cy + ch - 36, g_msn_input, RGB(15, 23, 42));
            draw_btn(cx + cw - 86, cy + ch - 44, 78, 30, "Enviar", RGB(22, 163, 74), RGB(255, 255, 255));
            break;
        }
        case WIN_MOVIEMAKER: {
            draw_panel(cx + 12, cy + 12, 220, 170, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text_bold(cx + 20, cy + 20, "Clipes do Projeto", RGB(15, 23, 42));
            for (int i = 0; i < 3; i++) {
                int ry = cy + 48 + i * 36;
                if (i == g_mm_clip) gfx_fill_rect(cx + 16, ry, 212, 30, RGB(219, 234, 254));
                gfx_draw_text(cx + 24, ry + 8, g_mm_clips[i], RGB(30, 58, 138));
            }
            gfx_fill_rect(cx + 244, cy + 12, cw - 256, 170, RGB(15, 23, 42));
            gfx_draw_text_bold(cx + 260, cy + 78, g_mm_clips[g_mm_clip], RGB(56, 189, 248));
            gfx_fill_rect(cx + 260 + g_mm_pos * 2, cy + 120, 24, 24, RGB(234, 179, 8));
            draw_btn(cx + 244, cy + 190, 96, 28, g_mm_playing ? "Pausar" : "Reproduzir", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 348, cy + 190, 82, 28, "Parar", RGB(226, 232, 240), RGB(15, 23, 42));
            draw_panel(cx + 12, cy + 232, cw - 24, 88, RGB(226, 232, 240), RGB(148, 163, 184));
            for (int i = 0; i < 3; i++) {
                int bx = cx + 20 + i * 184;
                gfx_fill_rect(bx, cy + 248, 174, 48, i == g_mm_clip ? RGB(37, 99, 235) : RGB(100, 116, 139));
                gfx_draw_text(bx + 8, cy + 264, g_mm_clips[i], RGB(255, 255, 255));
            }
            int phx = cx + 20 + (g_mm_clip * 184) + (g_mm_pos * 170) / 100;
            gfx_fill_rect(phx, cy + 236, 3, 80, RGB(220, 38, 38));
            break;
        }
        case WIN_REMOTE_ASSIST: {
            gfx_draw_text_bold(cx + 20, cy + 18, "Assistencia Remota (Compaq C700)", RGB(30, 58, 138));
            gfx_draw_text(cx + 20, cy + 48, "Permita que um tecnico acesse esta sessao.", RGB(51, 65, 85));
            draw_btn(cx + 20, cy + 84, 180, 32, g_ra_invite ? "Cancelar Convite" : "Criar Convite", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 210, cy + 84, 180, 32, "Testar Porta 3389", RGB(22, 163, 74), RGB(255, 255, 255));
            draw_panel(cx + 20, cy + 134, cw - 40, 100, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text_bold(cx + 32, cy + 150, g_ra_invite ? "CODIGO: AETH-7350-C700" : "Sem convite ativo", RGB(15, 23, 42));
            gfx_draw_text(cx + 32, cy + 182, g_ra_status, RGB(30, 64, 175));
            break;
        }
        case WIN_TOUR: {
            static const char *tt[4] = {
                "1/4: AetherChrome v3.5 com Abas",
                "2/4: HTTPS / TLS 1.2 Nativo",
                "3/4: Atualizador Persistente USB/HDD",
                "4/4: 43 Apps XP Interativos + Pinball"
            };
            static const char *tb[4] = {
                "Ate 5 abas simultaneas, Omnibox e favoritos.",
                "X25519 + AES-128-GCM + SHA-256 sem bibliotecas.",
                "Grava kernel direto no pendrive via BIOS INT 13h.",
                "WordPad, cmd.exe, NetMeeting, Cartas e Pinball real."
            };
            gfx_fill_grad_v(cx, cy, cw, 64, RGB(29, 78, 216), RGB(37, 99, 235));
            gfx_draw_text_bold(cx + 24, cy + 24, tt[g_tour_slide], RGB(255, 255, 255));
            draw_panel(cx + 24, cy + 88, cw - 48, 160, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text(cx + 42, cy + 132, tb[g_tour_slide], RGB(30, 41, 59));
            draw_btn(cx + 24, cy + ch - 46, 110, 30, "< Anterior", RGB(226, 232, 240), RGB(15, 23, 42));
            draw_btn(cx + cw - 134, cy + ch - 46, 110, 30, g_tour_slide == 3 ? "Reiniciar" : "Proximo >", RGB(37, 99, 235), RGB(255, 255, 255));
            break;
        }
        case WIN_WORDPAD: {
            draw_panel(cx + 8, cy + 8, cw - 16, 34, RGB(226, 232, 240), RGB(148, 163, 184));
            draw_btn(cx + 14, cy + 13, 30, 24, "B", g_wp_bold ? RGB(37, 99, 235) : RGB(255, 255, 255), g_wp_bold ? RGB(255, 255, 255) : RGB(15, 23, 42));
            draw_btn(cx + 48, cy + 13, 30, 24, "I", g_wp_italic ? RGB(37, 99, 235) : RGB(255, 255, 255), g_wp_italic ? RGB(255, 255, 255) : RGB(15, 23, 42));
            draw_btn(cx + 82, cy + 13, 30, 24, "U", g_wp_under ? RGB(37, 99, 235) : RGB(255, 255, 255), g_wp_under ? RGB(255, 255, 255) : RGB(15, 23, 42));
            draw_btn(cx + 122, cy + 13, 30, 24, "E", g_wp_align == 0 ? RGB(147, 197, 253) : RGB(255, 255, 255), RGB(15, 23, 42));
            draw_btn(cx + 156, cy + 13, 30, 24, "C", g_wp_align == 1 ? RGB(147, 197, 253) : RGB(255, 255, 255), RGB(15, 23, 42));
            draw_btn(cx + 190, cy + 13, 30, 24, "D", g_wp_align == 2 ? RGB(147, 197, 253) : RGB(255, 255, 255), RGB(15, 23, 42));
            draw_btn(cx + 232, cy + 13, 86, 24, "Salvar", RGB(22, 163, 74), RGB(255, 255, 255));
            draw_btn(cx + 324, cy + 13, 76, 24, "Limpar", RGB(254, 226, 226), RGB(153, 27, 27));
            draw_panel(cx + 12, cy + 50, cw - 24, ch - 84, RGB(255, 255, 255), RGB(100, 116, 139));
            /* Render wrapped lines with live style */
            int ly = cy + 62;
            const char *p = g_wp_buf;
            while (*p && ly < cy + ch - 46) {
                char ln[68]; int li = 0;
                while (*p && *p != '\n' && li < 62) ln[li++] = *p++;
                ln[li] = '\0';
                if (*p == '\n') p++;
                int lx = cx + 22;
                if (g_wp_align == 1) lx = cx + (cw - li * 8) / 2;
                else if (g_wp_align == 2) lx = cx + cw - 24 - li * 8;
                uint32_t fg = g_wp_italic ? RGB(30, 64, 175) : RGB(15, 23, 42);
                if (g_wp_bold) gfx_draw_text_bold(lx, ly, ln, fg);
                else gfx_draw_text(lx, ly, ln, fg);
                if (g_wp_under && li > 0) gfx_fill_rect(lx, ly + 15, li * 8, 1, fg);
                ly += 19;
            }
            gfx_draw_text(cx + 14, cy + ch - 24, g_wp_stat, RGB(71, 85, 105));
            break;
        }
        case WIN_ADDRESSBOOK: {
            draw_btn(cx + 12, cy + 10, 96, 26, "+ Novo", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 116, cy + 10, 96, 26, "Excluir", RGB(254, 226, 226), RGB(153, 27, 27));
            draw_panel(cx + 12, cy + 44, cw - 24, ch - 56, RGB(255, 255, 255), RGB(148, 163, 184));
            for (int i = 0; i < g_ab_cnt; i++) {
                int ry = cy + 52 + i * 28;
                if (i == g_ab_sel) gfx_fill_rect(cx + 14, ry, cw - 28, 24, RGB(219, 234, 254));
                gfx_draw_text_bold(cx + 22, ry + 5, g_ab_names[i], RGB(15, 23, 42));
                gfx_draw_text(cx + 230, ry + 5, g_ab_mails[i], RGB(30, 64, 175));
            }
            break;
        }
        case WIN_CMD: {
            if (!g_cmd_init) {
                g_cmd_init = true;
                cmd_push("Aether-x86 Terminal [Versao " AETHER_VERSION_STR "]");
                cmd_push("Digite 'help' ou clique nos atalhos acima (FAT32 + Kernel).");
            }
            gfx_fill_rect(cx, cy, cw, ch, RGB(12, 16, 22));
            draw_panel(cx + 6, cy + 6, cw - 12, 30, RGB(24, 32, 46), RGB(51, 65, 85));
            static const char *qcmds[7] = {"ls", "pwd", "ps", "mem", "disks", "ipconfig", "cls"};
            for (int i = 0; i < 7; i++) {
                draw_btn(cx + 12 + i * 82, cy + 10, 76, 22, qcmds[i], RGB(30, 58, 138), RGB(224, 242, 254));
            }
            for (int i = 0; i < g_cmd_lines; i++) {
                gfx_draw_text(cx + 10, cy + 44 + i * 18, g_cmd_out[i], RGB(226, 232, 240));
            }
            draw_panel(cx + 6, cy + ch - 34, cw - 12, 28, RGB(20, 26, 36), RGB(37, 99, 235));
            char line[88];
            k_strcpy(line, fat32_is_mounted() ? "FAT32:" : "RAM:");
            k_strncpy(line + k_strlen(line), fat32_is_mounted() ? fat32_getcwd() : "/", 14);
            k_strcat(line, "> ");
            k_strncpy(line + k_strlen(line), g_cmd_in, 56);
            k_strcat(line, "_");
            gfx_draw_text_bold(cx + 12, cy + ch - 27, line, RGB(74, 222, 128));
            break;
        }
        case WIN_SYNC: {
            gfx_draw_text_bold(cx + 18, cy + 18, "Sincronizacao de Arquivos Offline", RGB(30, 58, 138));
            draw_panel(cx + 18, cy + 52, cw - 36, 120, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text(cx + 30, cy + 68, "Itens monitorados: RAMFS + OTA.CFG + Favoritos", RGB(15, 23, 42));
            gfx_draw_text(cx + 30, cy + 102, g_sync_msg, RGB(22, 101, 52));
            draw_btn(cx + 18, cy + 190, 170, 32, "Sincronizar Tudo", RGB(37, 99, 235), RGB(255, 255, 255));
            break;
        }
        case WIN_VOLUME: {
            static const char *vl[4] = {"Geral", "Wave", "Mic", "CD"};
            for (int i = 0; i < 4; i++) {
                int bx = cx + 28 + i * 98;
                gfx_draw_text_bold(bx + 12, cy + 14, vl[i], RGB(15, 23, 42));
                gfx_fill_rect(bx + 32, cy + 44, 6, 140, RGB(148, 163, 184));
                int sy = cy + 44 + ((100 - g_vol[i]) * 130) / 100;
                gfx_fill_rect(bx + 16, sy, 38, 12, g_mute[i] ? RGB(220, 38, 38) : RGB(37, 99, 235));
                draw_btn(bx + 4, cy + 198, 66, 26, g_mute[i] ? "MUDO" : "Som OK", g_mute[i] ? RGB(254, 226, 226) : RGB(220, 252, 231), RGB(15, 23, 42));
            }
            gfx_draw_text(cx + 16, cy + 244, hda_get_status(), hda_is_running() ? RGB(22, 163, 74) : RGB(180, 83, 9));
            break;
        }
        case WIN_SOUNDREC: {
            draw_panel(cx + 16, cy + 16, cw - 32, 74, RGB(15, 23, 42), RGB(51, 65, 85));
            for (int i = 0; i < 36; i++) {
                int wh = (g_sr_mode != 0) ? (4 + (int)((timer_get_ticks() * (uint32_t)(i + 2)) % 46U)) : 2;
                gfx_fill_rect(cx + 28 + i * 10, cy + 53 - wh / 2, 4, wh, g_sr_mode == 1 ? RGB(239, 68, 68) : RGB(34, 197, 94));
            }
            char tb[32], sb[12];
            k_utoa((uint32_t)g_sr_sec, sb, 10);
            k_strcpy(tb, "Tempo: "); k_strcat(tb, sb); k_strcat(tb, " / 60 seg");
            gfx_draw_text_bold(cx + 16, cy + 104, tb, RGB(15, 23, 42));
            draw_btn(cx + 16, cy + 136, 86, 30, "Gravar", RGB(220, 38, 38), RGB(255, 255, 255));
            draw_btn(cx + 110, cy + 136, 86, 30, "Tocar", RGB(22, 163, 74), RGB(255, 255, 255));
            draw_btn(cx + 204, cy + 136, 86, 30, "Parar", RGB(71, 85, 105), RGB(255, 255, 255));
            draw_btn(cx + 298, cy + 136, 86, 30, "Zerar", RGB(226, 232, 240), RGB(15, 23, 42));
            break;
        }
        case WIN_MAGNIFIER: {
            mouse_state_t ms; mouse_peek_state(&ms);
            char pos[48], b[12];
            k_strcpy(pos, "Cursor: X="); k_utoa((uint32_t)ms.x, b, 10); k_strcat(pos, b);
            k_strcat(pos, " Y="); k_utoa((uint32_t)ms.y, b, 10); k_strcat(pos, b);
            draw_panel(cx + 14, cy + 14, cw - 28, 120, RGB(15, 23, 42), RGB(56, 189, 248));
            gfx_draw_text_bold(cx + 28, cy + 48, g_mag_zoom == 4 ? "ZOOM 4x ATIVO" : "ZOOM 2x ATIVO", RGB(56, 189, 248));
            gfx_draw_text(cx + 28, cy + 84, pos, RGB(255, 255, 255));
            draw_btn(cx + 14, cy + 152, 110, 30, "Zoom 2x", g_mag_zoom == 2 ? RGB(37, 99, 235) : RGB(226, 232, 240), g_mag_zoom == 2 ? RGB(255, 255, 255) : RGB(15, 23, 42));
            draw_btn(cx + 134, cy + 152, 110, 30, "Zoom 4x", g_mag_zoom == 4 ? RGB(37, 99, 235) : RGB(226, 232, 240), g_mag_zoom == 4 ? RGB(255, 255, 255) : RGB(15, 23, 42));
            draw_btn(cx + 254, cy + 152, 126, 30, g_mag_follow ? "Seguir: ON" : "Seguir: OFF", RGB(22, 163, 74), RGB(255, 255, 255));
            break;
        }
        case WIN_ACC_WIZARD: {
            static const char *al[4] = {"Alto contraste", "Mouse acelerado 2.5x", "Alertas visuais", "Teclas de aderencia"};
            for (int i = 0; i < 4; i++) {
                int ry = cy + 24 + i * 38;
                draw_panel(cx + 24, ry, 20, 20, g_acc_chk[i] ? RGB(37, 99, 235) : RGB(255, 255, 255), RGB(71, 85, 105));
                if (g_acc_chk[i]) gfx_draw_text_bold(cx + 29, ry + 2, "X", RGB(255, 255, 255));
                gfx_draw_text(cx + 56, ry + 3, al[i], RGB(15, 23, 42));
            }
            draw_btn(cx + 24, cy + 190, 140, 30, "Aplicar Config", RGB(37, 99, 235), RGB(255, 255, 255));
            gfx_draw_text(cx + 24, cy + 236, g_acc_msg, RGB(22, 101, 52));
            break;
        }
        case WIN_UTIL_MGR: {
            gfx_draw_text_bold(cx + 20, cy + 18, "Gerenciador de Utilitarios (Acessibilidade)", RGB(15, 23, 42));
            draw_btn(cx + 20, cy + 60, cw - 40, 38, "Abrir Narrador", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 20, cy + 110, cw - 40, 38, "Abrir Ampliador (Lupa)", RGB(14, 116, 144), RGB(255, 255, 255));
            draw_btn(cx + 20, cy + 160, cw - 40, 38, "Abrir Teclado Virtual (OSK)", RGB(22, 163, 74), RGB(255, 255, 255));
            break;
        }
        case WIN_NARRATOR: {
            draw_panel(cx + 16, cy + 16, cw - 32, 110, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text_bold(cx + 26, cy + 32, "Leitura ativa:", RGB(30, 58, 138));
            gfx_draw_text(cx + 26, cy + 66, g_nar_msgs[g_nar_idx], RGB(15, 23, 42));
            draw_btn(cx + 16, cy + 144, 180, 32, "Ler Proximo Item", RGB(37, 99, 235), RGB(255, 255, 255));
            break;
        }
        case WIN_OSK: {
            draw_panel(cx + 12, cy + 10, cw - 120, 32, RGB(255, 255, 255), RGB(37, 99, 235));
            gfx_draw_text_bold(cx + 20, cy + 18, g_osk_buf[0] ? g_osk_buf : "Clique nas teclas abaixo...", RGB(15, 23, 42));
            draw_btn(cx + cw - 100, cy + 10, 88, 32, "Copiar", RGB(22, 163, 74), RGB(255, 255, 255));
            static const char *rows[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
            for (int r = 0; r < 3; r++) {
                int len = (int)k_strlen(rows[r]);
                int ox = cx + 28 + r * 20;
                for (int c = 0; c < len; c++) {
                    char k[2] = {rows[r][c], 0};
                    draw_btn(ox + c * 52, cy + 56 + r * 44, 46, 36, k, RGB(255, 255, 255), RGB(15, 23, 42));
                }
            }
            draw_btn(cx + 68, cy + 188, 280, 36, "ESPACO", RGB(255, 255, 255), RGB(15, 23, 42));
            draw_btn(cx + 358, cy + 188, 120, 36, "APAGAR", RGB(254, 226, 226), RGB(153, 27, 27));
            break;
        }
        case WIN_NET_WIZARD: {
            const net_config_t *nc = net_get_config();
            gfx_draw_text_bold(cx + 18, cy + 16, "Assistente de Configuracao de Rede", RGB(30, 58, 138));
            draw_panel(cx + 18, cy + 48, cw - 36, 78, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text(cx + 28, cy + 62, nc->nic_present ? nc->nic_name : "Nenhuma placa detectada", RGB(15, 23, 42));
            gfx_draw_text(cx + 28, cy + 88, net_link_up() ? "Link: CONECTADO" : "Link: DESCONECTADO", net_link_up() ? RGB(22, 163, 74) : RGB(220, 38, 38));
            draw_btn(cx + 18, cy + 144, 200, 32, "Renovar DHCP (RJ-45)", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 228, cy + 144, 220, 32, "Conectar USB Android", RGB(22, 163, 74), RGB(255, 255, 255));
            gfx_draw_text(cx + 18, cy + 196, g_nw_msg, RGB(30, 64, 175));
            break;
        }
        case WIN_CONN_WIZARD: {
            static const char *opts[3] = {"Banda Larga (Ethernet/DHCP)", "Tethering USB Android", "Discada / Dial-up (Modem)"};
            for (int i = 0; i < 3; i++) {
                int ry = cy + 28 + i * 38;
                gfx_fill_circle(cx + 30, ry + 10, 8, RGB(255, 255, 255));
                if (g_cw_opt == i) gfx_fill_circle(cx + 30, ry + 10, 4, RGB(37, 99, 235));
                gfx_draw_text(cx + 48, ry + 3, opts[i], RGB(15, 23, 42));
            }
            draw_btn(cx + 24, cy + 160, 150, 30, "Avancar / Conectar", RGB(37, 99, 235), RGB(255, 255, 255));
            gfx_draw_text(cx + 24, cy + 206, g_cw_msg, RGB(30, 64, 175));
            break;
        }
        case WIN_RDP: {
            gfx_draw_text_bold(cx + 20, cy + 18, "Conexao de Area de Trabalho Remota (RDP)", RGB(30, 58, 138));
            gfx_draw_text(cx + 20, cy + 54, "Computador (IP ou host):", RGB(51, 65, 85));
            draw_panel(cx + 20, cy + 78, cw - 40, 28, g_rdp_edit ? RGB(239, 246, 255) : RGB(255, 255, 255), RGB(37, 99, 235));
            gfx_draw_text_bold(cx + 28, cy + 84, g_rdp_host, RGB(15, 23, 42));
            draw_btn(cx + 20, cy + 122, 180, 32, "Conectar (Porta 3389)", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_panel(cx + 20, cy + 170, cw - 40, 56, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text(cx + 30, cy + 190, g_rdp_msg, RGB(30, 64, 175));
            break;
        }
        case WIN_HYPERTERM: {
            draw_btn(cx + 12, cy + 10, 90, 26, g_ht_conn ? "Desligar" : "Chamar", g_ht_conn ? RGB(220, 38, 38) : RGB(22, 163, 74), RGB(255, 255, 255));
            draw_panel(cx + 12, cy + 44, cw - 24, 180, RGB(12, 12, 12), RGB(71, 85, 105));
            for (int i = 0; i < g_ht_cnt; i++) {
                gfx_draw_text(cx + 20, cy + 54 + i * 24, g_ht_log[i], RGB(34, 197, 94));
            }
            draw_panel(cx + 12, cy + 234, cw - 120, 30, RGB(255, 255, 255), RGB(37, 99, 235));
            gfx_draw_text(cx + 20, cy + 242, g_ht_in, RGB(15, 23, 42));
            draw_btn(cx + cw - 100, cy + 234, 88, 30, "Enviar AT", RGB(37, 99, 235), RGB(255, 255, 255));
            break;
        }
        case WIN_NETMEETING: {
            draw_btn(cx + 12, cy + 10, 120, 26, g_nm_call ? "Encerrar" : "Iniciar Chamada", g_nm_call ? RGB(220, 38, 38) : RGB(22, 163, 74), RGB(255, 255, 255));
            draw_btn(cx + 140, cy + 10, 110, 26, "Limpar Quadro", RGB(226, 232, 240), RGB(15, 23, 42));
            gfx_draw_text(cx + 266, cy + 16, g_nm_call ? "EM CHAMADA (Desenhe abaixo)" : "Quadro branco interativo (arraste o mouse)", RGB(30, 58, 138));
            int wx = cx + 16, wy = cy + 48;
            draw_panel(wx, wy, 440, 240, RGB(255, 255, 255), RGB(71, 85, 105));
            for (int r = 0; r < 24; r++) {
                for (int c = 0; c < 44; c++) {
                    if (g_nm_wb[r][c]) gfx_fill_rect(wx + c * 10, wy + r * 10, 10, 10, RGB(37, 99, 235));
                }
            }
            break;
        }
        case WIN_FAST: {
            gfx_draw_text_bold(cx + 18, cy + 18, "Transferencia de Arquivos e Configuracoes", RGB(30, 58, 138));
            draw_btn(cx + 18, cy + 68, 200, 34, "Exportar Configs RAMFS", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 228, cy + 68, 200, 34, "Importar Padroes XP", RGB(22, 163, 74), RGB(255, 255, 255));
            gfx_draw_text(cx + 18, cy + 132, g_fast_msg, RGB(30, 41, 59));
            break;
        }
        case WIN_BACKUP: {
            gfx_draw_text_bold(cx + 18, cy + 18, "Backup do Sistema (RAMFS)", RGB(30, 58, 138));
            draw_btn(cx + 18, cy + 62, 190, 34, "Criar BACKUP.BAK", RGB(37, 99, 235), RGB(255, 255, 255));
            gfx_draw_text(cx + 18, cy + 122, g_bak_msg, RGB(22, 101, 52));
            break;
        }
        case WIN_SECURITY: {
            gfx_draw_text_bold(cx + 18, cy + 16, "Central de Seguranca (SP2 / v3.5)", RGB(15, 23, 42));
            draw_btn(cx + 18, cy + 54, 210, 34, g_sec_fw ? "Firewall: ATIVO" : "Firewall: DESATIV.", g_sec_fw ? RGB(22, 163, 74) : RGB(220, 38, 38), RGB(255, 255, 255));
            draw_btn(cx + 240, cy + 54, 210, 34, g_sec_av ? "Protecao: ATIVA" : "Protecao: OFF", g_sec_av ? RGB(22, 163, 74) : RGB(220, 38, 38), RGB(255, 255, 255));
            draw_btn(cx + 18, cy + 104, 210, 34, "Verificar OTA (HTTPS)", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_panel(cx + 18, cy + 158, cw - 36, 94, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text(cx + 28, cy + 174, g_sec_msg, RGB(30, 64, 175));
            gfx_draw_text(cx + 28, cy + 206, updater_get_disk_status_msg(), RGB(22, 101, 52));
            break;
        }
        case WIN_DEFRAG: {
            if (!g_df_init) {
                g_df_init = true;
                for (int i = 0; i < 48; i++) g_df_map[i] = (uint8_t)(i % 3 == 0 ? 1 : (i % 5 == 0 ? 2 : 0));
            }
            gfx_draw_text_bold(cx + 18, cy + 14, "Desfragmentador de Disco (C:)", RGB(15, 23, 42));
            for (int i = 0; i < 48; i++) {
                uint32_t col = g_df_map[i] == 1 ? RGB(37, 99, 235) : (g_df_map[i] == 2 ? RGB(220, 38, 38) : RGB(226, 232, 240));
                gfx_fill_rect(cx + 18 + (i % 16) * 30, cy + 48 + (i / 16) * 28, 26, 22, col);
            }
            char pb[32], nb[12];
            k_utoa((uint32_t)g_df_pct, nb, 10);
            k_strcpy(pb, "Progresso contiguo: "); k_strcat(pb, nb); k_strcat(pb, "%");
            gfx_draw_text(cx + 18, cy + 150, pb, RGB(30, 41, 59));
            draw_btn(cx + 18, cy + 184, 140, 32, "Analisar", RGB(226, 232, 240), RGB(15, 23, 42));
            draw_btn(cx + 170, cy + 184, 160, 32, "Desfragmentar", RGB(37, 99, 235), RGB(255, 255, 255));
            break;
        }
        case WIN_CLEANMGR: {
            static const char *cl[4] = {"Cache Internet (12 MB)", "Arquivos Temp (8 MB)", "Lixeira (24 MB)", "Logs Antigos (3 MB)"};
            for (int i = 0; i < 4; i++) {
                int ry = cy + 20 + i * 36;
                draw_panel(cx + 20, ry, 20, 20, g_cm_chk[i] ? RGB(37, 99, 235) : RGB(255, 255, 255), RGB(71, 85, 105));
                if (g_cm_chk[i]) gfx_draw_text_bold(cx + 25, ry + 2, "X", RGB(255, 255, 255));
                gfx_draw_text(cx + 50, ry + 3, cl[i], RGB(15, 23, 42));
            }
            draw_btn(cx + 20, cy + 178, 170, 32, "Limpar Selecionados", RGB(220, 38, 38), RGB(255, 255, 255));
            char fb[48], nb[12];
            k_utoa((uint32_t)g_cm_freed, nb, 10);
            k_strcpy(fb, "Espaco liberado: "); k_strcat(fb, nb); k_strcat(fb, " MB");
            gfx_draw_text_bold(cx + 20, cy + 228, fb, RGB(22, 101, 52));
            break;
        }
        case WIN_CHARMAP: {
            for (int r = 0; r < 6; r++) {
                for (int c = 0; c < 16; c++) {
                    int chcode = 32 + r * 16 + c;
                    if (chcode > 126) continue;
                    int x = cx + 14 + c * 28, y = cy + 14 + r * 28;
                    gfx_fill_rect(x, y, 26, 26, chcode == g_cm_sel_char ? RGB(219, 234, 254) : RGB(255, 255, 255));
                    gfx_rect(x, y, 26, 26, RGB(148, 163, 184));
                    char s[2] = {(char)chcode, 0};
                    gfx_draw_text_bold(x + 9, y + 6, s, RGB(15, 23, 42));
                }
            }
            draw_btn(cx + 14, cy + 200, 140, 30, "Copiar Caractere", RGB(37, 99, 235), RGB(255, 255, 255));
            char cb[48];
            k_strcpy(cb, "Area de transferencia: ");
            k_strcat(cb, g_clip);
            gfx_draw_text(cx + 168, cy + 208, cb, RGB(22, 101, 52));
            break;
        }
        case WIN_SYSRESTORE: {
            gfx_draw_text_bold(cx + 18, cy + 16, "Restauracao do Sistema", RGB(30, 58, 138));
            for (int i = 0; i < g_sr_pts; i++) {
                draw_panel(cx + 18, cy + 48 + i * 32, cw - 36, 26, RGB(255, 255, 255), RGB(148, 163, 184));
                gfx_draw_text(cx + 28, cy + 54 + i * 32, g_sr_points[i], RGB(15, 23, 42));
            }
            draw_btn(cx + 18, cy + 190, 180, 30, "Criar Novo Ponto", RGB(37, 99, 235), RGB(255, 255, 255));
            gfx_draw_text(cx + 18, cy + 236, g_sr_pmsg, RGB(22, 101, 52));
            break;
        }
        case WIN_TASKS: {
            static const char *tabs[3] = {"Aplicativos", "Processos", "Desempenho"};
            for (int t = 0; t < 3; t++) {
                bool act = (g_tm_tab == t);
                draw_btn(cx + 12 + t * 124, cy + 8, 118, 26, tabs[t],
                         act ? RGB(37, 99, 235) : RGB(226, 232, 240),
                         act ? RGB(255, 255, 255) : RGB(15, 23, 42));
            }
            draw_panel(cx + 12, cy + 40, cw - 24, ch - 86, RGB(255, 255, 255), RGB(148, 163, 184));

            if (g_tm_tab == 0) {
                gui_task_win_t wins[8];
                int wc = gui_list_open_wins(wins, 8);
                if (g_tm_sel_win >= wc) g_tm_sel_win = wc > 0 ? wc - 1 : 0;
                gfx_fill_rect(cx + 13, cy + 41, cw - 26, 22, RGB(241, 245, 249));
                gfx_draw_text_bold(cx + 22, cy + 44, "Janela / Aplicativo", RGB(30, 58, 138));
                gfx_draw_text_bold(cx + cw - 134, cy + 44, "Estado", RGB(30, 58, 138));
                for (int i = 0; i < wc; i++) {
                    int ry = cy + 68 + i * 24;
                    bool sel = (i == g_tm_sel_win);
                    if (sel) gfx_fill_rect(cx + 14, ry, cw - 28, 22, RGB(219, 234, 254));
                    gfx_draw_text(cx + 22, ry + 3, wins[i].title, RGB(15, 23, 42));
                    const char *st = wins[i].minimized ? "Minimizada" : (wins[i].active ? "Ativa (Foco)" : "Aberta");
                    uint32_t sc = wins[i].minimized ? RGB(100, 116, 139) : (wins[i].active ? RGB(22, 163, 74) : RGB(37, 99, 235));
                    gfx_draw_text_bold(cx + cw - 134, ry + 3, st, sc);
                }
                draw_btn(cx + 12,  cy + ch - 38, 130, 28, "Alternar p/", RGB(37, 99, 235), RGB(255, 255, 255));
                draw_btn(cx + 150, cy + ch - 38, 142, 28, "Finalizar Tarefa", RGB(220, 38, 38), RGB(255, 255, 255));
                draw_btn(cx + 300, cy + ch - 38, 132, 28, "Nova Tarefa...", RGB(226, 232, 240), RGB(15, 23, 42));
            } else if (g_tm_tab == 1) {
                int tc = sched_get_count();
                if (g_tm_sel_proc >= tc) g_tm_sel_proc = tc > 0 ? tc - 1 : 0;
                gfx_fill_rect(cx + 13, cy + 41, cw - 26, 22, RGB(241, 245, 249));
                gfx_draw_text_bold(cx + 20, cy + 44, "PID  Nome              Estado   Ticks   Pilha", RGB(30, 58, 138));
                int row = 0;
                for (int i = 0; i < tc && row < 9; i++) {
                    task_info_t ti;
                    if (!sched_get_info(i, &ti) || ti.state == TASK_UNUSED) continue;
                    int ry = cy + 68 + row * 23;
                    if (row == g_tm_sel_proc) gfx_fill_rect(cx + 14, ry, cw - 28, 21, RGB(219, 234, 254));
                    char ln[72], nb[16];
                    k_utoa((uint32_t)ti.pid, nb, 10);
                    k_strcpy(ln, nb);
                    while (k_strlen(ln) < 5) k_strcat(ln, " ");
                    k_strncpy(ln + 5, ti.name, 16);
                    while (k_strlen(ln) < 23) k_strcat(ln, " ");
                    const char *sn = ti.state == TASK_RUNNING ? "RUN  " : (ti.state == TASK_READY ? "READY" : (ti.state == TASK_SLEEPING ? "SLEEP" : "DEAD "));
                    k_strcat(ln, sn); k_strcat(ln, "   ");
                    k_utoa(ti.cpu_ticks, nb, 10); k_strcat(ln, nb);
                    while (k_strlen(ln) < 40) k_strcat(ln, " ");
                    k_strcat(ln, ti.stack_ok ? "OK" : "ERRO");
                    gfx_draw_text(cx + 20, ry + 3, ln, ti.stack_ok ? RGB(15, 23, 42) : RGB(220, 38, 38));
                    row++;
                }
                char sws[64], nb[16];
                k_utoa(sched_get_total_switches(), nb, 10);
                k_strcpy(sws, "Trocas de contexto: "); k_strcat(sws, nb);
                gfx_draw_text(cx + 14, cy + ch - 30, sws, RGB(30, 64, 175));
            } else {
                kheap_stats_t hs;
                kheap_get_stats(&hs);
                bool h_ok = kheap_check_integrity();
                uint32_t used_kb = hs.used_bytes / 1024U;
                uint32_t tot_kb = hs.total_bytes > 0 ? (hs.total_bytes / 1024U) : 1U;
                int pct = (int)((used_kb * 100U) / tot_kb);
                if (pct > 100) pct = 100;

                char ln[72], nb[16];
                gfx_draw_text_bold(cx + 22, cy + 50, "Memoria Heap do Kernel (kheap)", RGB(15, 23, 42));
                gfx_fill_rect(cx + 22, cy + 72, cw - 60, 20, RGB(226, 232, 240));
                gfx_fill_rect(cx + 22, cy + 72, ((cw - 60) * pct) / 100, 20, pct > 80 ? RGB(220, 38, 38) : RGB(22, 163, 74));
                gfx_rect(cx + 22, cy + 72, cw - 60, 20, RGB(100, 116, 139));
                k_strcpy(ln, "Uso: "); k_utoa(used_kb, nb, 10); k_strcat(ln, nb);
                k_strcat(ln, " / "); k_utoa(tot_kb, nb, 10); k_strcat(ln, " KB (");
                k_utoa((uint32_t)pct, nb, 10); k_strcat(ln, nb); k_strcat(ln, "%) | ");
                k_strcat(ln, h_ok ? "Integridade OK" : "CORROMPIDO");
                gfx_draw_text(cx + 22, cy + 100, ln, h_ok ? RGB(21, 128, 61) : RGB(220, 38, 38));

                k_strcpy(ln, "Paginacao 4KB: "); k_utoa(paging_get_mapped_pages(), nb, 10); k_strcat(ln, nb);
                k_strcat(ln, " paginas | Tabelas PT: "); k_utoa(paging_get_pt_used(), nb, 10); k_strcat(ln, nb);
                gfx_draw_text(cx + 22, cy + 132, ln, RGB(30, 41, 59));

                const cpu_info_t *ci = cpu_get_info();
                k_strcpy(ln, "RAM E820: "); k_utoa(ci->ram_usable_kb / 1024U, nb, 10); k_strcat(ln, nb);
                k_strcat(ln, " MB | Uptime: "); k_utoa(timer_get_seconds(), nb, 10); k_strcat(ln, "s");
                gfx_draw_text(cx + 22, cy + 158, ln, RGB(30, 41, 59));

                k_strcpy(ln, "CPU HLT Idle: "); k_utoa(power_get_hlt_count(), nb, 10); k_strcat(ln, nb);
                k_strcat(ln, " | Audio: "); k_strcat(ln, hda_get_mode_name());
                gfx_draw_text(cx + 22, cy + 184, ln, RGB(71, 85, 105));

                gfx_draw_text(cx + 22, cy + 220, g_tm_msg, RGB(30, 64, 175));
                draw_btn(cx + 12, cy + ch - 38, 210, 28, "Verificar Integridade Heap", RGB(37, 99, 235), RGB(255, 255, 255));
            }
            if (g_tm_tab == 0) {
                gfx_draw_text(cx + 440, cy + ch - 30, "500ms", RGB(100, 116, 139));
            }
            break;
        }
        case WIN_CONTROL: {
            gfx_draw_text_bold(cx + 14, cy + 10, "Painel de Controle - Configuracoes Reais do Sistema", RGB(30, 58, 138));

            /* 1. Tema / Papel de Parede */
            draw_panel(cx + 14, cy + 34, cw - 28, 62, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text_bold(cx + 24, cy + 41, "Aparencia e Papel de Parede:", RGB(15, 23, 42));
            int cur_wp = gui_get_wallpaper_theme();
            static const char *wpl[3] = {"Aurora Azul", "Esmeralda C700", "Crepusculo"};
            for (int i = 0; i < 3; i++) {
                bool on = (cur_wp == i);
                draw_btn(cx + 24 + i * 176, cy + 62, 168, 26, wpl[i],
                         on ? RGB(37, 99, 235) : RGB(241, 245, 249),
                         on ? RGB(255, 255, 255) : RGB(15, 23, 42));
            }

            /* 2. Teclado e Mouse */
            draw_panel(cx + 14, cy + 104, cw - 28, 76, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text_bold(cx + 24, cy + 111, "Teclado PS/2 & USB / Mouse:", RGB(15, 23, 42));
            const char *km = kbd_get_keymap();
            bool is_br = (k_strstr(km, "ABNT2") != NULL || k_strcasecmp(km, "br") == 0);
            int cur_rep = kbd_get_repeat_preset();
            static const char *rlbls[3] = {"Rep: Normal", "Rep: Rapido", "Rep: Turbo"};
            draw_btn(cx + 356, cy + 108, 196, 22, rlbls[cur_rep >= 0 && cur_rep <= 2 ? cur_rep : 2],
                     RGB(14, 116, 144), RGB(255, 255, 255));
            draw_btn(cx + 24,  cy + 136, 98, 28, "ABNT2 BR", is_br ? RGB(22, 163, 74) : RGB(241, 245, 249), is_br ? RGB(255, 255, 255) : RGB(15, 23, 42));
            draw_btn(cx + 128, cy + 136, 98, 28, "US Intl", !is_br ? RGB(22, 163, 74) : RGB(241, 245, 249), !is_br ? RGB(255, 255, 255) : RGB(15, 23, 42));
            int cur_ms = mouse_get_sensitivity_tenths();
            static const int mvals[4] = {10, 15, 25, 35};
            static const char *mlbls[4] = {"1.0x", "1.5x", "2.5x", "3.5x"};
            for (int i = 0; i < 4; i++) {
                bool on = (cur_ms == mvals[i]);
                draw_btn(cx + 246 + i * 78, cy + 136, 72, 28, mlbls[i],
                         on ? RGB(37, 99, 235) : RGB(241, 245, 249),
                         on ? RGB(255, 255, 255) : RGB(15, 23, 42));
            }

            /* 3. Audio Intel HDA / PC Speaker */
            draw_panel(cx + 14, cy + 188, cw - 28, 72, RGB(255, 255, 255), RGB(148, 163, 184));
            char abuf[64], nb[12];
            k_utoa((uint32_t)hda_get_volume(), nb, 10);
            k_strcpy(abuf, "Audio ("); k_strcat(abuf, hda_get_mode_name());
            k_strcat(abuf, ") | Volume: "); k_strcat(abuf, nb); k_strcat(abuf, "%");
            if (hda_is_muted()) k_strcat(abuf, " [MUDO]");
            gfx_draw_text_bold(cx + 24, cy + 195, abuf, RGB(15, 23, 42));
            draw_btn(cx + 24,  cy + 220, 82, 28, "Vol -", RGB(241, 245, 249), RGB(15, 23, 42));
            draw_btn(cx + 112, cy + 220, 82, 28, "Vol +", RGB(241, 245, 249), RGB(15, 23, 42));
            draw_btn(cx + 200, cy + 220, 90, 28, hda_is_muted() ? "Desmutar" : "Mudo",
                     hda_is_muted() ? RGB(220, 38, 38) : RGB(254, 226, 226),
                     hda_is_muted() ? RGB(255, 255, 255) : RGB(153, 27, 27));
            draw_btn(cx + 296, cy + 220, 124, 28, "Trocar Modo", RGB(14, 116, 144), RGB(255, 255, 255));
            draw_btn(cx + 426, cy + 220, 126, 28, "Testar Som", RGB(22, 163, 74), RGB(255, 255, 255));

            /* 4. Ferramentas & Energia */
            draw_panel(cx + 14, cy + 268, cw - 28, 74, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text_bold(cx + 24, cy + 275, "Sistema, Rede e Energia:", RGB(15, 23, 42));
            draw_btn(cx + 24,  cy + 300, 96,  28, "Drivers", RGB(14, 116, 144), RGB(255, 255, 255));
            draw_btn(cx + 125, cy + 300, 86,  28, "Tarefas", RGB(37, 99, 235), RGB(255, 255, 255));
            draw_btn(cx + 216, cy + 300, 86,  28, "Rede & OTA", RGB(5, 150, 105), RGB(255, 255, 255));
            draw_btn(cx + 307, cy + 300, 74,  28, "Discos", RGB(217, 119, 6), RGB(255, 255, 255));
            draw_btn(cx + 386, cy + 300, 82,  28, "Reiniciar", RGB(226, 232, 240), RGB(15, 23, 42));
            draw_btn(cx + 473, cy + 300, 79,  28, "Desligar", RGB(220, 38, 38), RGB(255, 255, 255));

            /* 5. Fonte do Sistema (Tipografia AA / Bitmap) */
            draw_panel(cx + 14, cy + 350, cw - 28, 60, RGB(255, 255, 255), RGB(148, 163, 184));
            gfx_draw_text_bold(cx + 24, cy + 357, "Fonte do Sistema:", RGB(15, 23, 42));
            int cur_f = gfx_get_font_style();
            for (int f = 0; f < FONT_STYLE_COUNT; f++) {
                bool on = (cur_f == f);
                draw_btn(cx + 24 + f * 134, cy + 378, 126, 26, gfx_font_style_name(f),
                         on ? RGB(37, 99, 235) : RGB(241, 245, 249),
                         on ? RGB(255, 255, 255) : RGB(15, 23, 42));
            }

            gfx_draw_text(cx + 16, cy + ch - 22, g_ctl_msg, RGB(30, 64, 175));
            break;
        }
        case WIN_PINBALL: {
            gfx_fill_rect(cx, cy, cw, ch, RGB(15, 23, 42));
            char sc[48], nb[16];
            k_utoa((uint32_t)g_pb_score, nb, 10);
            k_strcpy(sc, "SCORE: "); k_strcat(sc, nb);
            k_strcat(sc, " | BOLAS: "); k_utoa((uint32_t)g_pb_balls, nb, 10); k_strcat(sc, nb);
            gfx_draw_text_bold(cx + 14, cy + 10, sc, RGB(250, 204, 21));
            gfx_rect(cx + 14, cy + 32, cw - 28, ch - 82, RGB(56, 189, 248));
            /* Bumpers */
            int bx[3] = {cx + 140, cx + 280, cx + 210};
            int by[3] = {cy + 110, cy + 110, cy + 180};
            for (int i = 0; i < 3; i++) {
                gfx_fill_circle(bx[i], by[i], 22, g_pb_flash[i] > 0 ? RGB(250, 204, 21) : RGB(220, 38, 38));
                gfx_fill_circle(bx[i], by[i], 12, RGB(255, 255, 255));
            }
            /* Flippers */
            gfx_fill_rect(cx + 110, cy + ch - 86 - (g_pb_lflip ? 14 : 0), 86, 14, RGB(56, 189, 248));
            gfx_fill_rect(cx + 250, cy + ch - 86 - (g_pb_rflip ? 14 : 0), 86, 14, RGB(56, 189, 248));
            /* Ball */
            gfx_fill_circle(cx + g_pb_bx, cy + g_pb_by, 9, RGB(226, 232, 240));
            draw_btn(cx + 14, cy + ch - 42, 130, 30, "Flipper Esq (Z)", RGB(30, 64, 175), RGB(255, 255, 255));
            draw_btn(cx + 154, cy + ch - 42, 146, 30, g_pb_over ? "Reiniciar" : "Lancar (Espaco)", RGB(22, 163, 74), RGB(255, 255, 255));
            draw_btn(cx + 310, cy + ch - 42, 130, 30, "Flipper Dir (/)", RGB(30, 64, 175), RGB(255, 255, 255));
            break;
        }
        case WIN_SOLITAIRE: {
            if (!g_sol_init) sol_new();
            gfx_fill_rect(cx, cy, cw, ch, RGB(20, 83, 45));
            draw_btn(cx + 12, cy + 10, 92, 26, "Novo Jogo", RGB(234, 179, 8), RGB(15, 23, 42));
            draw_card(cx + 120, cy + 10, 46, 56, 0, false, g_sol_st_pos + 1 < g_sol_st_cnt);
            if (g_sol_st_pos >= 0 && g_sol_st_pos < g_sol_st_cnt) {
                draw_card(cx + 176, cy + 10, 46, 56, g_sol_stock[g_sol_st_pos], g_sol_sel_col == 7, false);
            }
            for (int f = 0; f < 4; f++) {
                int fx = cx + 320 + f * 62;
                gfx_rect(fx, cy + 10, 48, 56, RGB(187, 247, 208));
                if (g_sol_fnd[f] > 0) draw_card(fx, cy + 10, 48, 56, (uint8_t)((f << 4) | g_sol_fnd[f]), false, false);
            }
            for (int c = 0; c < 7; c++) {
                int ox = cx + 16 + c * 80;
                if (g_sol_cnt[c] == 0) gfx_rect(ox, cy + 84, 52, 64, RGB(187, 247, 208));
                for (int r = 0; r < g_sol_cnt[c]; r++) {
                    bool sel = (g_sol_sel_col == c && r == g_sol_cnt[c] - 1);
                    draw_card(ox, cy + 84 + r * 20, 56, 52, g_sol_col[c][r], sel, r < g_sol_face[c]);
                }
            }
            break;
        }
        case WIN_FREECELL: {
            if (!g_fc_init) fc_new();
            gfx_fill_rect(cx, cy, cw, ch, RGB(21, 128, 61));
            for (int i = 0; i < 4; i++) {
                gfx_rect(cx + 14 + i * 62, cy + 12, 52, 58, RGB(220, 252, 231));
                if (g_fc_free[i]) draw_card(cx + 14 + i * 62, cy + 12, 52, 58, g_fc_free[i], g_fc_sel == 8 + i, false);
            }
            draw_btn(cx + 266, cy + 20, 68, 30, "Novo", RGB(234, 179, 8), RGB(15, 23, 42));
            for (int f = 0; f < 4; f++) {
                int fx = cx + 344 + f * 60;
                gfx_rect(fx, cy + 12, 52, 58, RGB(254, 249, 195));
                if (g_fc_fnd[f] > 0) draw_card(fx, cy + 12, 52, 58, (uint8_t)((f << 4) | g_fc_fnd[f]), false, false);
            }
            for (int c = 0; c < 8; c++) {
                int ox = cx + 14 + c * 72;
                for (int r = 0; r < g_fc_cnt[c]; r++) {
                    draw_card(ox, cy + 84 + r * 22, 56, 54, g_fc_col[c][r], g_fc_sel == c && r == g_fc_cnt[c] - 1, false);
                }
            }
            break;
        }
        case WIN_HEARTS: {
            if (!g_ht_init) ht_new();
            gfx_fill_rect(cx, cy, cw, ch, RGB(20, 83, 45));
            draw_btn(cx + 12, cy + 10, 96, 26, "Nova Mao", RGB(234, 179, 8), RGB(15, 23, 42));
            char st[56], nb[12];
            k_utoa((uint32_t)g_ht_pts, nb, 10);
            k_strcpy(st, "Seus pontos: "); k_strcat(st, nb);
            gfx_draw_text_bold(cx + 124, cy + 15, st, RGB(255, 255, 255));
            gfx_draw_text(cx + 12, cy + 46, g_ht_msg, RGB(254, 240, 138));
            for (int i = 0; i < 4; i++) {
                if (g_ht_trick[i]) draw_card(cx + 160 + i * 66, cy + 92, 52, 68, g_ht_trick[i], false, false);
            }
            for (int i = 0; i < g_ht_hcnt; i++) {
                draw_card(cx + 14 + i * 42, cy + 210, 48, 66, g_ht_hand[i], false, false);
            }
            break;
        }
        case WIN_SPIDER: {
            if (!g_sp_init) sp_new();
            gfx_fill_rect(cx, cy, cw, ch, RGB(17, 94, 89));
            draw_btn(cx + 12, cy + 10, 92, 26, "Novo Jogo", RGB(234, 179, 8), RGB(15, 23, 42));
            draw_btn(cx + 114, cy + 10, 120, 26, "Dar Cartas", RGB(37, 99, 235), RGB(255, 255, 255));
            for (int c = 0; c < 8; c++) {
                int ox = cx + 14 + c * 74;
                for (int r = 0; r < g_sp_cnt[c]; r++) {
                    draw_card(ox, cy + 56 + r * 22, 56, 52, g_sp_col[c][r], g_sp_sel == c && r == g_sp_cnt[c] - 1, false);
                }
            }
            break;
        }
        case WIN_MSNZONE: {
            gfx_draw_text_bold(cx + 18, cy + 16, "MSN Gaming Zone - Abrir Jogos Classicos", RGB(30, 58, 138));
            static const char *gn[5] = {"Copas Online", "Campo Minado", "Paciencia", "FreeCell", "3D Pinball Space Cadet"};
            for (int i = 0; i < 5; i++) {
                int ry = cy + 52 + i * 48;
                draw_panel(cx + 18, ry, cw - 36, 40, RGB(255, 255, 255), RGB(148, 163, 184));
                gfx_draw_text_bold(cx + 30, ry + 12, gn[i], RGB(15, 23, 42));
                draw_btn(cx + cw - 122, ry + 6, 92, 28, "Jogar", RGB(22, 163, 74), RGB(255, 255, 255));
            }
            break;
        }
        default:
            gfx_draw_text(cx + 20, cy + 20, "Aplicativo ativo no Aether-x86 v" AETHER_VERSION_STR, RGB(15, 23, 42));
            break;
    }
}

/* ========================================================================== */
/* Mouse Interaction (supports clicks AND continuous drag!)                   */
/* ========================================================================== */
bool xp_app_handle_mouse(win_app_t app, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    /* Continuous drag apps */
    if (app == WIN_VOLUME && ms->left_down) {
        for (int i = 0; i < 4; i++) {
            int bx = cx + 28 + i * 98;
            if (ms->x >= bx + 6 && ms->x < bx + 64 && ms->y >= cy + 44 && ms->y < cy + 186) {
                int v = 100 - ((ms->y - (cy + 44)) * 100) / 130;
                if (v < 0) v = 0;
                if (v > 100) v = 100;
                g_vol[i] = v;
                if (i == 0) hda_set_volume(v);
                return true;
            }
        }
    }
    if (app == WIN_NETMEETING && ms->left_down) {
        int wx = cx + 16, wy = cy + 48;
        if (hit(ms, wx, wy, 440, 240)) {
            int c = (ms->x - wx) / 10, r = (ms->y - wy) / 10;
            if (r >= 0 && r < 24 && c >= 0 && c < 44) { g_nm_wb[r][c] = true; return true; }
        }
    }
    if (app == WIN_PINBALL) {
        g_pb_lflip = (ms->left_down && hit(ms, cx + 14, cy + ch - 42, 130, 30));
        g_pb_rflip = (ms->left_down && hit(ms, cx + 310, cy + ch - 42, 130, 30));
        if (ms->left_pressed && hit(ms, cx + 154, cy + ch - 42, 146, 30)) {
            if (g_pb_over) { g_pb_score = 0; g_pb_balls = 3; g_pb_over = false; pb_reset_ball(); }
            else if (!g_pb_launched) { g_pb_launched = true; g_pb_vy = -12; g_pb_vx = -2; }
            return true;
        }
        return false;
    }

    if (!ms->left_pressed) return false;

    switch (app) {
        case WIN_OUTLOOK:
            mail_ensure_init();
            if (hit(ms, cx + 14, cy + 12, 92, 24)) { g_mail_compose = true; g_mail_focus = 2; return true; }
            if (hit(ms, cx + 112, cy + 12, 108, 24)) { k_strcpy(g_mail_stat, "Sincronizado!"); return true; }
            if (hit(ms, cx + 226, cy + 12, 76, 24)) {
                int row = 0;
                for (int i = 0; i < 10; i++) {
                    if (!g_mails[i].used || g_mails[i].folder != g_mail_folder) continue;
                    if (row == g_mail_sel) { g_mails[i].folder = 3; k_strcpy(g_mail_stat, "Movido p/ Excluidos"); break; }
                    row++;
                }
                return true;
            }
            if (hit(ms, cx + 308, cy + 12, 86, 24)) { gui_open_app(WIN_ADDRESSBOOK); return true; }
            for (int f = 0; f < 4; f++) {
                if (hit(ms, cx + 10, cy + 54 + f * 28, 122, 24)) { g_mail_folder = f; g_mail_sel = 0; g_mail_compose = false; return true; }
            }
            if (g_mail_compose) {
                if (hit(ms, cx + 216, cy + 80, cw - 236, 22)) { g_mail_focus = 0; return true; }
                if (hit(ms, cx + 216, cy + 110, cw - 236, 22)) { g_mail_focus = 1; return true; }
                if (hit(ms, cx + 152, cy + 162, cw - 172, 110)) { g_mail_focus = 2; return true; }
                if (hit(ms, cx + 152, cy + 286, 100, 26)) {
                    for (int i = 0; i < 10; i++) {
                        if (!g_mails[i].used) {
                            g_mails[i].used = true; g_mails[i].folder = 2;
                            k_strncpy(g_mails[i].from, g_mail_to, 27);
                            k_strncpy(g_mails[i].subj, g_mail_subj, 39);
                            k_strncpy(g_mails[i].body, g_mail_body, 111);
                            break;
                        }
                    }
                    g_mail_compose = false; k_strcpy(g_mail_stat, "Enviado!");
                    return true;
                }
                if (hit(ms, cx + 260, cy + 286, 92, 26)) { g_mail_compose = false; return true; }
            } else {
                if (hit(ms, cx + 144, cy + 52, cw - 154, 130)) { g_mail_sel = (ms->y - (cy + 52)) / 24; return true; }
            }
            break;

        case WIN_WMP:
            if (hit(ms, cx + 18, cy + 204, 68, 28)) { g_wmp_track = (g_wmp_track + 3) % 4; g_wmp_pos = 0; hda_play_track(g_wmp_track); g_wmp_playing = true; return true; }
            if (hit(ms, cx + 92, cy + 204, 84, 28)) {
                g_wmp_playing = !g_wmp_playing;
                if (g_wmp_playing) hda_play_track(g_wmp_track);
                else hda_stop();
                return true;
            }
            if (hit(ms, cx + 182, cy + 204, 64, 28)) { g_wmp_playing = false; g_wmp_pos = 0; hda_stop(); return true; }
            if (hit(ms, cx + 252, cy + 204, 68, 28)) { g_wmp_track = (g_wmp_track + 1) % 4; g_wmp_pos = 0; hda_play_track(g_wmp_track); g_wmp_playing = true; return true; }
            if (hit(ms, cx + 326, cy + 204, 72, 28)) { hda_play_test_tone(); return true; }
            if (hit(ms, cx + 404, cy + 204, 78, 28)) {
                hda_set_mode((audio_mode_t)(((int)hda_get_mode() + 1) % 4));
                return true;
            }
            for (int i = 0; i < 4; i++) {
                if (hit(ms, cx + 18, cy + 244 + i * 20, cw - 36, 19)) {
                    g_wmp_track = i; g_wmp_playing = true; g_wmp_pos = 0;
                    hda_play_track(i);
                    return true;
                }
            }
            break;

        case WIN_MSN:
            for (int i = 0; i < 3; i++) {
                if (hit(ms, cx + 10, cy + 16 + i * 34, 132, 30)) { g_msn_contact = i; return true; }
            }
            if (hit(ms, cx + cw - 86, cy + ch - 44, 78, 30) && g_msn_input[0]) {
                xp_app_handle_key(WIN_MSN, '\n');
                return true;
            }
            break;

        case WIN_MOVIEMAKER:
            for (int i = 0; i < 3; i++) {
                if (hit(ms, cx + 16, cy + 48 + i * 36, 212, 30)) { g_mm_clip = i; g_mm_pos = 0; return true; }
            }
            if (hit(ms, cx + 244, cy + 190, 96, 28)) { g_mm_playing = !g_mm_playing; return true; }
            if (hit(ms, cx + 348, cy + 190, 82, 28)) { g_mm_playing = false; g_mm_pos = 0; return true; }
            break;

        case WIN_REMOTE_ASSIST:
            if (hit(ms, cx + 20, cy + 84, 180, 32)) {
                g_ra_invite = !g_ra_invite;
                k_strcpy(g_ra_status, g_ra_invite ? "Convite pronto para compartilhar." : "Convite cancelado.");
                return true;
            }
            if (hit(ms, cx + 210, cy + 84, 180, 32)) {
                net_tcp_probe_port("127.0.0.1", 3389, g_ra_status, sizeof(g_ra_status));
                return true;
            }
            break;

        case WIN_TOUR:
            if (hit(ms, cx + 24, cy + ch - 46, 110, 30)) { if (g_tour_slide > 0) g_tour_slide--; return true; }
            if (hit(ms, cx + cw - 134, cy + ch - 46, 110, 30)) { g_tour_slide = (g_tour_slide + 1) % 4; return true; }
            break;

        case WIN_WORDPAD:
            if (hit(ms, cx + 14, cy + 13, 30, 24)) { g_wp_bold = !g_wp_bold; return true; }
            if (hit(ms, cx + 48, cy + 13, 30, 24)) { g_wp_italic = !g_wp_italic; return true; }
            if (hit(ms, cx + 82, cy + 13, 30, 24)) { g_wp_under = !g_wp_under; return true; }
            if (hit(ms, cx + 122, cy + 13, 30, 24)) { g_wp_align = 0; return true; }
            if (hit(ms, cx + 156, cy + 13, 30, 24)) { g_wp_align = 1; return true; }
            if (hit(ms, cx + 190, cy + 13, 30, 24)) { g_wp_align = 2; return true; }
            if (hit(ms, cx + 232, cy + 13, 86, 24)) {
                ramfs_write("WORDPAD.RTF", g_wp_buf, (uint32_t)k_strlen(g_wp_buf), false);
                k_strcpy(g_wp_stat, "Salvo como WORDPAD.RTF no RAMFS!");
                return true;
            }
            if (hit(ms, cx + 324, cy + 13, 76, 24)) { g_wp_buf[0] = '\0'; k_strcpy(g_wp_stat, "Documento limpo."); return true; }
            break;

        case WIN_ADDRESSBOOK:
            if (hit(ms, cx + 12, cy + 10, 96, 26) && g_ab_cnt < 8) {
                k_strcpy(g_ab_names[g_ab_cnt], "Novo Contato");
                k_strcpy(g_ab_mails[g_ab_cnt], "user@aether.local");
                g_ab_cnt++;
                return true;
            }
            if (hit(ms, cx + 116, cy + 10, 96, 26) && g_ab_cnt > 0 && g_ab_sel < g_ab_cnt) {
                for (int i = g_ab_sel; i < g_ab_cnt - 1; i++) {
                    k_strcpy(g_ab_names[i], g_ab_names[i + 1]);
                    k_strcpy(g_ab_mails[i], g_ab_mails[i + 1]);
                }
                g_ab_cnt--;
                if (g_ab_sel >= g_ab_cnt && g_ab_sel > 0) g_ab_sel--;
                return true;
            }
            if (hit(ms, cx + 14, cy + 52, cw - 28, g_ab_cnt * 28)) {
                g_ab_sel = (ms->y - (cy + 52)) / 28;
                return true;
            }
            break;

        case WIN_SYNC:
            if (hit(ms, cx + 18, cy + 190, 170, 32)) {
                k_strcpy(g_sync_msg, "Sincronizacao concluida com sucesso!");
                return true;
            }
            break;

        case WIN_VOLUME:
            for (int i = 0; i < 4; i++) {
                int bx = cx + 28 + i * 98;
                if (hit(ms, bx + 4, cy + 198, 66, 26)) {
                    g_mute[i] = !g_mute[i];
                    if (i == 0) hda_set_mute(g_mute[0]);
                    return true;
                }
            }
            break;

        case WIN_SOUNDREC:
            if (hit(ms, cx + 16, cy + 136, 86, 30)) { g_sr_mode = 1; g_sr_last_ms = timer_get_ms(); return true; }
            if (hit(ms, cx + 110, cy + 136, 86, 30)) { g_sr_mode = 2; g_sr_last_ms = timer_get_ms(); return true; }
            if (hit(ms, cx + 204, cy + 136, 86, 30)) { g_sr_mode = 0; return true; }
            if (hit(ms, cx + 298, cy + 136, 86, 30)) { g_sr_mode = 0; g_sr_sec = 0; return true; }
            break;

        case WIN_MAGNIFIER:
            if (hit(ms, cx + 14, cy + 152, 110, 30)) { g_mag_zoom = 2; return true; }
            if (hit(ms, cx + 134, cy + 152, 110, 30)) { g_mag_zoom = 4; return true; }
            if (hit(ms, cx + 254, cy + 152, 126, 30)) { g_mag_follow = !g_mag_follow; return true; }
            break;

        case WIN_ACC_WIZARD:
            for (int i = 0; i < 4; i++) {
                if (hit(ms, cx + 20, cy + 20 + i * 38, cw - 40, 28)) { g_acc_chk[i] = !g_acc_chk[i]; return true; }
            }
            if (hit(ms, cx + 24, cy + 190, 140, 30)) { k_strcpy(g_acc_msg, "Preferencias salvas!"); return true; }
            break;

        case WIN_UTIL_MGR:
            if (hit(ms, cx + 20, cy + 60, cw - 40, 38)) { gui_open_app(WIN_NARRATOR); return true; }
            if (hit(ms, cx + 20, cy + 110, cw - 40, 38)) { gui_open_app(WIN_MAGNIFIER); return true; }
            if (hit(ms, cx + 20, cy + 160, cw - 40, 38)) { gui_open_app(WIN_OSK); return true; }
            break;

        case WIN_NARRATOR:
            if (hit(ms, cx + 16, cy + 144, 180, 32)) { g_nar_idx = (g_nar_idx + 1) % 4; return true; }
            break;

        case WIN_OSK: {
            if (hit(ms, cx + cw - 100, cy + 10, 88, 32)) { k_strncpy(g_clip, g_osk_buf, 63); return true; }
            static const char *rows[3] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
            for (int r = 0; r < 3; r++) {
                int len = (int)k_strlen(rows[r]);
                int ox = cx + 28 + r * 20;
                for (int c = 0; c < len; c++) {
                    if (hit(ms, ox + c * 52, cy + 56 + r * 44, 46, 36)) {
                        append_char(g_osk_buf, sizeof(g_osk_buf), rows[r][c]);
                        return true;
                    }
                }
            }
            if (hit(ms, cx + 68, cy + 188, 280, 36)) { append_char(g_osk_buf, sizeof(g_osk_buf), ' '); return true; }
            if (hit(ms, cx + 358, cy + 188, 120, 36)) { append_char(g_osk_buf, sizeof(g_osk_buf), '\b'); return true; }
            break;
        }
        case WIN_NET_WIZARD:
            if (hit(ms, cx + 18, cy + 144, 200, 32)) {
                k_strcpy(g_nw_msg, net_dhcp_discover(false) ? "DHCP obtido com sucesso!" : "Falha DHCP (verifique cabo).");
                return true;
            }
            if (hit(ms, cx + 228, cy + 144, 220, 32)) {
                k_strcpy(g_nw_msg, net_try_usb_tether(false) ? "USB Tether ativo!" : "Nenhum celular USB encontrado.");
                return true;
            }
            break;

        case WIN_CONN_WIZARD:
            for (int i = 0; i < 3; i++) {
                if (hit(ms, cx + 20, cy + 24 + i * 38, 300, 28)) { g_cw_opt = i; return true; }
            }
            if (hit(ms, cx + 24, cy + 160, 150, 30)) {
                k_strcpy(g_cw_msg, g_cw_opt == 0 ? "Ethernet DHCP selecionado." : (g_cw_opt == 1 ? "USB Android selecionado." : "Modem COM1 pronto."));
                return true;
            }
            break;

        case WIN_RDP:
            if (hit(ms, cx + 20, cy + 78, cw - 40, 28)) { g_rdp_edit = true; return true; }
            g_rdp_edit = false;
            if (hit(ms, cx + 20, cy + 122, 180, 32)) {
                net_tcp_probe_port(g_rdp_host, 3389, g_rdp_msg, sizeof(g_rdp_msg));
                return true;
            }
            break;

        case WIN_HYPERTERM:
            if (hit(ms, cx + 12, cy + 10, 90, 26)) {
                g_ht_conn = !g_ht_conn;
                if (g_ht_cnt < 6) k_strcpy(g_ht_log[g_ht_cnt++], g_ht_conn ? "CONNECT 115200" : "NO CARRIER");
                return true;
            }
            if (hit(ms, cx + cw - 100, cy + 234, 88, 30)) { xp_app_handle_key(WIN_HYPERTERM, '\n'); return true; }
            break;

        case WIN_NETMEETING:
            if (hit(ms, cx + 12, cy + 10, 120, 26)) { g_nm_call = !g_nm_call; return true; }
            if (hit(ms, cx + 140, cy + 10, 110, 26)) { memset(g_nm_wb, 0, sizeof(g_nm_wb)); return true; }
            break;

        case WIN_FAST:
            if (hit(ms, cx + 18, cy + 68, 200, 34)) { k_strcpy(g_fast_msg, "Configuracoes exportadas para RAMFS!"); return true; }
            if (hit(ms, cx + 228, cy + 68, 200, 34)) { k_strcpy(g_fast_msg, "Padroes Windows XP restaurados!"); return true; }
            break;

        case WIN_BACKUP:
            if (hit(ms, cx + 18, cy + 62, 190, 34)) {
                ramfs_write("BACKUP.BAK", "AETHER_BACKUP_V35", 17, false);
                k_strcpy(g_bak_msg, "BACKUP.BAK criado no RAMFS (17 B).");
                return true;
            }
            break;

        case WIN_SECURITY:
            if (hit(ms, cx + 18, cy + 54, 210, 34)) { g_sec_fw = !g_sec_fw; return true; }
            if (hit(ms, cx + 240, cy + 54, 210, 34)) { g_sec_av = !g_sec_av; return true; }
            if (hit(ms, cx + 18, cy + 104, 210, 34)) {
                updater_run(false, true);
                k_strncpy(g_sec_msg, updater_get_last()->last_msg, sizeof(g_sec_msg));
                return true;
            }
            break;

        case WIN_DEFRAG:
            if (hit(ms, cx + 18, cy + 184, 140, 32)) { g_df_pct = 38; g_df_running = false; return true; }
            if (hit(ms, cx + 170, cy + 184, 160, 32)) { g_df_running = true; g_df_last_ms = timer_get_ms(); return true; }
            break;

        case WIN_CLEANMGR:
            for (int i = 0; i < 4; i++) {
                if (hit(ms, cx + 18, cy + 18 + i * 36, cw - 36, 26)) { g_cm_chk[i] = !g_cm_chk[i]; return true; }
            }
            if (hit(ms, cx + 20, cy + 178, 170, 32)) {
                static const int mb[4] = {12, 8, 24, 3};
                g_cm_freed = 0;
                for (int i = 0; i < 4; i++) if (g_cm_chk[i]) g_cm_freed += mb[i];
                return true;
            }
            break;

        case WIN_CHARMAP:
            for (int r = 0; r < 6; r++) {
                for (int c = 0; c < 16; c++) {
                    int code = 32 + r * 16 + c;
                    if (code <= 126 && hit(ms, cx + 14 + c * 28, cy + 14 + r * 28, 26, 26)) {
                        g_cm_sel_char = code;
                        return true;
                    }
                }
            }
            if (hit(ms, cx + 14, cy + 200, 140, 30)) {
                g_clip[0] = (char)g_cm_sel_char; g_clip[1] = '\0';
                return true;
            }
            break;

        case WIN_SYSRESTORE:
            if (hit(ms, cx + 18, cy + 190, 180, 30) && g_sr_pts < 4) {
                k_strcpy(g_sr_points[g_sr_pts++], "Ponto salvo pelo usuario");
                k_strcpy(g_sr_pmsg, "Novo ponto de restauracao criado!");
                return true;
            }
            break;

        case WIN_CMD: {
            static const char *qcmds[7] = {"ls", "pwd", "ps", "mem", "disks", "ipconfig", "cls"};
            for (int i = 0; i < 7; i++) {
                if (hit(ms, cx + 12 + i * 82, cy + 10, 76, 22)) {
                    cmd_exec(qcmds[i]);
                    return true;
                }
            }
            break;
        }
        case WIN_TASKS: {
            for (int t = 0; t < 3; t++) {
                if (hit(ms, cx + 12 + t * 124, cy + 8, 118, 26)) {
                    g_tm_tab = t;
                    return true;
                }
            }
            if (g_tm_tab == 0) {
                gui_task_win_t wins[8];
                int wc = gui_list_open_wins(wins, 8);
                if (hit(ms, cx + 14, cy + 68, cw - 28, wc * 24)) {
                    int idx = (ms->y - (cy + 68)) / 24;
                    if (idx >= 0 && idx < wc) g_tm_sel_win = idx;
                    return true;
                }
                if (hit(ms, cx + 12, cy + ch - 38, 130, 28) && g_tm_sel_win >= 0 && g_tm_sel_win < wc) {
                    gui_focus_win_idx(wins[g_tm_sel_win].idx);
                    return true;
                }
                if (hit(ms, cx + 150, cy + ch - 38, 142, 28) && g_tm_sel_win >= 0 && g_tm_sel_win < wc) {
                    gui_close_win_idx(wins[g_tm_sel_win].idx);
                    if (g_tm_sel_win > 0) g_tm_sel_win--;
                    return true;
                }
                if (hit(ms, cx + 300, cy + ch - 38, 132, 28)) {
                    gui_open_app(WIN_CMD);
                    return true;
                }
            } else if (g_tm_tab == 1) {
                if (hit(ms, cx + 14, cy + 68, cw - 28, 207)) {
                    g_tm_sel_proc = (ms->y - (cy + 68)) / 23;
                    return true;
                }
            } else if (g_tm_tab == 2) {
                if (hit(ms, cx + 12, cy + ch - 38, 210, 28)) {
                    k_strcpy(g_tm_msg, kheap_check_integrity() ? "Heap verificado: 100% integro." : "ALERTA: Heap corrompido!");
                    return true;
                }
            }
            break;
        }
        case WIN_CONTROL: {
            for (int i = 0; i < 3; i++) {
                if (hit(ms, cx + 24 + i * 176, cy + 62, 168, 26)) {
                    gui_set_wallpaper_theme(i);
                    k_strcpy(g_ctl_msg, "Papel de parede atualizado.");
                    return true;
                }
            }
            if (hit(ms, cx + 356, cy + 108, 196, 22)) {
                int nxt = (kbd_get_repeat_preset() + 1) % 3;
                kbd_set_repeat_preset(nxt);
                k_strcpy(g_ctl_msg, "Teclado: ");
                k_strcat(g_ctl_msg, kbd_get_repeat_name());
                return true;
            }
            if (hit(ms, cx + 24, cy + 136, 98, 28)) {
                kbd_set_keymap("br");
                k_strcpy(g_ctl_msg, "Teclado definido para ABNT2 BR.");
                return true;
            }
            if (hit(ms, cx + 128, cy + 136, 98, 28)) {
                kbd_set_keymap("us");
                k_strcpy(g_ctl_msg, "Teclado definido para US Intl.");
                return true;
            }
            static const int mvals[4] = {10, 15, 25, 35};
            for (int i = 0; i < 4; i++) {
                if (hit(ms, cx + 246 + i * 78, cy + 136, 72, 28)) {
                    mouse_set_sensitivity_tenths(mvals[i]);
                    k_strcpy(g_ctl_msg, "Velocidade do mouse atualizada.");
                    return true;
                }
            }
            if (hit(ms, cx + 24, cy + 220, 82, 28)) {
                int v = hda_get_volume() - 10;
                hda_set_volume(v < 0 ? 0 : v);
                k_strcpy(g_ctl_msg, "Volume reduzido.");
                return true;
            }
            if (hit(ms, cx + 112, cy + 220, 82, 28)) {
                int v = hda_get_volume() + 10;
                hda_set_volume(v > 100 ? 100 : v);
                k_strcpy(g_ctl_msg, "Volume aumentado.");
                return true;
            }
            if (hit(ms, cx + 200, cy + 220, 90, 28)) {
                hda_set_mute(!hda_is_muted());
                k_strcpy(g_ctl_msg, hda_is_muted() ? "Audio silenciado." : "Audio reativado.");
                return true;
            }
            if (hit(ms, cx + 296, cy + 220, 124, 28)) {
                hda_set_mode((audio_mode_t)(((int)hda_get_mode() + 1) % 4));
                k_strcpy(g_ctl_msg, "Modo de saida alterado.");
                return true;
            }
            if (hit(ms, cx + 426, cy + 220, 126, 28)) {
                hda_play_test_tone();
                k_strcpy(g_ctl_msg, "Tom de teste reproduzido.");
                return true;
            }
            if (hit(ms, cx + 24,  cy + 300, 96, 28)) { gui_open_app(WIN_DEVMGR); return true; }
            if (hit(ms, cx + 125, cy + 300, 86, 28)) { gui_open_app(WIN_TASKS); return true; }
            if (hit(ms, cx + 216, cy + 300, 86, 28)) { gui_open_app(WIN_NET_OTA); return true; }
            if (hit(ms, cx + 307, cy + 300, 74, 28)) { gui_open_app(WIN_FILES); return true; }
            if (hit(ms, cx + 386, cy + 300, 82, 28)) { power_reboot(); return true; }
            if (hit(ms, cx + 473, cy + 300, 79, 28)) { power_shutdown(); return true; }
            for (int f = 0; f < FONT_STYLE_COUNT; f++) {
                if (hit(ms, cx + 24 + f * 134, cy + 378, 126, 26)) {
                    gfx_set_font_style(f);
                    k_strcpy(g_ctl_msg, "Fonte alterada: ");
                    k_strcat(g_ctl_msg, gfx_font_style_name(f));
                    return true;
                }
            }
            break;
        }

        case WIN_SOLITAIRE:
            if (hit(ms, cx + 12, cy + 10, 92, 26)) { sol_new(); return true; }
            if (hit(ms, cx + 120, cy + 10, 46, 56)) {
                g_sol_st_pos = (g_sol_st_pos + 1 < g_sol_st_cnt) ? g_sol_st_pos + 1 : -1;
                g_sol_sel_col = -1;
                return true;
            }
            if (hit(ms, cx + 176, cy + 10, 46, 56) && g_sol_st_pos >= 0) {
                g_sol_sel_col = (g_sol_sel_col == 7) ? -1 : 7;
                return true;
            }
            for (int f = 0; f < 4; f++) {
                if (hit(ms, cx + 320 + f * 62, cy + 10, 48, 56) && g_sol_sel_col >= 0) {
                    uint8_t card = (g_sol_sel_col == 7) ? g_sol_stock[g_sol_st_pos] : g_sol_col[g_sol_sel_col][g_sol_cnt[g_sol_sel_col] - 1];
                    if ((card >> 4) == f && (card & 0x0F) == g_sol_fnd[f] + 1) {
                        g_sol_fnd[f]++;
                        if (g_sol_sel_col == 7) { g_sol_st_pos--; }
                        else {
                            g_sol_cnt[g_sol_sel_col]--;
                            if (g_sol_face[g_sol_sel_col] >= g_sol_cnt[g_sol_sel_col] && g_sol_cnt[g_sol_sel_col] > 0)
                                g_sol_face[g_sol_sel_col] = g_sol_cnt[g_sol_sel_col] - 1;
                        }
                        g_sol_sel_col = -1; g_sol_moves++;
                        return true;
                    }
                }
            }
            for (int c = 0; c < 7; c++) {
                int ox = cx + 16 + c * 80;
                if (hit(ms, ox, cy + 84, 56, ch - 94)) {
                    if (g_sol_sel_col < 0) {
                        if (g_sol_cnt[c] > 0) g_sol_sel_col = c;
                    } else if (g_sol_sel_col == c) {
                        g_sol_sel_col = -1;
                    } else if (g_sol_cnt[c] < 12) {
                        uint8_t mv = (g_sol_sel_col == 7) ? g_sol_stock[g_sol_st_pos] : g_sol_col[g_sol_sel_col][g_sol_cnt[g_sol_sel_col] - 1];
                        g_sol_col[c][g_sol_cnt[c]++] = mv;
                        if (g_sol_sel_col == 7) { g_sol_st_pos--; }
                        else {
                            g_sol_cnt[g_sol_sel_col]--;
                            if (g_sol_face[g_sol_sel_col] >= g_sol_cnt[g_sol_sel_col] && g_sol_cnt[g_sol_sel_col] > 0)
                                g_sol_face[g_sol_sel_col] = g_sol_cnt[g_sol_sel_col] - 1;
                        }
                        g_sol_sel_col = -1; g_sol_moves++;
                    }
                    return true;
                }
            }
            break;

        case WIN_FREECELL:
            if (hit(ms, cx + 266, cy + 20, 68, 30)) { fc_new(); return true; }
            for (int i = 0; i < 4; i++) {
                if (hit(ms, cx + 14 + i * 62, cy + 12, 52, 58)) {
                    if (g_fc_sel < 0 && g_fc_free[i]) g_fc_sel = 8 + i;
                    else if (g_fc_sel >= 0 && g_fc_sel < 8 && !g_fc_free[i] && g_fc_cnt[g_fc_sel] > 0) {
                        g_fc_free[i] = g_fc_col[g_fc_sel][--g_fc_cnt[g_fc_sel]];
                        g_fc_sel = -1;
                    } else g_fc_sel = -1;
                    return true;
                }
            }
            for (int f = 0; f < 4; f++) {
                if (hit(ms, cx + 344 + f * 60, cy + 12, 52, 58) && g_fc_sel >= 0) {
                    uint8_t mv = (g_fc_sel >= 8) ? g_fc_free[g_fc_sel - 8] : g_fc_col[g_fc_sel][g_fc_cnt[g_fc_sel] - 1];
                    if ((mv >> 4) == f && (mv & 0x0F) == g_fc_fnd[f] + 1) {
                        g_fc_fnd[f]++;
                        if (g_fc_sel >= 8) g_fc_free[g_fc_sel - 8] = 0;
                        else g_fc_cnt[g_fc_sel]--;
                        g_fc_sel = -1;
                        return true;
                    }
                }
            }
            for (int c = 0; c < 8; c++) {
                if (hit(ms, cx + 14 + c * 72, cy + 84, 58, ch - 94)) {
                    if (g_fc_sel < 0) { if (g_fc_cnt[c] > 0) g_fc_sel = c; }
                    else if (g_fc_sel == c) g_fc_sel = -1;
                    else if (g_fc_cnt[c] < 10) {
                        uint8_t mv = (g_fc_sel >= 8) ? g_fc_free[g_fc_sel - 8] : g_fc_col[g_fc_sel][g_fc_cnt[g_fc_sel] - 1];
                        g_fc_col[c][g_fc_cnt[c]++] = mv;
                        if (g_fc_sel >= 8) g_fc_free[g_fc_sel - 8] = 0;
                        else g_fc_cnt[g_fc_sel]--;
                        g_fc_sel = -1;
                    }
                    return true;
                }
            }
            break;

        case WIN_HEARTS:
            if (hit(ms, cx + 12, cy + 10, 96, 26)) { ht_new(); return true; }
            for (int i = 0; i < g_ht_hcnt; i++) {
                if (hit(ms, cx + 14 + i * 42, cy + 210, 40, 66)) {
                    uint8_t played = g_ht_hand[i];
                    for (int k = i; k < g_ht_hcnt - 1; k++) g_ht_hand[k] = g_ht_hand[k + 1];
                    g_ht_hcnt--;
                    g_ht_trick[0] = played;
                    for (int p = 1; p < 4; p++) g_ht_trick[p] = (uint8_t)(((xrand() % 4U) << 4) | (1 + (xrand() % 13U)));
                    int pts = 0;
                    for (int p = 0; p < 4; p++) if ((g_ht_trick[p] >> 4) == 1) pts++;
                    g_ht_pts += pts;
                    k_strcpy(g_ht_msg, g_ht_hcnt == 0 ? "Mao finalizada! Clique Nova Mao." : "Vaza jogada contra 3 CPUs!");
                    return true;
                }
            }
            break;

        case WIN_SPIDER:
            if (hit(ms, cx + 12, cy + 10, 92, 26)) { sp_new(); return true; }
            if (hit(ms, cx + 114, cy + 10, 120, 26) && g_sp_deals > 0) {
                g_sp_deals--;
                for (int c = 0; c < 8; c++) {
                    if (g_sp_cnt[c] < 10) g_sp_col[c][g_sp_cnt[c]++] = (uint8_t)(1 + (int)(xrand() % 13U));
                }
                return true;
            }
            for (int c = 0; c < 8; c++) {
                if (hit(ms, cx + 14 + c * 74, cy + 56, 58, ch - 66)) {
                    if (g_sp_sel < 0) { if (g_sp_cnt[c] > 0) g_sp_sel = c; }
                    else if (g_sp_sel == c) g_sp_sel = -1;
                    else if (g_sp_cnt[c] < 10) {
                        g_sp_col[c][g_sp_cnt[c]++] = g_sp_col[g_sp_sel][--g_sp_cnt[g_sp_sel]];
                        g_sp_sel = -1;
                        if (g_sp_score > 0) g_sp_score--;
                    }
                    return true;
                }
            }
            break;

        case WIN_MSNZONE: {
            static const win_app_t games[5] = {WIN_HEARTS, WIN_MINES, WIN_SOLITAIRE, WIN_FREECELL, WIN_PINBALL};
            for (int i = 0; i < 5; i++) {
                if (hit(ms, cx + cw - 122, cy + 58 + i * 48, 92, 28)) {
                    gui_open_app(games[i]);
                    return true;
                }
            }
            break;
        }
        default: break;
    }
    return false;
}

/* ========================================================================== */
/* Keyboard Input                                                             */
/* ========================================================================== */
bool xp_app_handle_key(win_app_t app, uint8_t key) {
    if (key == KEY_ESC || key == KEY_CTRL_Q) return false;
    if (app == WIN_CMD) {
        if (key == '\n') { cmd_exec(g_cmd_in); g_cmd_in[0] = '\0'; return true; }
        if (key == KEY_UP && g_cmd_hist_cnt > 0) {
            if (g_cmd_hist_pos < 0) g_cmd_hist_pos = g_cmd_hist_cnt - 1;
            else if (g_cmd_hist_pos > 0) g_cmd_hist_pos--;
            k_strncpy(g_cmd_in, g_cmd_hist[g_cmd_hist_pos], sizeof(g_cmd_in) - 1U);
            return true;
        }
        if (key == KEY_DOWN && g_cmd_hist_cnt > 0 && g_cmd_hist_pos >= 0) {
            if (g_cmd_hist_pos + 1 < g_cmd_hist_cnt) {
                g_cmd_hist_pos++;
                k_strncpy(g_cmd_in, g_cmd_hist[g_cmd_hist_pos], sizeof(g_cmd_in) - 1U);
            } else {
                g_cmd_hist_pos = -1;
                g_cmd_in[0] = '\0';
            }
            return true;
        }
        append_char(g_cmd_in, sizeof(g_cmd_in), (char)key);
        return true;
    }
    if (app == WIN_WORDPAD) {
        if (key == '\n') {
            int l = (int)k_strlen(g_wp_buf);
            if (l + 2 < (int)sizeof(g_wp_buf)) { g_wp_buf[l] = '\n'; g_wp_buf[l + 1] = '\0'; }
            return true;
        }
        append_char(g_wp_buf, sizeof(g_wp_buf), (char)key);
        return true;
    }
    if (app == WIN_OUTLOOK && g_mail_compose) {
        char *dst = g_mail_focus == 0 ? g_mail_to : (g_mail_focus == 1 ? g_mail_subj : g_mail_body);
        int cap = g_mail_focus == 0 ? 32 : (g_mail_focus == 1 ? 40 : 96);
        append_char(dst, cap, (char)key);
        return true;
    }
    if (app == WIN_MSN) {
        if (key == '\n' && g_msn_input[0]) {
            if (g_msn_cnt >= 8) {
                for (int i = 0; i < 6; i++) k_strcpy(g_msn_log[i], g_msn_log[i + 2]);
                g_msn_cnt = 6;
            }
            k_strcpy(g_msn_log[g_msn_cnt], "Voce: ");
            k_strncpy(g_msn_log[g_msn_cnt] + 6, g_msn_input, 56);
            g_msn_cnt++;
            k_strcpy(g_msn_log[g_msn_cnt++], "Suporte: Recebido! Aether-x86 v3.5 ativo.");
            g_msn_input[0] = '\0';
            return true;
        }
        append_char(g_msn_input, sizeof(g_msn_input), (char)key);
        return true;
    }
    if (app == WIN_RDP && g_rdp_edit) {
        if (key == '\n') {
            g_rdp_edit = false;
            net_tcp_probe_port(g_rdp_host, 3389, g_rdp_msg, sizeof(g_rdp_msg));
            return true;
        }
        append_char(g_rdp_host, sizeof(g_rdp_host), (char)key);
        return true;
    }
    if (app == WIN_HYPERTERM) {
        if (key == '\n') {
            if (g_ht_cnt >= 6) {
                for (int i = 0; i < 4; i++) k_strcpy(g_ht_log[i], g_ht_log[i + 2]);
                g_ht_cnt = 4;
            }
            k_strncpy(g_ht_log[g_ht_cnt++], g_ht_in, 55);
            if (k_strcasecmp(g_ht_in, "ATI") == 0) k_strcpy(g_ht_log[g_ht_cnt++], "Aether Modem 56K v3.5");
            else if (k_strcasecmp(g_ht_in, "AT+CSQ") == 0) k_strcpy(g_ht_log[g_ht_cnt++], "+CSQ: 24,0 OK");
            else k_strcpy(g_ht_log[g_ht_cnt++], "OK");
            g_ht_in[0] = '\0';
            return true;
        }
        append_char(g_ht_in, sizeof(g_ht_in), (char)key);
        return true;
    }
    if (app == WIN_PINBALL) {
        if (key == ' ') {
            if (g_pb_over) { g_pb_score = 0; g_pb_balls = 3; g_pb_over = false; pb_reset_ball(); }
            else if (!g_pb_launched) { g_pb_launched = true; g_pb_vy = -12; g_pb_vx = -2; }
            return true;
        }
        if (key == 'z' || key == 'Z' || key == 'a' || key == 'A') { g_pb_lflip = true; return true; }
        if (key == '/' || key == 'd' || key == 'D') { g_pb_rflip = true; return true; }
    }
    return false;
}

/* ========================================================================== */
/* Real-time Animation & Physics Tick                                         */
/* ========================================================================== */
bool xp_app_tick(win_app_t app, uint32_t now_ms) {
    if (app == WIN_TASKS && (now_ms - g_tm_last_ms) >= 500U) {
        g_tm_last_ms = now_ms;
        return true;
    }
    if (app == WIN_WMP && g_wmp_playing && (now_ms - g_wmp_last_ms) >= 120U) {
        if (!hda_is_playing()) hda_play_track(g_wmp_track);
        g_wmp_last_ms = now_ms;
        g_wmp_pos = (g_wmp_pos + 1) % 100;
        if (g_wmp_pos == 0) {
            g_wmp_track = (g_wmp_track + 1) % 4;
            hda_play_track(g_wmp_track);
        }
        return true;
    }
    if (app == WIN_MOVIEMAKER && g_mm_playing && (now_ms - g_mm_last_ms) >= 90U) {
        g_mm_last_ms = now_ms;
        g_mm_pos += 3;
        if (g_mm_pos > 100) { g_mm_pos = 0; g_mm_clip = (g_mm_clip + 1) % 3; }
        return true;
    }
    if (app == WIN_SOUNDREC && g_sr_mode != 0 && (now_ms - g_sr_last_ms) >= 1000U) {
        g_sr_last_ms = now_ms;
        if (g_sr_sec < 60) g_sr_sec++;
        else g_sr_mode = 0;
        return true;
    }
    if (app == WIN_DEFRAG && g_df_running && (now_ms - g_df_last_ms) >= 160U) {
        g_df_last_ms = now_ms;
        if (g_df_pct < 100) {
            g_df_pct += 4;
            if (g_df_pct > 100) g_df_pct = 100;
            int idx = (g_df_pct * 48) / 100;
            for (int i = 0; i < idx && i < 48; i++) g_df_map[i] = 1;
        } else {
            g_df_running = false;
        }
        return true;
    }
    if (app == WIN_PINBALL && (now_ms - g_pb_last_ms) >= 40U) {
        g_pb_last_ms = now_ms;
        for (int i = 0; i < 3; i++) if (g_pb_flash[i] > 0) g_pb_flash[i]--;
        if (!g_pb_launched || g_pb_over) return false;

        g_pb_bx += g_pb_vx;
        g_pb_by += g_pb_vy;
        if (g_pb_vy < 10) g_pb_vy += 1; /* gravity */

        /* Wall bounces (window 460x440, inner playfield x=24..420, y=42..380) */
        if (g_pb_bx < 26) { g_pb_bx = 26; g_pb_vx = -g_pb_vx; }
        if (g_pb_bx > 420) { g_pb_bx = 420; g_pb_vx = -g_pb_vx; }
        if (g_pb_by < 44) { g_pb_by = 44; g_pb_vy = -g_pb_vy; }

        /* Bumper collisions */
        static const int bx[3] = {140, 280, 210};
        static const int by[3] = {110, 110, 180};
        for (int i = 0; i < 3; i++) {
            int dx = g_pb_bx - bx[i], dy = g_pb_by - by[i];
            if (dx * dx + dy * dy < 30 * 30) {
                g_pb_score += 100;
                hda_play_sfx(880, 50);
                g_pb_flash[i] = 6;
                g_pb_vx = (dx >= 0) ? 6 : -6;
                g_pb_vy = (dy >= 0) ? 7 : -9;
            }
        }

        /* Flipper bounce */
        if (g_pb_by >= 332 && g_pb_by <= 360) {
            if (g_pb_bx >= 108 && g_pb_bx <= 198 && (g_pb_lflip || g_pb_vy > 0)) {
                g_pb_vy = g_pb_lflip ? -13 : -9;
                g_pb_vx = 3;
                g_pb_score += 20;
                hda_play_sfx(440, 25);
            } else if (g_pb_bx >= 248 && g_pb_bx <= 340 && (g_pb_rflip || g_pb_vy > 0)) {
                g_pb_vy = g_pb_rflip ? -13 : -9;
                g_pb_vx = -3;
                g_pb_score += 20;
                hda_play_sfx(523, 25);
            }
        }

            /* Drain */
        if (g_pb_by > 382) {
            g_pb_balls--;
            if (g_pb_balls <= 0) g_pb_over = true;
            pb_reset_ball();
        }
        return true;
    }
    return false;
}

#ifdef AEX_APP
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
    .win_w       = 460,
    .win_h       = 340,
    .title       = "Programas XP Aether",
    .reserved    = { 0, 0 },
};

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_aex_api = api;
    const aex_call_t *call = (const aex_call_t *)ptr;
    switch (op) {
        case AEX_OP_INIT:
            return 1;
        case AEX_OP_META:
            if (!call) return 0;
            xp_app_get_meta((win_app_t)call->id, (char *)call->out_ptr, call->out_w, call->out_h);
            return 1;
        case AEX_OP_DRAW:
            if (!call) return 0;
            xp_app_draw((win_app_t)call->id, a, b, c, d);
            return 1;
        case AEX_OP_MOUSE:
            if (!call) return 0;
            return xp_app_handle_mouse((win_app_t)call->id, a, b, c, d, (const mouse_state_t *)call->ptr) ? 1 : 0;
        case AEX_OP_KEY:
            return xp_app_handle_key((win_app_t)(call ? call->id : b), (uint8_t)a) ? 1 : 0;
        case AEX_OP_TICK:
            return xp_app_tick((win_app_t)(call ? call->id : b), (uint32_t)a) ? 1 : 0;
        default:
            return 0;
    }
}
#endif
