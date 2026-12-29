/*
 * Aether-x86 OS v3.14 - External Studio & Classic Games Suite (STUDIO.AEX)
 * Extracted completely outside kernel.bin:
 *   - WIN_PAINT : AetherPaint 32-bit (brush, eraser, flood fill, shapes, undo, BMP export)
 *   - WIN_MINES : Campo Minado (12x9, flags, flood reveal)
 *   - WIN_VELHA : Jogo da Velha vs CPU
 */
#include "aex_abi.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define PAINT_W    224
#define PAINT_H    136
#define PAINT_UNDO 4
#define MW_COLS    12
#define MW_ROWS    9

static const aex_api_t *g_api = NULL;

/* ---------------- Minesweeper ---------------- */
static uint8_t g_mw_mine[MW_ROWS][MW_COLS];
static uint8_t g_mw_vis[MW_ROWS][MW_COLS]; /* 0=hid, 1=open, 2=flag */
static bool    g_mw_over = false;
static bool    g_mw_won  = false;
static bool    g_mw_init = false;

/* ---------------- Tic-Tac-Toe ---------------- */
static char g_ttt[9];
static int  g_ttt_state = 0; /* 0=play, 1=X won, 2=O won, 3=draw */
static int  g_ttt_w = 0, g_ttt_l = 0, g_ttt_d = 0;
static bool g_ttt_init = false;

/* ---------------- Paint 32-bit ---------------- */
static uint8_t (*g_paint_canvas)[PAINT_W] = NULL;
static uint8_t  g_paint_color   = 1;
static int      g_paint_brush   = 1;
static uint8_t  g_paint_tool    = 0; /* 0=Lapis, 1=Apagar, 2=Balde, 3=Linha, 4=Retang, 5=Circulo */
static bool     g_paint_shaping = false;
static int      g_paint_sx = 0, g_paint_sy = 0, g_paint_ex = 0, g_paint_ey = 0;
static char     g_paint_msg[64] = "Desenhe ou salve DESENHO.BMP no FAT32.";
static bool     g_paint_init    = false;
static uint8_t *g_paint_undo    = NULL;
static int      g_undo_top = 0, g_undo_count = 0;

static const uint32_t g_palette[12] = {
    RGB(255, 255, 255), RGB(15, 23, 42),   RGB(220, 38, 38),  RGB(22, 163, 74),
    RGB(37, 99, 235),   RGB(234, 179, 8),  RGB(217, 70, 239), RGB(6, 182, 212),
    RGB(249, 115, 22),  RGB(148, 163, 184),RGB(120, 53, 15),  RGB(244, 114, 182)
};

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
    .win_w       = 520,
    .win_h       = 400,
    .title       = "AetherPaint 32-bit",
    .reserved    = { 0, 0 },
};

static void draw_ui_btn(int x, int y, int w, int h, const char *lbl, uint32_t bg, uint32_t fg) {
    g_api->gfx_fill_rounded_rect(x, y, w, h, 3, bg);
    g_api->gfx_fill_grad_v_alpha(x + 1, y + 1, w - 2, h / 2, RGB(255, 255, 255), bg, 65);
    g_api->gfx_rect(x, y, w, h, RGB(130, 148, 168));
    int tw = (int)g_api->k_strlen(lbl) * 8;
    g_api->gfx_draw_text(x + (w - tw) / 2, y + (h - 16) / 2, lbl, fg);
}

/* ---------------- Minesweeper ---------------- */
static void mines_reset(void) {
    memset(g_mw_mine, 0, sizeof(g_mw_mine));
    memset(g_mw_vis, 0, sizeof(g_mw_vis));
    g_mw_over = false;
    g_mw_won  = false;
    g_mw_init = true;
    uint32_t seed = g_api->timer_get_ticks() ^ 0x5A31C7U;
    int placed = 0;
    while (placed < 16) {
        seed = seed * 1103515245U + 12345U;
        int r = (int)((seed >> 16) % MW_ROWS);
        seed = seed * 1103515245U + 12345U;
        int c = (int)((seed >> 16) % MW_COLS);
        if (!g_mw_mine[r][c]) { g_mw_mine[r][c] = 1; placed++; }
    }
}

