/*
 * Aether-x86 OS v2.5 (Compaq Presario C700 Edition) - Desktop Environment
 * Interactive 80x25 VGA Color Desktop with App Grid, Games Launcher,
 * OTA Auto-Updater Center, Settings/Power Menu & Live Network Polling.
 */
#include "desktop.h"
#include "vga.h"
#include "keyboard.h"
#include "timer.h"
#include "cpu.h"
#include "pci.h"
#include "power.h"
#include "net.h"
#include "usb_net.h"
#include "ramfs.h"
#include "editor.h"
#include "apps.h"
#include "updater.h"
#include "string.h"

typedef struct {
    const char *key;
    const char *title;
    const char *sub;
    const char *icon;
    uint8_t     accent;
} desk_icon_t;

static const desk_icon_t g_icons[10] = {
    { "1", "Navegador",   "Web HTTP",     "(@)", VGA_LIGHT_CYAN  },
    { "2", "Arquivos",    "RAMFS Explorer","[#]", VGA_YELLOW      },
    { "3", "Bloco Notas", "Editor Texto", "[=]", VGA_WHITE       },
    { "4", "Calculadora", "Math & Hex",   "[+]", VGA_LIGHT_GREEN },
    { "5", "Agenda",      "Cal + Relog.", "[T]", VGA_LIGHT_CYAN  },
    { "6", "Monitor PC",  "CPU / Rede",   "[%]", VGA_LIGHT_GREEN },
    { "7", "Jogos",       "7 Apps/Jogos", "[*]", VGA_LIGHT_RED   },
    { "8", "Update OTA",  "Auto-Update",  "[^]", VGA_YELLOW      },
    { "9", "Terminal",    "Shell aether", "[>]", VGA_LIGHT_GREEN },
    { "0", "Sistema",     "Tema/Deslig.", "[P]", VGA_LIGHT_GREY  },
};

static void d_fill(int r0, int c0, int r1, int c1, char ch, uint8_t attr) {
    for (int r = r0; r <= r1; r++) {
        for (int c = c0; c <= c1; c++) {
            vga_put_cell(r, c, ch, attr);
        }
    }
}

static void d_text(int row, int col, const char *s, uint8_t attr, int maxc) {
    if (!s) return;
    for (int i = 0; s[i] && i < maxc && (col + i) < VGA_WIDTH; i++) {
        vga_put_cell(row, col + i, s[i], attr);
    }
}

static void d_box(int r0, int c0, int r1, int c1, const char *title, uint8_t battr, uint8_t tattr) {
    vga_put_cell(r0, c0, (char)0xDA, battr);
    vga_put_cell(r0, c1, (char)0xBF, battr);
    vga_put_cell(r1, c0, (char)0xC0, battr);
    vga_put_cell(r1, c1, (char)0xD9, battr);
    for (int c = c0 + 1; c < c1; c++) {
        vga_put_cell(r0, c, (char)0xC4, battr);
        vga_put_cell(r1, c, (char)0xC4, battr);
    }
    for (int r = r0 + 1; r < r1; r++) {
        vga_put_cell(r, c0, (char)0xB3, battr);
        vga_put_cell(r, c1, (char)0xB3, battr);
    }
    if (title && title[0]) {
        int col = c0 + 2;
        vga_put_cell(r0, col++, ' ', tattr);
        for (int i = 0; title[i] && col < c1 - 2; i++) {
            vga_put_cell(r0, col++, title[i], tattr);
        }
        vga_put_cell(r0, col, ' ', tattr);
    }
}

static bool d_prompt(const char *title, char *out, int max_len) {
    uint8_t win = vga_attr(VGA_WHITE, VGA_BLUE);
    uint8_t inp = vga_attr(VGA_YELLOW, VGA_BLACK);
    d_fill(10, 10, 14, 69, ' ', win);
    d_box(10, 10, 14, 69, title, vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

    int len = (int)k_strlen(out);
    vga_enable_cursor(true);
    for (;;) {
        d_fill(12, 12, 12, 67, ' ', inp);
        d_text(12, 13, out, inp, 53);
        vga_set_cursor(12, 13 + (len < 52 ? len : 52));
        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == KEY_CTRL_C) {
            vga_enable_cursor(false);
            return false;
        }
        if (k == '\n') {
            vga_enable_cursor(false);
            return true;
        }
        if (k == '\b' && len > 0) {
            out[--len] = '\0';
        } else if (k_isprint((char)k) && len < max_len - 1) {
            out[len++] = (char)k;
            out[len] = '\0';
        }
    }
}

