/*
 * Aether-x86 OS v2.0 - Full-Screen VGA Text Editor Implementation
 */
#include "editor.h"
#include "ramfs.h"
#include "fat32.h"
#include "vga.h"
#include "keyboard.h"
#include "string.h"

static char g_buf[RAMFS_MAX_CONTENT];
static uint32_t g_len = 0;
static uint32_t g_cur = 0;
static bool g_dirty = false;

static void editor_render(const char *filename) {
    const vga_theme_t *t = vga_get_theme();
    uint8_t txt_attr = vga_attr(t->fg, t->bg);
    uint8_t num_attr = vga_attr(VGA_DARK_GREY, t->bg);
    uint8_t bar_attr = vga_attr(t->bar_fg, t->bar_bg);

    /* Top header */
    for (int c = 0; c < VGA_WIDTH; c++) vga_put_cell(0, c, ' ', bar_attr);
    const char *title = " Aether Edit: ";
    int col = 0;
    while (title[col]) { vga_put_cell(0, col, title[col], bar_attr); col++; }
    for (int i = 0; filename[i] && col < 50; i++) vga_put_cell(0, col++, filename[i], bar_attr);
    if (g_dirty) {
        const char *m = " [MODIFICADO]";
        for (int i = 0; m[i] && col < 79; i++) vga_put_cell(0, col++, m[i], bar_attr);
    }

    /* Clear body rows 1..23 */
    for (int r = 1; r < 24; r++) {
        for (int c = 0; c < VGA_WIDTH; c++) vga_put_cell(r, c, ' ', txt_attr);
    }

    int row = 1;
    col = 4;
    int line_no = 1;
    int cur_row = 1, cur_col = 4;

    /* Draw line 1 number */
    char nb[8];
    k_utoa((uint32_t)line_no, nb, 10);
    for (int i = 0; nb[i] && i < 3; i++) vga_put_cell(row, i, nb[i], num_attr);

    for (uint32_t i = 0; i <= g_len; i++) {
        if (i == g_cur) { cur_row = row; cur_col = col; }
        if (i == g_len) break;
        char ch = g_buf[i];
        if (ch == '\n') {
            row++;
            col = 4;
            line_no++;
            if (row >= 24) break;
            k_utoa((uint32_t)line_no, nb, 10);
            for (int k = 0; nb[k] && k < 3; k++) vga_put_cell(row, k, nb[k], num_attr);
        } else {
            if (col < VGA_WIDTH && row < 24) {
                vga_put_cell(row, col, ch, txt_attr);
            }
            col++;
            if (col >= VGA_WIDTH) {
                row++;
                col = 4;
                if (row >= 24) break;
            }
        }
    }

    /* Bottom status bar */
    for (int c = 0; c < VGA_WIDTH; c++) vga_put_cell(24, c, ' ', bar_attr);
    const char *help = " Ctrl+S: Salvar | Ctrl+Q / ESC: Sair | Bytes: ";
    int bc = 0;
    while (help[bc]) { vga_put_cell(24, bc, help[bc], bar_attr); bc++; }
    k_utoa(g_len, nb, 10);
    for (int i = 0; nb[i] && bc < 79; i++) vga_put_cell(24, bc++, nb[i], bar_attr);

    if (cur_row >= 24) cur_row = 23;
    if (cur_col >= VGA_WIDTH) cur_col = VGA_WIDTH - 1;
    vga_set_cursor(cur_row, cur_col);
}

void editor_open(const char *filename) {
    if (!filename || !filename[0]) {
        vga_puts_color("Uso: edit <nome_arquivo>\n", vga_get_theme()->warn);
        return;
    }

    memset(g_buf, 0, sizeof(g_buf));
    g_len = 0;
    if (fat32_is_mounted()) {
        uint32_t got = 0;
        if (fat32_read_file(filename, g_buf, RAMFS_MAX_CONTENT - 1U, &got)) {
            g_len = got;
        }
    } else {
        int idx = ramfs_find(filename);
        if (idx >= 0) {
            const ramfs_file_t *f = ramfs_get(idx);
            memcpy(g_buf, f->data, f->size);
            g_len = f->size;
        }
    }
    g_cur = g_len;
    g_dirty = false;

    vga_set_statusbar_enabled(false);
    vga_enable_cursor(true);

    for (;;) {
        editor_render(filename);
        uint8_t k = kbd_getc();

        if (k == KEY_CTRL_Q || k == KEY_ESC) {
            break;
        } else if (k == KEY_CTRL_S) {
            bool saved = false;
            if (fat32_is_mounted()) {
                saved = fat32_write_file(filename, g_buf, g_len);
                if (!saved) {
                    const vga_theme_t *t = vga_get_theme();
                    vga_set_statusbar_enabled(true);
                    vga_clear();
                    vga_puts_color("[DISCO] Erro ao salvar no FAT32: ", t->err);
                    vga_puts(fat32_get_last_err());
                    vga_puts("\nPressione qualquer tecla para voltar ao editor...\n");
                    (void)kbd_getc();
                    vga_set_statusbar_enabled(false);
                }
            } else {
                saved = ramfs_write(filename, g_buf, g_len, false);
            }
            if (saved) g_dirty = false;
        } else if (k == KEY_LEFT) {
            if (g_cur > 0) g_cur--;
        } else if (k == KEY_RIGHT) {
            if (g_cur < g_len) g_cur++;
        } else if (k == KEY_HOME) {
            while (g_cur > 0 && g_buf[g_cur - 1] != '\n') g_cur--;
        } else if (k == KEY_END) {
            while (g_cur < g_len && g_buf[g_cur] != '\n') g_cur++;
        } else if (k == '\b') {
            if (g_cur > 0) {
                memmove(g_buf + g_cur - 1, g_buf + g_cur, g_len - g_cur);
                g_cur--;
                g_len--;
                g_buf[g_len] = '\0';
                g_dirty = true;
            }
        } else if (k == KEY_DEL) {
            if (g_cur < g_len) {
                memmove(g_buf + g_cur, g_buf + g_cur + 1, g_len - g_cur - 1);
                g_len--;
                g_buf[g_len] = '\0';
                g_dirty = true;
            }
        } else if (k == '\n' || k == '\t' || k_isprint((char)k)) {
            if (g_len < RAMFS_MAX_CONTENT - 2) {
                char ins = (k == '\t') ? ' ' : (char)k;
                memmove(g_buf + g_cur + 1, g_buf + g_cur, g_len - g_cur);
                g_buf[g_cur++] = ins;
                g_len++;
                g_buf[g_len] = '\0';
                g_dirty = true;
            }
        }
    }

    vga_set_statusbar_enabled(true);
    vga_clear();
}