static int mines_adj(int r, int c) {
    int n = 0;
    for (int dr = -1; dr <= 1; dr++) {
        for (int dc = -1; dc <= 1; dc++) {
            int nr = r + dr, nc = c + dc;
            if (nr >= 0 && nr < MW_ROWS && nc >= 0 && nc < MW_COLS && g_mw_mine[nr][nc]) n++;
        }
    }
    return n;
}

static void mines_reveal(int r, int c) {
    if (r < 0 || r >= MW_ROWS || c < 0 || c >= MW_COLS) return;
    if (g_mw_vis[r][c] != 0) return;
    g_mw_vis[r][c] = 1;
    if (g_mw_mine[r][c]) { g_mw_over = true; g_api->hda_play_sfx(140, 180); return; }
    if (mines_adj(r, c) == 0) {
        for (int dr = -1; dr <= 1; dr++)
            for (int dc = -1; dc <= 1; dc++)
                if (dr || dc) mines_reveal(r + dr, c + dc);
    }
    int hidden_safe = 0;
    for (int rr = 0; rr < MW_ROWS; rr++)
        for (int cc = 0; cc < MW_COLS; cc++)
            if (!g_mw_mine[rr][cc] && g_mw_vis[rr][cc] != 1) hidden_safe++;
    if (hidden_safe == 0) { g_mw_won = true; g_api->hda_play_sfx(880, 120); }
}

static void draw_app_mines(int cx, int cy, int cw, int ch) {
    if (!g_mw_init) mines_reset();
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(226, 232, 240));
    const char *st = g_mw_won ? "VITORIA!" : (g_mw_over ? "BOOM! Perdeu" : "Esq=Abrir Dir=Bandeira");
    uint32_t stc = g_mw_won ? RGB(21, 128, 61) : (g_mw_over ? RGB(185, 28, 28) : RGB(15, 23, 42));
    g_api->gfx_draw_text_bold(cx + 14, cy + 10, st, stc);
    draw_ui_btn(cx + cw - 92, cy + 6, 80, 24, "Novo Jogo", RGB(219, 234, 254), RGB(30, 58, 138));

    int ox = cx + 22, oy = cy + 40, cell = 25;
    for (int r = 0; r < MW_ROWS; r++) {
        for (int c = 0; c < MW_COLS; c++) {
            int bx = ox + c * cell, by = oy + r * cell;
            uint8_t v = g_mw_vis[r][c];
            if (v == 0 && !(g_mw_over && g_mw_mine[r][c])) {
                g_api->gfx_fill_rect(bx, by, cell - 2, cell - 2, RGB(148, 163, 184));
                g_api->gfx_rect(bx, by, cell - 2, cell - 2, RGB(241, 245, 249));
            } else if (v == 2) {
                g_api->gfx_fill_rect(bx, by, cell - 2, cell - 2, RGB(254, 226, 226));
                g_api->gfx_draw_text_bold(bx + 7, by + 3, "F", RGB(220, 38, 38));
            } else if (g_mw_mine[r][c]) {
                g_api->gfx_fill_rect(bx, by, cell - 2, cell - 2, RGB(239, 68, 68));
                g_api->gfx_draw_text_bold(bx + 7, by + 3, "*", RGB(255, 255, 255));
            } else {
                g_api->gfx_fill_rect(bx, by, cell - 2, cell - 2, RGB(248, 250, 252));
                int adj = mines_adj(r, c);
                if (adj > 0) {
                    char d[2] = { (char)('0' + adj), '\0' };
                    uint32_t dc = (adj == 1) ? RGB(37, 99, 235) : (adj == 2 ? RGB(22, 163, 74) : RGB(220, 38, 38));
                    g_api->gfx_draw_text_bold(bx + 7, by + 3, d, dc);
                }
            }
        }
    }
}

/* ---------------- Tic-Tac-Toe ---------------- */
static void ttt_reset(void) {
    for (int i = 0; i < 9; i++) g_ttt[i] = ' ';
    g_ttt_state = 0;
    g_ttt_init  = true;
}