static void open_games_modal(void) {
    static const char *names[7] = {
        "[1] Aether Snake (Cobrinha)",
        "[2] Aether Pong vs CPU",
        "[3] Campo Minado (Minesweeper)",
        "[4] Jogo da Velha vs CPU",
        "[5] Paint VGA (Desenho)",
        "[6] Piano PC Speaker",
        "[7] Matrix Digital Rain"
    };
    int sel = 0;
    for (;;) {
        uint8_t win = vga_attr(VGA_WHITE, VGA_BLUE);
        d_fill(5, 18, 19, 61, ' ', win);
        d_box(5, 18, 19, 61, "Central de Jogos & Diversao", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));
        for (int i = 0; i < 7; i++) {
            uint8_t a = (i == sel) ? vga_attr(VGA_BLACK, VGA_YELLOW) : win;
            d_fill(7 + i, 21, 7 + i, 58, ' ', a);
            d_text(7 + i, 22, names[i], a, 35);
        }
        d_text(16, 21, "Setas / 1-7: Escolher | Enter: Jogar", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 38);
        d_text(17, 21, "ESC: Fechar janela", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 30);

        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == KEY_UP && sel > 0) sel--;
        else if (k == KEY_DOWN && sel < 6) sel++;
        else if (k >= '1' && k <= '7') { sel = k - '1'; goto launch_game; }
        else if (k == '\n' || k == ' ') {
launch_game:
            switch (sel) {
                case 0: app_snake(); break;
                case 1: app_pong(); break;
                case 2: app_minesweeper(); break;
                case 3: app_tictactoe(); break;
                case 4: app_paint(); break;
                case 5: app_piano(); break;
                case 6: app_matrix(); break;
            }
            vga_set_statusbar_enabled(false);
            vga_enable_cursor(false);
            break;
        }
    }
}

static void open_updater_modal(void) {
    for (;;) {
        const net_config_t *nc = net_get_config();
        const ota_info_t *info = updater_get_last();
        uint8_t win = vga_attr(VGA_WHITE, VGA_BLUE);

        d_fill(4, 9, 20, 70, ' ', win);
        d_box(4, 9, 20, 70, "Central de Atualizacoes (OTA Internet)", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

        d_text(6, 12, "Versao Atual: Aether-x86 v" AETHER_VERSION_STR " (C700)", vga_attr(VGA_LIGHT_GREEN, VGA_BLUE), 50);

        char netline[56];
        if (!nc->nic_present) k_strcpy(netline, "Rede: Nenhuma NIC ativa (use C p/ USB)");
        else if (!net_link_up()) k_strcpy(netline, "Rede: Cabo RJ-45 OFF (use C p/ Ancoragem USB)");
        else if (nc->ip == 0) k_strcpy(netline, "Rede: Link OK (sem IP - aperte D p/ DHCP)");
        else {
            char ipb[20];
            k_format_ip(nc->ip, ipb);
            k_strcpy(netline, "Rede: ONLINE (");
            k_strcat(netline, ipb);
            k_strcat(netline, ")");
        }
        d_text(7, 12, netline, net_link_up() && nc->ip ? vga_attr(VGA_LIGHT_GREEN, VGA_BLUE) : vga_attr(VGA_YELLOW, VGA_BLUE), 56);

        d_text(9, 12, "Auto-Verificar ao conectar Internet:", win, 40);
        d_text(9, 51, updater_is_auto_enabled() ? "[LIGADO]" : "[DESLIGADO]",
               updater_is_auto_enabled() ? vga_attr(VGA_LIGHT_GREEN, VGA_BLUE) : vga_attr(VGA_LIGHT_RED, VGA_BLUE), 15);

        d_text(11, 12, "Servidor OTA:", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 15);
        d_fill(12, 12, 12, 67, ' ', vga_attr(VGA_YELLOW, VGA_BLACK));
        d_text(12, 13, updater_get_url(), vga_attr(VGA_LIGHT_GREEN, VGA_BLACK), 52);

        d_text(14, 12, "Status: ", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), 10);
        d_text(14, 20, info->last_msg, win, 48);

        d_text(16, 12, "[Enter/V] Verificar & Atualizar (Auto-Reinicia!)", vga_attr(VGA_YELLOW, VGA_BLUE), 55);
        d_text(17, 12, "[A] Auto-Check   [U] Alterar URL   [D] DHCP", win, 55);
        d_text(18, 12, "[C] Ancoragem USB Celular (EHCI)   [ESC] Voltar", vga_attr(VGA_LIGHT_GREEN, VGA_BLUE), 55);

        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == 'a' || k == 'A') {
            updater_set_auto_enabled(!updater_is_auto_enabled());
        } else if (k == 'u' || k == 'U') {
            char tmp[128];
            k_strncpy(tmp, updater_get_url(), sizeof(tmp));
            if (d_prompt("URL do Manifesto OTA (HTTP):", tmp, sizeof(tmp)) && tmp[0]) {
                updater_set_url(tmp);
            }
        } else if (k == 'c' || k == 'C') {
            vga_set_statusbar_enabled(true);
            vga_enable_cursor(true);
            vga_clear();
            if (net_try_usb_tether(true)) {
                net_dhcp_discover(true);
            }
            vga_puts("\n[Pressione qualquer tecla]");
            kbd_getc();
            vga_set_statusbar_enabled(false);
            vga_enable_cursor(false);
        } else if (k == 'd' || k == 'D') {
            vga_set_statusbar_enabled(true);
            vga_enable_cursor(true);
            vga_clear();
            net_dhcp_discover(true);
            vga_puts("\n[Pressione qualquer tecla]");
            kbd_getc();
            vga_set_statusbar_enabled(false);
            vga_enable_cursor(false);
        } else if (k == '\n' || k == 'v' || k == 'V') {
            vga_set_statusbar_enabled(true);
            vga_enable_cursor(true);
            vga_clear();
            updater_run(true, true);
            vga_puts("\n[Pressione qualquer tecla para voltar]");
            kbd_getc();
            vga_set_statusbar_enabled(false);
            vga_enable_cursor(false);
        }
    }
}

