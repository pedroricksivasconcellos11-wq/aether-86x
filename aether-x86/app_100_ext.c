/*
 * Aether-x86 OS v3.15 - Suite 100 Apps+ (APPS100.AEX)
 * Standalone external .AEX hub containing 100 interactive applications across
 * 5 categories (20 per category), zero mocks, zero SSE/libgcc dependencies.
 */
#include "app100_core.h"
#include "app100_cat0.h"
#include "app100_cat1.h"
#include "app100_cat2.h"
#include "app100_cat3.h"
#include "app100_cat4.h"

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
    .title       = "100 Apps+ GitHub/C (.AEX)",
    .reserved    = { 0, 0 },
};

static void open_app_id(int id) {
    if (id < 0 || id >= TOTAL_100_APPS) return;
    g_cur_app = id;
    g_search_focus = false;
    int cat = G_META[id].cat;
    if (cat == 0) cat0_init(id);
    else if (cat == 1) cat1_init(id);
    else if (cat == 2) cat2_init(id);
    else if (cat == 3) cat3_init(id);
    else cat4_init(id);
    sfx(680, 18);
}

static int filter_apps(int *out_ids, int max_out) {
    int n = 0;
    for (int i = 0; i < TOTAL_100_APPS && n < max_out; i++) {
        if (g_cat < 5 && G_META[i].cat != g_cat) continue;
        if (g_search_len > 0) {
            /* Case-insensitive substring check across name + desc + src + lic */
            bool match = false;
            const char *hays[4] = {
                G_META[i].name, G_META[i].desc, G_META[i].src, G_META[i].lic
            };
            for (int p = 0; p < 4 && !match; p++) {
                const char *h = hays[p];
                for (int s = 0; h[s]; s++) {
                    int k = 0;
                    while (g_search[k] && h[s + k] &&
                           g_api->k_tolower(g_search[k]) == g_api->k_tolower(h[s + k])) {
                        k++;
                    }
                    if (!g_search[k]) { match = true; break; }
                }
            }
            if (!match) continue;
        }
        out_ids[n++] = i;
    }
    return n;
}

static void draw_hub(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    g_api->gfx_fill_rect(cx, cy, cw, 34, C_BAR);
    g_api->gfx_line(cx, cy + 34, cx + cw, cy + 34, C_ACCENT);

    /* Category tabs (5 categories + Todos) */
    for (int i = 0; i < 6; i++) {
        const char *lbl = (i < 5) ? G_CAT_NAMES[i] : "Todos";
        bool sel = (g_cat == i);
        draw_btn(cx + 8 + i * 74, cy + 5, 70, 24, lbl, sel ? C_ACCENT : C_PANEL, sel ? C_BLACK : C_WHITE);
    }

    /* Search box */
    int sx = cx + 458, sw = cw - 466;
    g_api->gfx_fill_rect(sx, cy + 5, sw, 24, RGB(12, 18, 30));
    g_api->gfx_rect(sx, cy + 5, sw, 24, g_search_focus ? C_YELLOW : C_BORDER);
    g_api->gfx_set_clip(sx + 4, cy + 7, sw - 8, 20);
    g_api->gfx_draw_text(sx + 5, cy + 9, g_search_len ? g_search : "Buscar...", g_search_len ? C_WHITE : C_MUTED);
    g_api->gfx_reset_clip();

    int list[TOTAL_100_APPS];
    int total = filter_apps(list, TOTAL_100_APPS);
    int pages = (total + APPS_PER_PAGE - 1) / APPS_PER_PAGE;
    if (pages < 1) pages = 1;
    if (g_page >= pages) g_page = pages - 1;
    if (g_page < 0) g_page = 0;

    int start = g_page * APPS_PER_PAGE;
    int cols = 4, card_w = (cw - 36) / cols, card_h = 72;
    for (int slot = 0; slot < APPS_PER_PAGE && (start + slot) < total; slot++) {
        int id = list[start + slot];
        int col = slot % cols, row = slot / cols;
        int x = cx + 10 + col * (card_w + 5);
        int y = cy + 42 + row * (card_h + 6);
        g_api->gfx_fill_rounded_rect(x, y, card_w, card_h, 5, C_CARD);
        g_api->gfx_rect(x, y, card_w, card_h, C_BORDER);
        g_api->gfx_fill_rect(x + 2, y + 6, 4, card_h - 12, G_META[id].color);

        char num[8]; g_api->k_itoa(id + 1, num);
        g_api->gfx_draw_text(x + 10, y + 6, num, G_META[id].color);
        g_api->gfx_set_clip(x + 36, y + 6, card_w - 42, 16);
        g_api->gfx_draw_text(x + 36, y + 6, G_META[id].src, C_ACCENT);
        g_api->gfx_set_clip(x + 10, y + 23, card_w - 14, 18);
        g_api->gfx_draw_text_bold(x + 10, y + 23, G_META[id].name, C_WHITE);
        g_api->gfx_set_clip(x + 10, y + 45, card_w - 14, 18);
        g_api->gfx_draw_text(x + 10, y + 45, G_META[id].desc, C_MUTED);
        g_api->gfx_reset_clip();
    }

    /* Footer pagination & count */
    int fy = cy + ch - 30;
    draw_btn(cx + 10, fy, 84, 24, "< Anterior", C_PANEL, C_WHITE);
    draw_btn(cx + 102, fy, 84, 24, "Proxima >", C_PANEL, C_WHITE);
    char foot[64], nb1[12], nb2[12], nb3[12];
    g_api->k_itoa(g_page + 1, nb1); g_api->k_itoa(pages, nb2); g_api->k_itoa(total, nb3);
    g_api->k_strcpy(foot, "Pag "); g_api->k_strcat(foot, nb1); g_api->k_strcat(foot, "/"); g_api->k_strcat(foot, nb2);
    g_api->k_strcat(foot, "  |  "); g_api->k_strcat(foot, nb3); g_api->k_strcat(foot, " apps GitHub/OS (100 total)");
    g_api->gfx_draw_text(cx + 198, fy + 5, foot, C_MUTED);
}