static char ttt_winner(void) {
    static const int lines[8][3] = {
        {0,1,2},{3,4,5},{6,7,8},{0,3,6},{1,4,7},{2,5,8},{0,4,8},{2,4,6}
    };
    for (int i = 0; i < 8; i++) {
        char a = g_ttt[lines[i][0]];
        if (a != ' ' && a == g_ttt[lines[i][1]] && a == g_ttt[lines[i][2]]) return a;
    }
    return ' ';
}

static void draw_app_velha(int cx, int cy, int cw, int ch) {
    if (!g_ttt_init) ttt_reset();
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(241, 245, 249));
    char sc[48], b[8];
    g_api->k_strcpy(sc, "X=");
    g_api->k_utoa((uint32_t)g_ttt_w, b, 10); g_api->k_strcat(sc, b);
    g_api->k_strcat(sc, "  CPU=");
    g_api->k_utoa((uint32_t)g_ttt_l, b, 10); g_api->k_strcat(sc, b);
    g_api->k_strcat(sc, "  Emp=");
    g_api->k_utoa((uint32_t)g_ttt_d, b, 10); g_api->k_strcat(sc, b);
    g_api->gfx_draw_text_bold(cx + 18, cy + 12, sc, RGB(15, 23, 42));

    int ox = cx + 32, oy = cy + 44, sz = 68;
    for (int i = 0; i < 9; i++) {
        int r = i / 3, c = i % 3;
        int bx = ox + c * (sz + 4), by = oy + r * (sz + 4);
        g_api->gfx_fill_rect(bx, by, sz, sz, RGB(255, 255, 255));
        g_api->gfx_rect(bx, by, sz, sz, RGB(148, 163, 184));
        if (g_ttt[i] == 'X') g_api->gfx_draw_text_scale(bx + 24, by + 18, "X", RGB(37, 99, 235), 2);
        else if (g_ttt[i] == 'O') g_api->gfx_draw_text_scale(bx + 24, by + 18, "O", RGB(220, 38, 38), 2);
    }

    const char *msg = g_ttt_state == 1 ? "Voce Venceu!" :
                      g_ttt_state == 2 ? "CPU Venceu!" :
                      g_ttt_state == 3 ? "Empate!" : "Sua vez (X)";
    g_api->gfx_draw_text_bold(cx + 18, cy + ch - 30, msg, RGB(30, 58, 138));
    draw_ui_btn(cx + cw - 110, cy + ch - 34, 96, 26, "Nova Partida", RGB(219, 234, 254), RGB(30, 58, 138));
}

/* ---------------- Paint 32-bit ---------------- */
static void paint_snapshot(void) {
    size_t n = (size_t)PAINT_W * PAINT_H;
    if (!g_paint_undo) g_paint_undo = (uint8_t *)g_api->kmalloc(n * PAINT_UNDO);
    if (!g_paint_undo || !g_paint_canvas) return;
    memcpy(g_paint_undo + (size_t)g_undo_top * n, g_paint_canvas, n);
    g_undo_top = (g_undo_top + 1) % PAINT_UNDO;
    if (g_undo_count < PAINT_UNDO) g_undo_count++;
}

static void paint_undo(void) {
    size_t n = (size_t)PAINT_W * PAINT_H;
    if (!g_undo_count || !g_paint_canvas) return;
    g_undo_top = (g_undo_top + PAINT_UNDO - 1) % PAINT_UNDO;
    g_undo_count--;
    memcpy(g_paint_canvas, g_paint_undo + (size_t)g_undo_top * n, n);
}

static void paint_reset(void) {
    if (!g_paint_canvas) {
        g_paint_canvas = (uint8_t (*)[PAINT_W])g_api->kzalloc((size_t)PAINT_H * (size_t)PAINT_W);
        if (!g_paint_canvas) return;
    } else {
        memset(g_paint_canvas, 0, (size_t)PAINT_H * (size_t)PAINT_W);
    }
    g_paint_init = true;
}

static void paint_put_dot(int px, int py, uint8_t col, int rad) {
    for (int dy = -rad + 1; dy < rad; dy++) {
        for (int dx = -rad + 1; dx < rad; dx++) {
            int nx = px + dx, ny = py + dy;
            if (nx >= 0 && nx < PAINT_W && ny >= 0 && ny < PAINT_H) {
                g_paint_canvas[ny][nx] = col;
            }
        }
    }
}