static void open_system_modal(bool *out_reboot, bool *out_shutdown) {
    static const char *themes[6] = {"emerald", "ocean", "amber", "matrix", "classic", "light"};
    int t_idx = 0;
    const char *cur_t = vga_get_theme()->name;
    for (int i = 0; i < 6; i++) if (k_strcmp(themes[i], cur_t) == 0) t_idx = i;

    for (;;) {
        uint8_t win = vga_attr(VGA_WHITE, VGA_BLUE);
        d_fill(6, 17, 18, 62, ' ', win);
        d_box(6, 17, 18, 62, "Configuracoes & Energia", vga_attr(VGA_LIGHT_CYAN, VGA_BLUE), vga_attr(VGA_YELLOW, VGA_BLUE));

        d_text(8, 20, "[1] Trocar Tema Visual: ", win, 26);
        d_text(8, 45, vga_get_theme()->name, vga_attr(VGA_YELLOW, VGA_BLUE), 12);

        d_text(10, 20, "[2] Teclado PS/2: ", win, 20);
        d_text(10, 45, kbd_get_keymap(), vga_attr(VGA_LIGHT_GREEN, VGA_BLUE), 12);

        d_text(12, 20, "[3] Teste de Som (PC Speaker)", win, 38);
        d_text(14, 20, "[R] Reiniciar Notebook", vga_attr(VGA_YELLOW, VGA_BLUE), 36);
        d_text(15, 20, "[S] Desligar (ACPI / HLT)", vga_attr(VGA_LIGHT_RED, VGA_BLUE), 36);
        d_text(17, 20, "ESC: Fechar janela", vga_attr(VGA_LIGHT_GREY, VGA_BLUE), 30);

        uint8_t k = kbd_getc();
        if (k == KEY_ESC || k == 'q' || k == 'Q') break;
        if (k == '1') {
            t_idx = (t_idx + 1) % 6;
            vga_set_theme(themes[t_idx]);
            vga_set_statusbar_enabled(false);
        } else if (k == '2') {
            kbd_set_keymap(k_strcmp(kbd_get_keymap(), "br") == 0 ? "us" : "br");
        } else if (k == '3') {
            speaker_boot_chime();
        } else if (k == 'r' || k == 'R') {
            *out_reboot = true;
            return;
        } else if (k == 's' || k == 'S') {
            *out_shutdown = true;
            return;
        }
    }
}