static void draw_active_app(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);
    g_api->gfx_fill_rect(cx, cy, cw, 34, C_BAR);
    g_api->gfx_line(cx, cy + 34, cx + cw, cy + 34, G_META[g_cur_app].color);

    draw_btn(cx + 8, cy + 5, 76, 24, "< Voltar", RGB(51, 65, 85), C_WHITE);
    draw_btn(cx + cw - 200, cy + 5, 58, 24, "< Ant", C_PANEL, C_WHITE);
    draw_btn(cx + cw - 136, cy + 5, 62, 24, "Prox >", C_PANEL, C_WHITE);
    draw_btn(cx + cw - 68, cy + 5, 60, 24, "Reset", RGB(185, 28, 28), C_WHITE);

    char hdr[64], nb[8];
    g_api->k_itoa(g_cur_app + 1, nb);
    g_api->k_strcpy(hdr, "#"); g_api->k_strcat(hdr, nb);
    g_api->k_strcat(hdr, " "); g_api->k_strcat(hdr, G_META[g_cur_app].name);
    g_api->gfx_set_clip(cx + 90, cy + 6, cw - 296, 22);
    g_api->gfx_draw_text_bold(cx + 90, cy + 9, hdr, C_WHITE);
    g_api->gfx_reset_clip();

    int cat = G_META[g_cur_app].cat;
    if (cat == 0) cat0_draw(g_cur_app, cx, cy, cw, ch);
    else if (cat == 1) cat1_draw(g_cur_app, cx, cy, cw, ch);
    else if (cat == 2) cat2_draw(g_cur_app, cx, cy, cw, ch);
    else if (cat == 3) cat3_draw(g_cur_app, cx, cy, cw, ch);
    else cat4_draw(g_cur_app, cx, cy, cw, ch);

    char foot[96];
    g_api->k_strcpy(foot, "Origem: ");
    g_api->k_strcat(foot, G_META[g_cur_app].src);
    g_api->k_strcat(foot, " (");
    g_api->k_strcat(foot, G_META[g_cur_app].lic);
    g_api->k_strcat(foot, ")  |  ESC Voltar  |  TAB Campo");
    g_api->gfx_set_clip(cx + 12, cy + ch - 20, cw - 24, 18);
    g_api->gfx_draw_text(cx + 12, cy + ch - 18, foot, C_MUTED);
    g_api->gfx_reset_clip();
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    if (!g_inited) {
        g_inited = true;
        g_cur_app = -1;
        g_cat = 0;
        g_page = 0;
        g_search[0] = '\0';
        g_search_len = 0;
        g_rng ^= api->timer_get_ms();
    }

    switch (op) {
        case AEX_OP_INIT:
            g_cur_app = -1;
            return 1;

        case AEX_OP_OPEN:
            if (a >= 0 && a < TOTAL_100_APPS) open_app_id(a);
            return 1;

        case AEX_OP_DRAW:
            if (g_cur_app < 0) draw_hub(a, b, c, d);
            else draw_active_app(a, b, c, d);
            return 1;

        case AEX_OP_MOUSE: {
            const mouse_state_t *ms = (const mouse_state_t *)ptr;
            if (!ms) return 0;
            int cx = a, cy = b, cw = c, ch = d;
            if (g_cur_app < 0) {
                if (!ms->left_pressed) return 0;
                for (int i = 0; i < 6; i++) {
                    if (hit(ms, cx + 8 + i * 74, cy + 5, 70, 24)) {
                        g_cat = i; g_page = 0; g_search_focus = false; sfx(580, 12); return 1;
                    }
                }
                if (hit(ms, cx + 458, cy + 5, cw - 466, 24)) { g_search_focus = true; return 1; }
                g_search_focus = false;

                int list[TOTAL_100_APPS];
                int total = filter_apps(list, TOTAL_100_APPS);
                int pages = (total + APPS_PER_PAGE - 1) / APPS_PER_PAGE;
                if (pages < 1) pages = 1;

                int fy = cy + ch - 30;
                if (hit(ms, cx + 10, fy, 84, 24)) { if (g_page > 0) g_page--; return 1; }
                if (hit(ms, cx + 102, fy, 84, 24)) { if (g_page + 1 < pages) g_page++; return 1; }

                int start = g_page * APPS_PER_PAGE;
                int cols = 4, card_w = (cw - 36) / cols, card_h = 72;
                for (int slot = 0; slot < APPS_PER_PAGE && (start + slot) < total; slot++) {
                    int x = cx + 10 + (slot % cols) * (card_w + 5);
                    int y = cy + 42 + (slot / cols) * (card_h + 6);
                    if (hit(ms, x, y, card_w, card_h)) { open_app_id(list[start + slot]); return 1; }
                }
                return 0;
            }

            if (ms->left_pressed) {
                if (hit(ms, cx + 8, cy + 5, 76, 24)) { g_cur_app = -1; sfx(420, 14); return 1; }
                if (hit(ms, cx + cw - 200, cy + 5, 58, 24)) { open_app_id((g_cur_app + TOTAL_100_APPS - 1) % TOTAL_100_APPS); return 1; }
                if (hit(ms, cx + cw - 136, cy + 5, 62, 24)) { open_app_id((g_cur_app + 1) % TOTAL_100_APPS); return 1; }
                if (hit(ms, cx + cw - 68, cy + 5, 60, 24)) { open_app_id(g_cur_app); return 1; }
            }

            int cat = G_META[g_cur_app].cat;
            if (cat == 0) return cat0_mouse(g_cur_app, cx, cy, cw, ch, ms) ? 1 : 0;
            if (cat == 1) return cat1_mouse(g_cur_app, cx, cy, cw, ch, ms) ? 1 : 0;
            if (cat == 2) return cat2_mouse(g_cur_app, cx, cy, cw, ch, ms) ? 1 : 0;
            if (cat == 3) return cat3_mouse(g_cur_app, cx, cy, cw, ch, ms) ? 1 : 0;
            return cat4_mouse(g_cur_app, cx, cy, cw, ch, ms) ? 1 : 0;
        }

        case AEX_OP_KEY: {
            uint8_t k = (uint8_t)a;
            if (g_cur_app < 0) {
                if (k == '\b' || k == 127) {
                    if (g_search_len > 0) { g_search[--g_search_len] = '\0'; g_page = 0; }
                    return 1;
                }
                if (k == KEY_ESC) { g_search_len = 0; g_search[0] = '\0'; g_page = 0; return 1; }
                if (k >= 32 && k < 127 && g_search_len < 22) {
                    g_search[g_search_len++] = (char)k; g_search[g_search_len] = '\0'; g_page = 0;
                    return 1;
                }
                return 0;
            }
            if (k == KEY_ESC) { g_cur_app = -1; sfx(420, 14); return 1; }
            int cat = G_META[g_cur_app].cat;
            if (cat == 0) return cat0_key(g_cur_app, k) ? 1 : 0;
            if (cat == 1) return cat1_key(g_cur_app, k) ? 1 : 0;
            if (cat == 2) return cat2_key(g_cur_app, k) ? 1 : 0;
            if (cat == 3) return cat3_key(g_cur_app, k) ? 1 : 0;
            return cat4_key(g_cur_app, k) ? 1 : 0;
        }

        case AEX_OP_TICK: {
            if (g_cur_app < 0) return 0;
            uint32_t now = (uint32_t)a;
            if ((now - g_last_tick_ms) < 50U) return 0;
            g_last_tick_ms = now;
            int cat = G_META[g_cur_app].cat;
            if (cat == 2) { cat2_tick(g_cur_app, now); return 1; }
            if (cat == 3) { cat3_tick(g_cur_app, now); return 1; }
            if (cat == 4) { cat4_tick(g_cur_app, now); return 1; }
            return 0;
        }

        default:
            return 0;
    }
}