static void paint_draw_line(int x0, int y0, int x1, int y1, uint8_t col, int rad) {
    int dx = x1 - x0; if (dx < 0) dx = -dx;
    int dy = y1 - y0; if (dy < 0) dy = -dy;
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;
    for (;;) {
        paint_put_dot(x0, y0, col, rad);
        if (x0 == x1 && y0 == y1) break;
        int e2 = err * 2;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx)  { err += dx; y0 += sy; }
    }
}

static void paint_draw_rect_outline(int x0, int y0, int x1, int y1, uint8_t col, int rad) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    paint_draw_line(x0, y0, x1, y0, col, rad);
    paint_draw_line(x0, y1, x1, y1, col, rad);
    paint_draw_line(x0, y0, x0, y1, col, rad);
    paint_draw_line(x1, y0, x1, y1, col, rad);
}

static void paint_circle(int cx, int cy, int ex, int ey, uint8_t col, int rad) {
    int d2 = (ex - cx) * (ex - cx) + (ey - cy) * (ey - cy), r = 0;
    while ((r + 1) * (r + 1) <= d2) r++;
    for (int x = r, y = 0, e = 1 - r; x >= y; y++) {
        for (int q = 0; q < 8; q++) {
            int a = (q & 4) ? y : x, b = (q & 4) ? x : y;
            paint_put_dot(cx + ((q & 1) ? -a : a), cy + ((q & 2) ? -b : b), col, rad);
        }
        if (e < 0) e += 2 * y + 3;
        else { x--; e += 2 * (y - x) + 3; }
    }
}

static void paint_flood_fill(int sx, int sy, uint8_t target, uint8_t repl) {
    if (sx < 0 || sx >= PAINT_W || sy < 0 || sy >= PAINT_H || target == repl) return;
    uint16_t *q = (uint16_t *)g_api->kmalloc(sizeof(uint16_t) * (size_t)PAINT_W * (size_t)PAINT_H);
    if (!q) return;
    int head = 0, tail = 0;
    g_paint_canvas[sy][sx] = repl;
    q[tail++] = (uint16_t)((sy << 8) | sx);
    while (head < tail) {
        uint16_t v = q[head++];
        int x = v & 0xFF, y = (v >> 8) & 0xFF;
        static const int dirs[4][2] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int d = 0; d < 4; d++) {
            int nx = x + dirs[d][0], ny = y + dirs[d][1];
            if (nx >= 0 && nx < PAINT_W && ny >= 0 && ny < PAINT_H &&
                g_paint_canvas[ny][nx] == target) {
                g_paint_canvas[ny][nx] = repl;
                q[tail++] = (uint16_t)((ny << 8) | nx);
            }
        }
    }
    g_api->kfree(q);
}

static void paint_save_bmp(void) {
    if (!g_api->fat32_is_mounted()) {
        g_api->k_strcpy(g_paint_msg, "Sem FAT32! Terminal: disks / mount 0");
        return;
    }
    fat32_vol_info_t vi;
    g_api->fat32_get_vol_info(&vi);
    if (g_api->disk_needs_confirmation(vi.dev_idx)) {
        g_api->k_strcpy(g_paint_msg, "HD protegido! Libere no Explorador.");
        return;
    }
    uint32_t img_bytes = (uint32_t)PAINT_W * (uint32_t)PAINT_H * 3U;
    uint32_t total = 54U + img_bytes;
    uint8_t *bmp = (uint8_t *)g_api->kzalloc(total);
    if (!bmp) { g_api->k_strcpy(g_paint_msg, "Sem memoria para gerar BMP."); return; }

    bmp[0] = 'B'; bmp[1] = 'M';
    bmp[2] = (uint8_t)(total & 0xFFU);         bmp[3] = (uint8_t)((total >> 8) & 0xFFU);
    bmp[4] = (uint8_t)((total >> 16) & 0xFFU); bmp[5] = (uint8_t)((total >> 24) & 0xFFU);
    bmp[10] = 54;
    bmp[14] = 40;
    bmp[18] = (uint8_t)(PAINT_W & 0xFF); bmp[19] = (uint8_t)((PAINT_W >> 8) & 0xFF);
    bmp[22] = (uint8_t)(PAINT_H & 0xFF); bmp[23] = (uint8_t)((PAINT_H >> 8) & 0xFF);
    bmp[26] = 1;
    bmp[28] = 24;
    bmp[34] = (uint8_t)(img_bytes & 0xFFU);         bmp[35] = (uint8_t)((img_bytes >> 8) & 0xFFU);
    bmp[36] = (uint8_t)((img_bytes >> 16) & 0xFFU); bmp[37] = (uint8_t)((img_bytes >> 24) & 0xFFU);

    uint32_t p = 54U;
    for (int y = PAINT_H - 1; y >= 0; y--) {
        for (int x = 0; x < PAINT_W; x++) {
            uint32_t rgb = g_palette[g_paint_canvas[y][x] % 12];
            bmp[p++] = (uint8_t)(rgb & 0xFFU);
            bmp[p++] = (uint8_t)((rgb >> 8) & 0xFFU);
            bmp[p++] = (uint8_t)((rgb >> 16) & 0xFFU);
        }
    }
    if (g_api->fat32_write_file("DESENHO.BMP", bmp, total)) {
        g_api->k_strcpy(g_paint_msg, "Salvo como DESENHO.BMP no FAT32!");
    } else {
        g_api->k_strncpy(g_paint_msg, g_api->fat32_get_last_err(), sizeof(g_paint_msg) - 1U);
    }
    g_api->kfree(bmp);
}