static void draw_desktop(int sel) {
    const vga_theme_t *t = vga_get_theme();
    const cpu_info_t *ci = cpu_get_info();
    const net_config_t *nc = net_get_config();
    const ota_info_t *ota = updater_get_last();

    uint8_t wall_bg  = t->bg;
    uint8_t top_attr = vga_attr(t->bar_fg, t->bar_bg);
    uint8_t card_bg  = (wall_bg == VGA_BLUE) ? VGA_BLACK : VGA_BLUE;
    uint8_t card_fg  = VGA_WHITE;

    /* Clear canvas */
    d_fill(0, 0, 24, 79, ' ', vga_attr(VGA_LIGHT_GREY, wall_bg));

    /* Subtle wallpaper grid dots */
    for (int r = 1; r < 24; r += 2) {
        for (int c = 2; c < 78; c += 6) {
            vga_put_cell(r, c, '.', vga_attr(VGA_DARK_GREY, wall_bg));
        }
    }

    /* Top Taskbar (Row 0) */
    d_fill(0, 0, 0, 79, ' ', top_attr);
    d_text(0, 1, "[F1 Menu]  Aether OS v" AETHER_VERSION_STR " Desktop [C700]", top_attr, 45);

    rtc_time_t rt; rtc_read(&rt);
    char tb[12], right[38];
    rtc_format_time(&rt, tb);
    if (nc->ip != 0) {
        char ipb[20]; k_format_ip(nc->ip, ipb);
        k_strcpy(right, ipb);
    } else if (net_link_up()) {
        k_strcpy(right, "NET READY");
    } else {
        k_strcpy(right, "OFFLINE");
    }
    k_strcat(right, " | ");
    k_strcat(right, tb);
    int rcol = 79 - (int)k_strlen(right);
    if (rcol < 46) rcol = 46;
    d_text(0, rcol, right, top_attr, 33);

    /* Hardware summary banner (Row 2) */
    char hw[76], mhzs[12], rams[12];
    k_utoa(ci->est_mhz, mhzs, 10);
    k_utoa(ci->ram_usable_kb / 1024U, rams, 10);
    k_strcpy(hw, "CPU: ");
    {
        int avail = 36;
        char cshort[38];
        k_strncpy(cshort, ci->brand, (size_t)avail);
        k_strcat(hw, cshort);
    }
    k_strcat(hw, " ("); k_strcat(hw, mhzs); k_strcat(hw, "MHz) | RAM: ");
    k_strcat(hw, rams); k_strcat(hw, "MB");
    d_text(2, 2, hw, vga_attr(t->accent, wall_bg), 76);

    /* Draw 2x5 Desktop App Grid (Rows 4..18) */
    for (int i = 0; i < 10; i++) {
        int gr = i / 5;
        int gc = i % 5;
        int r0 = 4 + gr * 8;
        int c0 = 2 + gc * 15;
        int r1 = r0 + 6;
        int c1 = c0 + 13;

        bool active = (i == sel);
        uint8_t fill_a = active ? vga_attr(VGA_BLACK, VGA_YELLOW) : vga_attr(card_fg, card_bg);
        uint8_t bord_a = active ? vga_attr(VGA_WHITE, VGA_YELLOW) : vga_attr(g_icons[i].accent, card_bg);
        uint8_t sub_a  = active ? vga_attr(VGA_BLUE, VGA_YELLOW)  : vga_attr(VGA_LIGHT_GREY, card_bg);

        d_fill(r0, c0, r1, c1, ' ', fill_a);
        d_box(r0, c0, r1, c1, g_icons[i].key, bord_a, bord_a);

        d_text(r0 + 2, c0 + 5, g_icons[i].icon, active ? vga_attr(VGA_BLUE, VGA_YELLOW) : vga_attr(g_icons[i].accent, card_bg), 4);
        d_text(r0 + 4, c0 + 1, g_icons[i].title, fill_a, 12);
        d_text(r0 + 5, c0 + 1, g_icons[i].sub, sub_a, 12);
    }

    /* Update / Internet Status Strip (Row 21) */
    uint8_t sbar = vga_attr(VGA_WHITE, card_bg);
    d_fill(21, 2, 22, 77, ' ', sbar);
    d_text(21, 4, "Update OTA: ", vga_attr(VGA_LIGHT_CYAN, card_bg), 14);
    d_text(21, 16, ota->last_msg, sbar, 60);
    d_text(22, 4, "Dica: Cabo RJ-45 ou Ancoragem USB do celular (F5 -> C ou 'usb').",
           vga_attr(VGA_LIGHT_GREY, card_bg), 72);

    /* Bottom Dock Bar (Row 24) */
    d_fill(24, 0, 24, 79, ' ', top_attr);
    d_text(24, 1, "Setas/0-9: Abrir | F5: Update/USB Celular | F1: Config | T: Terminal", top_attr, 78);
}