static void draw_app_paint(int cx, int cy, int cw, int ch) {
    if (!g_paint_init) paint_reset();
    g_api->gfx_fill_rect(cx, cy, cw, ch, RGB(226, 232, 240));
    for (int i = 0; i < 12; i++) {
        int sx = cx + 8 + i * 25;
        g_api->gfx_fill_rect(sx, cy + 6, 22, 22, g_palette[i]);
        g_api->gfx_rect(sx, cy + 6, 22, 22, (g_paint_color == i) ? RGB(239, 68, 68) : RGB(71, 85, 105));
    }
    draw_ui_btn(cx + cw - 196, cy + 5, 36, 24, g_paint_brush > 1 ? "G" : "P", RGB(241, 245, 249), RGB(15, 23, 42));
    draw_ui_btn(cx + cw - 154, cy + 5, 62, 24, "Limpar", RGB(254, 226, 226), RGB(153, 27, 27));
    draw_ui_btn(cx + cw - 86,  cy + 5, 78, 24, "Salvar BMP", RGB(187, 247, 208), RGB(21, 128, 61));

    static const char *tname[7] = {"Lapis", "Apagar", "Balde", "Linha", "Retang", "Circulo", "Voltar"};
    for (int i = 0; i < 7; i++) {
        bool act = (g_paint_tool == i);
        draw_ui_btn(cx + 8 + i * 64, cy + 34, 62, 24, tname[i],
                    act ? RGB(37, 99, 235) : RGB(248, 250, 252),
                    act ? RGB(255, 255, 255) : RGB(15, 23, 42));
    }

    int ox = cx + 31;
    int oy = cy + 66;
    g_api->gfx_rect(ox - 1, oy - 1, PAINT_W * 2 + 2, PAINT_H * 2 + 2, RGB(71, 85, 105));
    if (g_paint_canvas) {
        for (int y = 0; y < PAINT_H; y++) {
            for (int x = 0; x < PAINT_W; x++) {
                g_api->gfx_fill_rect(ox + x * 2, oy + y * 2, 2, 2, g_palette[g_paint_canvas[y][x] % 12]);
            }
        }
    }
    if (g_paint_shaping) {
        uint32_t pc = g_palette[g_paint_color % 12];
        if (g_paint_tool == 3 || g_paint_tool == 5) {
            g_api->gfx_line(ox + g_paint_sx * 2, oy + g_paint_sy * 2, ox + g_paint_ex * 2, oy + g_paint_ey * 2, pc);
        } else if (g_paint_tool == 4) {
            int rx0 = g_paint_sx < g_paint_ex ? g_paint_sx : g_paint_ex;
            int ry0 = g_paint_sy < g_paint_ey ? g_paint_sy : g_paint_ey;
            int rx1 = g_paint_sx > g_paint_ex ? g_paint_sx : g_paint_ex;
            int ry1 = g_paint_sy > g_paint_ey ? g_paint_sy : g_paint_ey;
            g_api->gfx_rect(ox + rx0 * 2, oy + ry0 * 2, (rx1 - rx0) * 2 + 2, (ry1 - ry0) * 2 + 2, pc);
        }
    }
    g_api->gfx_draw_text(cx + 12, cy + ch - 20, g_paint_msg, RGB(30, 58, 138));
}

static bool studio_mouse(win_app_t app, int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    if (!ms) return false;
    if (app == WIN_PAINT) {
        if (!g_paint_init) paint_reset();
        int ox = cx + 31, oy = cy + 66;
        bool inside = (ms->x >= ox && ms->x < ox + PAINT_W * 2 && ms->y >= oy && ms->y < oy + PAINT_H * 2);
        int px = (ms->x - ox) / 2, py = (ms->y - oy) / 2;
        if (px < 0) px = 0;
        if (px >= PAINT_W) px = PAINT_W - 1;
        if (py < 0) py = 0;
        if (py >= PAINT_H) py = PAINT_H - 1;

        if (ms->left_pressed && inside) paint_snapshot();

        if (g_paint_tool <= 1 && ms->left_down && inside && g_paint_canvas) {
            uint8_t col = (g_paint_tool == 1) ? 0 : g_paint_color;
            static int lx, ly;
            if (ms->left_pressed) { lx = px; ly = py; }
            paint_draw_line(lx, ly, px, py, col, g_paint_brush);
            lx = px; ly = py;
            return true;
        }
        if (g_paint_tool == 2 && ms->left_pressed && inside && g_paint_canvas) {
            paint_flood_fill(px, py, g_paint_canvas[py][px], g_paint_color);
            return true;
        }
        if (g_paint_tool >= 3) {
            if (ms->left_pressed && inside) {
                g_paint_shaping = true;
                g_paint_sx = px; g_paint_sy = py;
                g_paint_ex = px; g_paint_ey = py;
                return true;
            }
            if (g_paint_shaping && ms->left_down) {
                g_paint_ex = px; g_paint_ey = py;
                return true;
            }
            if (g_paint_shaping && ms->left_released) {
                if (g_paint_tool == 3) paint_draw_line(g_paint_sx, g_paint_sy, g_paint_ex, g_paint_ey, g_paint_color, g_paint_brush);
                else if (g_paint_tool == 5) paint_circle(g_paint_sx, g_paint_sy, g_paint_ex, g_paint_ey, g_paint_color, g_paint_brush);
                else paint_draw_rect_outline(g_paint_sx, g_paint_sy, g_paint_ex, g_paint_ey, g_paint_color, g_paint_brush);
                g_paint_shaping = false;
                return true;
            }
        }
        if (!ms->left_pressed) return false;
        for (int i = 0; i < 12; i++) {
            int sx = cx + 8 + i * 25;
            if (ms->x >= sx && ms->x < sx + 22 && ms->y >= cy + 6 && ms->y < cy + 28) {
                g_paint_color = (uint8_t)i;
                if (g_paint_tool == 1) g_paint_tool = 0;
                return true;
            }
        }
        if (ms->y >= cy + 5 && ms->y < cy + 29) {
            if (ms->x >= cx + cw - 196 && ms->x < cx + cw - 160) { g_paint_brush = (g_paint_brush == 1) ? 3 : 1; return true; }
            if (ms->x >= cx + cw - 154 && ms->x < cx + cw - 92) { paint_snapshot(); paint_reset(); g_api->k_strcpy(g_paint_msg, "Quadro limpo."); return true; }
            if (ms->x >= cx + cw - 86  && ms->x < cx + cw - 8)  { paint_save_bmp(); return true; }
        }
        if (ms->y >= cy + 34 && ms->y < cy + 58) {
            for (int i = 0; i < 7; i++) {
                if (ms->x >= cx + 8 + i * 64 && ms->x < cx + 70 + i * 64) {
                    if (i == 6) { paint_undo(); return true; }
                    g_paint_tool = (uint8_t)i;
                    g_paint_shaping = false;
                    return true;
                }
            }
        }
        return false;
    }

    if (app == WIN_MINES) {
        if (!g_mw_init) mines_reset();
        if (ms->right_pressed && !g_mw_over && !g_mw_won) {
            int ox = cx + 22, oy = cy + 40, cell = 25;
            int c = (ms->x - ox) / cell, r = (ms->y - oy) / cell;
            if (ms->x >= ox && ms->y >= oy && r >= 0 && r < MW_ROWS && c >= 0 && c < MW_COLS) {
                if (g_mw_vis[r][c] == 0) g_mw_vis[r][c] = 2;
                else if (g_mw_vis[r][c] == 2) g_mw_vis[r][c] = 0;
                return true;
            }
        }
        if (!ms->left_pressed) return false;
        if (ms->x >= cx + cw - 92 && ms->x < cx + cw - 12 && ms->y >= cy + 6 && ms->y < cy + 30) {
            mines_reset();
            return true;
        }
        if (!g_mw_over && !g_mw_won) {
            int ox = cx + 22, oy = cy + 40, cell = 25;
            int c = (ms->x - ox) / cell, r = (ms->y - oy) / cell;
            if (ms->x >= ox && ms->y >= oy && r >= 0 && r < MW_ROWS && c >= 0 && c < MW_COLS) {
                if (g_mw_vis[r][c] == 0) mines_reveal(r, c);
                return true;
            }
        }
        return false;
    }

    if (app == WIN_VELHA) {
        if (!g_ttt_init) ttt_reset();
        if (!ms->left_pressed) return false;
        if (ms->x >= cx + cw - 110 && ms->x < cx + cw - 14 && ms->y >= cy + ch - 34 && ms->y < cy + ch - 8) {
            ttt_reset();
            return true;
        }
        if (g_ttt_state == 0) {
            int ox = cx + 32, oy = cy + 44, sz = 68;
            for (int i = 0; i < 9; i++) {
                int r = i / 3, c = i % 3;
                int bx = ox + c * (sz + 4), by = oy + r * (sz + 4);
                if (ms->x >= bx && ms->x < bx + sz && ms->y >= by && ms->y < by + sz && g_ttt[i] == ' ') {
                    g_ttt[i] = 'X';
                    if (ttt_winner() == 'X') { g_ttt_state = 1; g_ttt_w++; g_api->hda_play_sfx(784, 90); return true; }
                    int empty[9], ec = 0;
                    for (int k = 0; k < 9; k++) if (g_ttt[k] == ' ') empty[ec++] = k;
                    if (ec == 0) { g_ttt_state = 3; g_ttt_d++; return true; }
                    g_ttt[empty[g_api->timer_get_ticks() % (uint32_t)ec]] = 'O';
                    if (ttt_winner() == 'O') { g_ttt_state = 2; g_ttt_l++; g_api->hda_play_sfx(220, 90); }
                    return true;
                }
            }
        }
        return false;
    }
    return false;
}