static bool launch_app_index(int idx) {
    bool do_reboot = false, do_shutdown = false;
    switch (idx) {
        case 0:
            app_browser(NULL);
            break;
        case 1:
            app_file_manager();
            break;
        case 2:
            vga_set_statusbar_enabled(true);
            vga_enable_cursor(true);
            editor_open("NOTAS.TXT");
            break;
        case 3:
            app_calc_gui();
            break;
        case 4:
            app_calendar();
            break;
        case 5:
            app_sys_monitor();
            break;
        case 6:
            open_games_modal();
            break;
        case 7:
            open_updater_modal();
            break;
        case 8:
            /* Return true to drop into Terminal shell */
            return true;
        case 9:
            open_system_modal(&do_reboot, &do_shutdown);
            if (do_reboot) power_reboot();
            if (do_shutdown) power_shutdown();
            break;
    }
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);
    return false;
}

void desktop_run(void) {
    vga_set_statusbar_enabled(false);
    vga_enable_cursor(false);

    int sel = 0;
    uint32_t last_sec = 0xFFFFFFFFU;
    uint32_t last_usb_ms = 0;
    uint32_t dhcp_next_ms = 0;
    uint8_t  dhcp_fails = 0;
    bool dirty = true;

    for (;;) {
        usb_hid_poll();
        net_poll();

        uint32_t now_ms = timer_get_ms();
        if ((now_ms - last_usb_ms) >= 3000U) {
            last_usb_ms = now_ms;
            net_background_tick();

            if (!net_link_up()) {
                dhcp_fails = 0;
                dhcp_next_ms = 0;
            } else if (net_get_config()->nic_present && net_get_config()->ip == 0 &&
                       (dhcp_next_ms == 0 || (int32_t)(now_ms - dhcp_next_ms) >= 0)) {
                if (net_dhcp_discover(false)) {
                    dhcp_fails = 0;
                    dhcp_next_ms = 0;
                } else {
                    static const uint32_t backoff_ms[3] = { 8000U, 20000U, 45000U };
                    uint32_t wait_ms = backoff_ms[dhcp_fails < 3 ? dhcp_fails : 2];
                    if (dhcp_fails < 3) dhcp_fails++;
                    dhcp_next_ms = timer_get_ms() + wait_ms;
                }
                dirty = true;
            }
        }

        uint32_t sec = timer_get_seconds();
        if (sec != last_sec) {
            last_sec = sec;
            dirty = true;
        }

        if (dirty) {
            draw_desktop(sel);
            dirty = false;
        }

        if (!kbd_has_key()) {
            power_idle_hlt();
            continue;
        }

        uint8_t k = kbd_getc_nonblock();
        if (k == KEY_LEFT && (sel % 5) > 0) { sel--; dirty = true; }
        else if (k == KEY_RIGHT && (sel % 5) < 4) { sel++; dirty = true; }
        else if (k == KEY_UP && sel >= 5) { sel -= 5; dirty = true; }
        else if (k == KEY_DOWN && sel < 5) { sel += 5; dirty = true; }
        else if (k == '\t') { sel = (sel + 1) % 10; dirty = true; }
        else if (k >= '1' && k <= '9') {
            sel = k - '1';
            if (launch_app_index(sel)) break;
            dirty = true;
        } else if (k == '0') {
            sel = 9;
            if (launch_app_index(sel)) break;
            dirty = true;
        } else if (k == 't' || k == 'T' || k == KEY_ESC) {
            break; /* Drop cleanly to Terminal */
        } else if (k == 'u' || k == 'U' || k == KEY_F5) {
            open_updater_modal();
            dirty = true;
        } else if (k == KEY_F1) {
            bool r = false, s = false;
            open_system_modal(&r, &s);
            if (r) power_reboot();
            if (s) power_shutdown();
            dirty = true;
        } else if (k == '\n' || k == ' ') {
            if (launch_app_index(sel)) break;
            dirty = true;
        }
    }

    vga_enable_cursor(true);
    vga_set_statusbar_enabled(true);
    vga_clear();
}