static void studio_meta(win_app_t app, char *title, int *w, int *h) {
    if (app == WIN_PAINT) {
        if (title) g_api->k_strcpy(title, "AetherPaint 32-bit");
        if (w) *w = 520;
        if (h) *h = 400;
    } else if (app == WIN_MINES) {
        if (title) g_api->k_strcpy(title, "Campo Minado");
        if (w) *w = 344;
        if (h) *h = 336;
    } else {
        if (title) g_api->k_strcpy(title, "Jogo da Velha vs CPU");
        if (w) *w = 280;
        if (h) *h = 326;
    }
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    const aex_call_t *call = (const aex_call_t *)ptr;
    switch (op) {
        case AEX_OP_INIT:
            return 1;
        case AEX_OP_META:
            if (!call) return 0;
            studio_meta((win_app_t)call->id, (char *)call->out_ptr, call->out_w, call->out_h);
            return 1;
        case AEX_OP_DRAW: {
            win_app_t app = call ? (win_app_t)call->id : WIN_PAINT;
            if (app == WIN_PAINT) draw_app_paint(a, b, c, d);
            else if (app == WIN_MINES) draw_app_mines(a, b, c, d);
            else draw_app_velha(a, b, c, d);
            return 1;
        }
        case AEX_OP_MOUSE:
            if (!call) return 0;
            return studio_mouse((win_app_t)call->id, a, b, c, d, (const mouse_state_t *)call->ptr) ? 1 : 0;
        default:
            return 0;
    }
}
