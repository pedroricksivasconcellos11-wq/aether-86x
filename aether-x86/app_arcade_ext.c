/*
 * Aether-x86 OS - ARCADE.AEX (DOOM 3D Raycaster + SNES-Lite 65C816 Emulator)
 * Pure freestanding 32-bit C (zero libc, zero float, zero 64-bit div).
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

#define C_BG      RGB(12, 16, 28)
#define C_BAR     RGB(22, 28, 44)
#define C_CARD    RGB(30, 39, 58)
#define C_BORDER  RGB(71, 85, 105)
#define C_ACCENT  RGB(56, 189, 248)
#define C_RED     RGB(220, 38, 38)
#define C_GREEN   RGB(34, 197, 94)
#define C_YELLOW  RGB(250, 204, 21)
#define C_ORANGE  RGB(249, 115, 22)
#define C_WHITE   RGB(248, 250, 252)
#define C_MUTED   RGB(148, 163, 184)

static const aex_api_t *g_api = NULL;
static bool g_inited = false;
static int  g_tab = 1; /* Default to SNES-Lite; button opens real DOOM.AEX */
static uint32_t g_last_tick_ms = 0;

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
    .title       = "DOOM 3D & Emulador SNES",
    .reserved    = { 0, 0 },
};

static uint32_t mul_color(uint32_t col, int num, int den) {
    if (den <= 0) return col;
    if (num < 0) num = 0;
    if (num > den) num = den;
    uint32_t r = ((col >> 16) & 0xFFU) * (uint32_t)num / (uint32_t)den;
    uint32_t g = ((col >> 8) & 0xFFU) * (uint32_t)num / (uint32_t)den;
    uint32_t b = (col & 0xFFU) * (uint32_t)num / (uint32_t)den;
    return RGB(r, g, b);
}

static bool hit_rect(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}

static void sfx_tone(uint32_t hz, uint32_t ms) {
    if (g_api && g_api->hda_play_sfx) g_api->hda_play_sfx(hz, ms);
}

static void sfx_noise(uint32_t ms) {
    if (g_api && g_api->hda_play_noise) g_api->hda_play_noise(ms);
    else sfx_tone(120, ms);
}

/* -------------------------------------------------------------------------- */
/* Fixed-point trig LUT: 256 angle steps, scale 1024                          */
/* -------------------------------------------------------------------------- */
static const int16_t G_SIN64[65] = {
       0,   25,   50,   75,  100,  125,  150,  175,
     200,  224,  248,  273,  297,  321,  344,  368,
     391,  414,  437,  459,  481,  503,  525,  546,
     567,  588,  608,  628,  647,  666,  685,  703,
     724,  741,  758,  774,  790,  806,  821,  835,
     849,  863,  876,  888,  900,  911,  922,  932,
     942,  951,  959,  967,  974,  981,  987,  992,
     997, 1001, 1005, 1008, 1011, 1014, 1017, 1020,
    1024
};

static int32_t fp_sin(int ang) {
    ang &= 255;
    if (ang < 64)  return G_SIN64[ang];
    if (ang < 128) return G_SIN64[128 - ang];
    if (ang < 192) return -G_SIN64[ang - 128];
    return -G_SIN64[256 - ang];
}

static int32_t fp_cos(int ang) {
    return fp_sin(ang + 64);
}

static int32_t iabs32(int32_t v) { return v < 0 ? -v : v; }

static uint32_t isqrt32(uint32_t n) {
    uint32_t x = n, y = 1U;
    if (n == 0U) return 0U;
    while (x > y) {
        x = (x + y) >> 1;
        y = n / x;
    }
    return x;
}

/* ========================================================================== */
/* TAB 1: DOOM 3D (E1M1 Hangar Raycaster FPS)                                 */
/* ========================================================================== */
#define DM_MAP_W  16
#define DM_MAP_H  16
#define DM_RAYS   160
#define DM_MAX_EN 8
#define DM_MAX_PK 6
#define DM_MAX_FB 6

/* 0=floor, 1=tech wall, 2=brick, 3=hazard metal, 4=door, 5=exit door, 6=pillar */
static const uint8_t DM_MAP_INIT[DM_MAP_H][DM_MAP_W] = {
    {1,1,1,1,1,1,1,1,2,2,2,2,2,2,2,2},
    {1,0,0,0,0,0,1,0,0,0,0,0,0,0,0,2},
    {1,0,0,6,0,0,1,0,0,2,2,0,0,6,0,2},
    {1,0,0,0,0,0,4,0,0,2,0,0,0,0,0,2},
    {1,0,0,0,0,0,1,0,0,0,0,0,2,0,0,2},
    {1,1,1,4,1,1,1,3,3,4,3,3,2,2,2,2},
    {3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,3},
    {3,0,6,0,0,0,0,0,0,0,0,6,0,0,0,3},
    {3,0,0,0,0,0,3,0,0,3,0,0,0,0,0,3},
    {3,0,0,0,0,0,3,0,0,3,0,0,0,0,0,3},
    {2,2,4,2,2,2,3,0,0,3,3,4,3,3,3,3},
    {2,0,0,0,0,2,0,0,0,0,0,0,0,0,0,1},
    {2,0,0,6,0,2,0,0,6,0,0,0,6,0,0,1},
    {2,0,0,0,0,4,0,0,0,0,0,0,0,0,0,5},
    {2,0,0,0,0,2,0,0,0,0,0,0,0,0,0,1},
    {2,2,2,2,2,2,1,1,1,1,1,1,1,1,1,1},
};

typedef struct {
    int32_t x, y; /* 16.8 fixed point (1 tile = 256) */
    int     hp;
    int     kind; /* 0=Imp, 1=Cacodemon */
    int     hurt_t;
    int     atk_cd;
    bool    alive;
} dm_enemy_t;

typedef struct {
    int32_t x, y;
    int     kind; /* 0=medkit, 1=ammo, 2=keycard */
    bool    active;
} dm_pickup_t;

typedef struct {
    int32_t x, y, vx, vy;
    bool    active;
} dm_fireball_t;

static uint8_t       dm_map[DM_MAP_H][DM_MAP_W];
static int32_t       dm_px, dm_py;
static int           dm_ang;      /* 0..255 */
static int           dm_hp, dm_ammo, dm_kills, dm_total_en;
static bool          dm_has_key, dm_won, dm_dead;
static int           dm_recoil, dm_flash, dm_hurt_flash, dm_bob;
static int32_t       dm_zbuf[DM_RAYS];
static dm_enemy_t    dm_en[DM_MAX_EN];
static dm_pickup_t   dm_pk[DM_MAX_PK];
static dm_fireball_t dm_fb[DM_MAX_FB];
static char          dm_msg[48];
static int           dm_msg_t;

static void dm_set_msg(const char *s) {
    g_api->k_strncpy(dm_msg, s, sizeof(dm_msg) - 1);
    dm_msg[sizeof(dm_msg) - 1] = '\0';
    dm_msg_t = 90;
}

static void dm_reset(void) {
    for (int y = 0; y < DM_MAP_H; y++)
        for (int x = 0; x < DM_MAP_W; x++)
            dm_map[y][x] = DM_MAP_INIT[y][x];
    dm_px = 2 * 256 + 128;
    dm_py = 2 * 256 + 128;
    dm_ang = 0;
    dm_hp = 100;
    dm_ammo = 24;
    dm_kills = 0;
    dm_has_key = false;
    dm_won = false;
    dm_dead = false;
    dm_recoil = 0;
    dm_flash = 0;
    dm_hurt_flash = 0;
    dm_bob = 0;

    static const int16_t ex[DM_MAX_EN] = { 10, 13, 3, 8, 12, 3, 10, 13 };
    static const int16_t ey[DM_MAX_EN] = { 2,  4,  7, 7, 7,  13, 13, 11 };
    static const int8_t  ek[DM_MAX_EN] = { 0,  1,  0, 0, 1,  0,  0,  1 };
    dm_total_en = DM_MAX_EN;
    for (int i = 0; i < DM_MAX_EN; i++) {
        dm_en[i].x = (int32_t)ex[i] * 256 + 128;
        dm_en[i].y = (int32_t)ey[i] * 256 + 128;
        dm_en[i].kind = ek[i];
        dm_en[i].hp = ek[i] ? 5 : 3;
        dm_en[i].hurt_t = 0;
        dm_en[i].atk_cd = 30 + i * 7;
        dm_en[i].alive = true;
    }
    static const int16_t px[DM_MAX_PK] = { 4, 14, 1, 14, 2, 7 };
    static const int16_t py[DM_MAX_PK] = { 4, 1,  9, 6,  14, 12 };
    static const int8_t  pk[DM_MAX_PK] = { 1, 2,  0, 1,  0,  1 };
    for (int i = 0; i < DM_MAX_PK; i++) {
        dm_pk[i].x = (int32_t)px[i] * 256 + 128;
        dm_pk[i].y = (int32_t)py[i] * 256 + 128;
        dm_pk[i].kind = pk[i];
        dm_pk[i].active = true;
    }
    for (int i = 0; i < DM_MAX_FB; i++) dm_fb[i].active = false;
    dm_set_msg("E1M1 Hangar: pegue a chave azul e abra a saida!");
}

static bool dm_solid(int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= DM_MAP_W || ty >= DM_MAP_H) return true;
    return dm_map[ty][tx] != 0;
}

static void dm_move(int32_t dx, int32_t dy) {
    if (dm_dead || dm_won) return;
    int32_t r = 56;
    int32_t nx = dm_px + dx;
    if (!dm_solid((nx - r) >> 8, (dm_py - r) >> 8) && !dm_solid((nx + r) >> 8, (dm_py - r) >> 8) &&
        !dm_solid((nx - r) >> 8, (dm_py + r) >> 8) && !dm_solid((nx + r) >> 8, (dm_py + r) >> 8)) {
        dm_px = nx;
    }
    int32_t ny = dm_py + dy;
    if (!dm_solid((dm_px - r) >> 8, (ny - r) >> 8) && !dm_solid((dm_px + r) >> 8, (ny - r) >> 8) &&
        !dm_solid((dm_px - r) >> 8, (ny + r) >> 8) && !dm_solid((dm_px + r) >> 8, (ny + r) >> 8)) {
        dm_py = ny;
    }
    dm_bob = (dm_bob + 1) & 15;
}

static void dm_use_door(void) {
    if (dm_dead || dm_won) return;
    int fx = (dm_px + (fp_cos(dm_ang) * 200) / 1024) >> 8;
    int fy = (dm_py + (fp_sin(dm_ang) * 200) / 1024) >> 8;
    if (fx < 0 || fy < 0 || fx >= DM_MAP_W || fy >= DM_MAP_H) return;
    uint8_t tile = dm_map[fy][fx];
    if (tile == 4) {
        dm_map[fy][fx] = 0;
        sfx_tone(320, 90);
        dm_set_msg("Porta aberta!");
    } else if (tile == 5) {
        if (dm_has_key) {
            dm_won = true;
            sfx_tone(660, 220);
            dm_set_msg("E1M1 CONCLUIDO! Pressione R para jogar de novo.");
        } else {
            sfx_tone(180, 120);
            dm_set_msg("Trancada! Pegue a Chave Azul primeiro.");
        }
    }
}

static void dm_fire(void) {
    if (dm_dead || dm_won || dm_recoil > 0) return;
    if (dm_ammo <= 0) {
        sfx_tone(140, 50);
        dm_set_msg("Sem municao! Procure caixas amarelas.");
        return;
    }
    dm_ammo--;
    dm_recoil = 8;
    dm_flash = 3;
    sfx_noise(115);

    int best = -1;
    int32_t best_d = 999999;
    int32_t dirx = fp_cos(dm_ang), diry = fp_sin(dm_ang);
    for (int i = 0; i < DM_MAX_EN; i++) {
        if (!dm_en[i].alive) continue;
        int32_t vx = dm_en[i].x - dm_px;
        int32_t vy = dm_en[i].y - dm_py;
        int32_t fwd = (vx * dirx + vy * diry) / 1024;
        if (fwd < 64 || fwd > 2200) continue;
        int32_t side = (vx * (-diry) + vy * dirx) / 1024;
        if (iabs32(side) < 110 && fwd < best_d && fwd < dm_zbuf[DM_RAYS / 2] + 90) {
            best_d = fwd;
            best = i;
        }
    }
    if (best >= 0) {
        dm_en[best].hp -= 2;
        dm_en[best].hurt_t = 5;
        if (dm_en[best].hp <= 0) {
            dm_en[best].alive = false;
            dm_kills++;
            sfx_tone(210, 130);
            dm_set_msg(dm_en[best].kind ? "Cacodemon abatido!" : "Imp eliminado!");
        } else {
            sfx_tone(420, 45);
        }
    }
}

static void dm_tick(void) {
    if (dm_recoil > 0) dm_recoil--;
    if (dm_flash > 0) dm_flash--;
    if (dm_hurt_flash > 0) dm_hurt_flash--;
    if (dm_msg_t > 0) dm_msg_t--;
    if (dm_dead || dm_won) return;

    /* Pickups */
    for (int i = 0; i < DM_MAX_PK; i++) {
        if (!dm_pk[i].active) continue;
        int32_t dx = dm_pk[i].x - dm_px, dy = dm_pk[i].y - dm_py;
        if (iabs32(dx) < 120 && iabs32(dy) < 120) {
            if (dm_pk[i].kind == 0 && dm_hp < 100) {
                dm_hp += 25; if (dm_hp > 100) dm_hp = 100;
                dm_pk[i].active = false; sfx_tone(620, 70); dm_set_msg("+25 Saude!");
            } else if (dm_pk[i].kind == 1) {
                dm_ammo += 8; dm_pk[i].active = false; sfx_tone(540, 70); dm_set_msg("+8 Cartuchos!");
            } else if (dm_pk[i].kind == 2) {
                dm_has_key = true; dm_pk[i].active = false; sfx_tone(880, 140); dm_set_msg("CHAVE AZUL obtida! Ache a saida verde.");
            }
        }
    }

    /* Enemies AI */
    for (int i = 0; i < DM_MAX_EN; i++) {
        dm_enemy_t *e = &dm_en[i];
        if (!e->alive) continue;
        if (e->hurt_t > 0) e->hurt_t--;
        int32_t dx = dm_px - e->x, dy = dm_py - e->y;
        uint32_t dist = isqrt32((uint32_t)(dx * dx + dy * dy));
        if (dist > 220 && dist < 1700) {
            int32_t spd = e->kind ? 10 : 14;
            int32_t nx = e->x + (dx * spd) / (int32_t)dist;
            int32_t ny = e->y + (dy * spd) / (int32_t)dist;
            if (!dm_solid(nx >> 8, e->y >> 8)) e->x = nx;
            if (!dm_solid(e->x >> 8, ny >> 8)) e->y = ny;
        }
        if (e->atk_cd > 0) e->atk_cd--;
        if (dist < 1450 && e->atk_cd == 0) {
            e->atk_cd = e->kind ? 38 : 48;
            for (int f = 0; f < DM_MAX_FB; f++) {
                if (!dm_fb[f].active) {
                    dm_fb[f].active = true;
                    dm_fb[f].x = e->x;
                    dm_fb[f].y = e->y;
                    dm_fb[f].vx = (dx * 34) / (int32_t)(dist ? dist : 1);
                    dm_fb[f].vy = (dy * 34) / (int32_t)(dist ? dist : 1);
                    break;
                }
            }
        }
    }

    /* Fireballs */
    for (int f = 0; f < DM_MAX_FB; f++) {
        if (!dm_fb[f].active) continue;
        dm_fb[f].x += dm_fb[f].vx;
        dm_fb[f].y += dm_fb[f].vy;
        if (dm_solid(dm_fb[f].x >> 8, dm_fb[f].y >> 8)) {
            dm_fb[f].active = false;
            continue;
        }
        if (iabs32(dm_fb[f].x - dm_px) < 76 && iabs32(dm_fb[f].y - dm_py) < 76) {
            dm_fb[f].active = false;
            dm_hp -= 12;
            dm_hurt_flash = 6;
            sfx_tone(120, 90);
            if (dm_hp <= 0) {
                dm_hp = 0;
                dm_dead = true;
                dm_set_msg("VOCE MORREU! Pressione R para recomecar.");
            }
        }
    }
}

static uint32_t dm_wall_color(uint8_t tile, int side, int tex_x) {
    uint32_t base = RGB(120, 130, 145);
    if (tile == 1) base = ((tex_x & 3) == 0) ? RGB(92, 108, 128) : RGB(130, 144, 162);
    else if (tile == 2) base = ((tex_x & 3) == 0) ? RGB(115, 58, 42) : RGB(156, 78, 56);
    else if (tile == 3) base = ((tex_x & 4) == 0) ? RGB(180, 132, 32) : RGB(96, 102, 112);
    else if (tile == 4) base = ((tex_x & 2) == 0) ? RGB(72, 130, 180) : RGB(56, 98, 140);
    else if (tile == 5) base = ((tex_x & 2) == 0) ? RGB(34, 197, 94) : RGB(22, 120, 60);
    else if (tile == 6) base = ((tex_x & 2) == 0) ? RGB(120, 126, 136) : RGB(84, 90, 102);
    if (side) base = mul_color(base, 3, 4);
    return base;
}

static void dm_draw_sprite(int vx, int vy, int vw, int vh, int32_t sx, int32_t sy, int kind, int is_hurt) {
    int32_t dx = sx - dm_px, dy = sy - dm_py;
    int32_t dirx = fp_cos(dm_ang), diry = fp_sin(dm_ang);
    int32_t fwd = (dx * dirx + dy * diry) / 1024;
    if (fwd < 56 || fwd > 2600) return;
    int32_t right = (dx * (-diry) + dy * dirx) / 1024;
    int scr_x = vx + vw / 2 + (right * (vw / 2)) / (fwd + 1);
    int h = (230 * vh) / (fwd + 1);
    if (h < 8) h = 8;
    if (h > vh) h = vh;
    int w = (kind == 1) ? h : (h * 3) / 4;
    if (kind >= 10) { h = h / 3; w = h; if (h < 6) { h = 6; w = 6; } }
    int x0 = scr_x - w / 2;
    int y0 = vy + vh / 2 - h / 2 + (kind >= 10 && kind != 13 ? h : 0);
    int ridx = ((scr_x - vx) * DM_RAYS) / vw;
    if (ridx < 0 || ridx >= DM_RAYS) return;
    if (fwd >= dm_zbuf[ridx]) return;

    if (kind == 0) { /* Imp */
        uint32_t body = is_hurt ? C_WHITE : RGB(156, 82, 54);
        g_api->gfx_fill_rect(x0 + w / 5, y0, (w * 3) / 5, h / 3, body);
        g_api->gfx_fill_rect(x0 + w / 6, y0 + h / 3, (w * 2) / 3, (h * 2) / 5, mul_color(body, 4, 5));
        g_api->gfx_fill_rect(x0 + w / 4, y0 + (h * 11) / 15, w / 5, h / 4, mul_color(body, 3, 5));
        g_api->gfx_fill_rect(x0 + (w * 11) / 20, y0 + (h * 11) / 15, w / 5, h / 4, mul_color(body, 3, 5));
        g_api->gfx_fill_rect(x0 + w / 3, y0 + h / 9, 3, 3, C_YELLOW);
        g_api->gfx_fill_rect(x0 + (w * 3) / 5, y0 + h / 9, 3, 3, C_YELLOW);
    } else if (kind == 1) { /* Cacodemon */
        uint32_t body = is_hurt ? C_WHITE : RGB(210, 42, 48);
        g_api->gfx_fill_circle(scr_x, y0 + h / 2, w / 2, body);
        g_api->gfx_fill_circle(scr_x, y0 + (h * 2) / 5, w / 6, RGB(46, 210, 88));
        g_api->gfx_fill_rect(scr_x - w / 4, y0 + (h * 2) / 3, w / 2, h / 6, RGB(24, 18, 30));
    } else if (kind == 10) { /* Medkit */
        g_api->gfx_fill_rect(x0, y0, w, h, C_WHITE);
        g_api->gfx_fill_rect(x0 + w / 2 - 2, y0 + 2, 4, h - 4, C_RED);
        g_api->gfx_fill_rect(x0 + 2, y0 + h / 2 - 2, w - 4, 4, C_RED);
    } else if (kind == 11) { /* Ammo */
        g_api->gfx_fill_rect(x0, y0, w, h, RGB(217, 155, 24));
        g_api->gfx_rect(x0, y0, w, h, RGB(92, 60, 10));
    } else if (kind == 12) { /* Blue Keycard */
        g_api->gfx_fill_rect(x0, y0, w, h, RGB(56, 189, 248));
        g_api->gfx_rect(x0, y0, w, h, C_WHITE);
    } else if (kind == 13) { /* Fireball */
        g_api->gfx_fill_circle(scr_x, y0 + h / 2, w / 2, C_ORANGE);
        g_api->gfx_fill_circle(scr_x, y0 + h / 2, w / 4, C_YELLOW);
    }
}

static void dm_draw(int cx, int cy, int cw, int ch) {
    int vx = cx, vy = cy + 36, vw = cw, vh = ch - 96;
    g_api->gfx_set_clip(vx, vy, vw, vh);

    /* Ceiling & floor gradient */
    g_api->gfx_fill_grad_v(vx, vy, vw, vh / 2, RGB(24, 28, 40), RGB(48, 54, 70));
    g_api->gfx_fill_grad_v(vx, vy + vh / 2, vw, vh - vh / 2, RGB(58, 52, 46), RGB(26, 22, 20));

    int col_w = (vw + DM_RAYS - 1) / DM_RAYS;
    for (int r = 0; r < DM_RAYS; r++) {
        int ray_ang = (dm_ang + ((r - DM_RAYS / 2) * 32) / DM_RAYS) & 255;
        int32_t dx = fp_cos(ray_ang), dy = fp_sin(ray_ang);
        int32_t rx = dm_px, ry = dm_py;
        int32_t step = 12;
        uint8_t tile = 0;
        int side = 0;
        int32_t dist = 12;
        for (int s = 0; s < 220; s++) {
            int32_t prev_tx = rx >> 8;
            rx += (dx * step) / 1024;
            ry += (dy * step) / 1024;
            dist += step;
            int tx = rx >> 8, ty = ry >> 8;
            if (tx < 0 || ty < 0 || tx >= DM_MAP_W || ty >= DM_MAP_H) { tile = 1; break; }
            if (dm_map[ty][tx] != 0) {
                tile = dm_map[ty][tx];
                side = (tx != prev_tx) ? 1 : 0;
                break;
            }
        }
        int32_t corr = (dist * fp_cos((ray_ang - dm_ang) & 255)) / 1024;
        if (corr < 24) corr = 24;
        dm_zbuf[r] = corr;

        int wh = (256 * vh) / corr;
        if (wh > vh) wh = vh;
        int wy = vy + (vh - wh) / 2;
        int tex_x = side ? ((ry >> 4) & 15) : ((rx >> 4) & 15);
        int fog = 256 - (corr / 10);
        if (fog < 42) fog = 42;
        uint32_t wc = mul_color(dm_wall_color(tile, side, tex_x), fog, 256);
        g_api->gfx_fill_rect(vx + r * col_w, wy, col_w, wh, wc);
        if (wh > 14) {
            g_api->gfx_fill_rect(vx + r * col_w, wy, col_w, 2, mul_color(wc, 3, 2));
            g_api->gfx_fill_rect(vx + r * col_w, wy + wh - 2, col_w, 2, mul_color(wc, 1, 2));
        }
    }

    /* Pickups, Enemies, Fireballs */
    for (int i = 0; i < DM_MAX_PK; i++)
        if (dm_pk[i].active) dm_draw_sprite(vx, vy, vw, vh, dm_pk[i].x, dm_pk[i].y, 10 + dm_pk[i].kind, 0);
    for (int i = 0; i < DM_MAX_EN; i++)
        if (dm_en[i].alive) dm_draw_sprite(vx, vy, vw, vh, dm_en[i].x, dm_en[i].y, dm_en[i].kind, dm_en[i].hurt_t > 0);
    for (int f = 0; f < DM_MAX_FB; f++)
        if (dm_fb[f].active) dm_draw_sprite(vx, vy, vw, vh, dm_fb[f].x, dm_fb[f].y, 13, 0);

    /* Crosshair */
    int ccx = vx + vw / 2, ccy = vy + vh / 2;
    g_api->gfx_line(ccx - 6, ccy, ccx + 6, ccy, C_GREEN);
    g_api->gfx_line(ccx, ccy - 6, ccx, ccy + 6, C_GREEN);

    /* Shotgun viewmodel */
    int gx = ccx - 36;
    int gy = vy + vh - 68 + dm_recoil * 3 + ((dm_bob & 8) ? 3 : 0);
    if (dm_flash > 0) {
        g_api->gfx_fill_circle(ccx, gy - 8, 22 + dm_flash * 4, C_ORANGE);
        g_api->gfx_fill_circle(ccx, gy - 8, 12, C_YELLOW);
    }
    g_api->gfx_fill_rect(gx + 16, gy, 16, 46, RGB(70, 74, 82));
    g_api->gfx_fill_rect(gx + 40, gy, 16, 46, RGB(70, 74, 82));
    g_api->gfx_fill_rect(gx + 12, gy + 36, 48, 36, RGB(112, 72, 42));
    g_api->gfx_fill_rect(gx + 16, gy + 2, 4, 34, RGB(130, 136, 148));
    g_api->gfx_fill_rect(gx + 40, gy + 2, 4, 34, RGB(130, 136, 148));

    /* Hurt red border overlay */
    if (dm_hurt_flash > 0) {
        g_api->gfx_rect(vx + 2, vy + 2, vw - 4, vh - 4, C_RED);
        g_api->gfx_rect(vx + 4, vy + 4, vw - 8, vh - 8, C_RED);
    }

    /* Minimap top-right */
    int mx0 = vx + vw - DM_MAP_W * 5 - 8, my0 = vy + 8;
    g_api->gfx_fill_rect(mx0 - 2, my0 - 2, DM_MAP_W * 5 + 4, DM_MAP_H * 5 + 4, RGB(10, 14, 22));
    for (int y = 0; y < DM_MAP_H; y++) {
        for (int x = 0; x < DM_MAP_W; x++) {
            uint8_t t = dm_map[y][x];
            if (t == 0) continue;
            uint32_t c = (t == 4) ? C_ACCENT : (t == 5 ? C_GREEN : RGB(100, 116, 139));
            g_api->gfx_fill_rect(mx0 + x * 5, my0 + y * 5, 5, 5, c);
        }
    }
    for (int i = 0; i < DM_MAX_EN; i++) {
        if (!dm_en[i].alive) continue;
        g_api->gfx_fill_rect(mx0 + (dm_en[i].x >> 8) * 5 + 1, my0 + (dm_en[i].y >> 8) * 5 + 1, 3, 3, C_RED);
    }
    g_api->gfx_fill_rect(mx0 + (dm_px >> 8) * 5 + 1, my0 + (dm_py >> 8) * 5 + 1, 3, 3, C_YELLOW);

    if (dm_dead || dm_won) {
        g_api->gfx_fill_rounded_rect(ccx - 150, ccy - 34, 300, 68, 6, RGB(18, 22, 34));
        g_api->gfx_rect(ccx - 150, ccy - 34, 300, 68, dm_won ? C_GREEN : C_RED);
        g_api->gfx_draw_text_bold(ccx - 102, ccy - 18, dm_won ? "FASE CONCLUIDA (E1M1)!" : "VOCE FOI DERROTADO!", dm_won ? C_GREEN : C_RED);
        g_api->gfx_draw_text(ccx - 114, ccy + 6, "Pressione [R] ou clique Reiniciar", C_WHITE);
    } else if (dm_msg_t > 0) {
        g_api->gfx_draw_text_bold(vx + 10, vy + 8, dm_msg, C_YELLOW);
    }
    g_api->gfx_reset_clip();

    /* Status HUD Bar */
    int hy = cy + ch - 60;
    g_api->gfx_fill_rect(cx, hy, cw, 60, RGB(32, 34, 42));
    g_api->gfx_line(cx, hy, cx + cw, hy, RGB(100, 108, 120));
    char nb[16];
    g_api->gfx_draw_text(cx + 16, hy + 8, "SAUDE", C_MUTED);
    g_api->k_itoa(dm_hp, nb); g_api->k_strcat(nb, "%");
    g_api->gfx_draw_text_bold(cx + 16, hy + 24, nb, dm_hp > 35 ? C_GREEN : C_RED);

    g_api->gfx_draw_text(cx + 116, hy + 8, "MUNICAO", C_MUTED);
    g_api->k_itoa(dm_ammo, nb);
    g_api->gfx_draw_text_bold(cx + 116, hy + 24, nb, C_YELLOW);

    g_api->gfx_draw_text(cx + 216, hy + 8, "ABATES", C_MUTED);
    g_api->k_itoa(dm_kills, nb); g_api->k_strcat(nb, "/8");
    g_api->gfx_draw_text_bold(cx + 216, hy + 24, nb, C_ORANGE);

    g_api->gfx_draw_text(cx + 310, hy + 8, "CHAVE", C_MUTED);
    g_api->gfx_draw_text_bold(cx + 310, hy + 24, dm_has_key ? "AZUL OK" : "NAO", dm_has_key ? C_ACCENT : C_MUTED);

    g_api->gfx_fill_rounded_rect(cx + cw - 116, hy + 12, 102, 28, 4, C_RED);
    g_api->gfx_draw_text_bold(cx + cw - 102, hy + 19, "Reiniciar", C_WHITE);
    bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
    g_api->gfx_fill_rounded_rect(cx + cw - 224, hy + 12, 100, 28, 4, locked ? C_GREEN : C_CARD);
    g_api->gfx_draw_text_bold(cx + cw - 216, hy + 19, locked ? "Lock:ON [L]" : "Travar [L]", C_WHITE);
    g_api->gfx_draw_text(cx + 16, hy + 44, "WASD mover | Mouse/[L] mirar/travar | Espaco/Clique atirar | F porta | R reset", C_MUTED);
}

/* ========================================================================== */
/* TAB 2: SNES-Lite (65C816 Subset VM + 2BPP/4BPP PPU + .SMC/.SFC Loader)     */
/* ========================================================================== */
static uint8_t  sn_wram[8192];
static uint8_t  sn_vram[16384];
static uint8_t  sn_cgram[512];
static uint8_t  sn_oam[544];
static uint8_t  sn_rom_builtin[4096];
static uint8_t *sn_ext_rom = NULL;
static uint32_t sn_ext_rom_len = 0;
static bool     sn_using_ext = false;
static char     sn_rom_title[32] = "AETHER STAR RUNNER (65C816)";
static char     sn_status[56] = "Cartucho homebrew 65C816 ativo (sem precisar ROM).";

/* 65C816 Registers */
static uint16_t sn_a, sn_x, sn_y, sn_sp, sn_pc;
static uint8_t  sn_p, sn_pbr, sn_dbr;
static uint16_t sn_vram_addr;
static uint16_t sn_cg_addr;
static uint8_t  sn_cg_latch;
static bool     sn_cg_flip;
static uint16_t sn_joy1;
static uint8_t  sn_bg1sc, sn_bg12nba, sn_nmitimen;
static bool     sn_halted;

/* ROM picker state */
static bool     sn_show_picker = false;
static char     sn_rom_files[8][40];
static int      sn_rom_count = 0;

/* Homebrew game state driven by 65C816 RAM + PPU tiles */
static int      hb_px, hb_score, hb_lives, hb_frame;
static bool     hb_over;
static int      hb_shot_x, hb_shot_y;
static bool     hb_shot_on;
static int      hb_en_x[4], hb_en_y[4];
static uint32_t hb_rng = 0x13572468U;

static uint8_t sn_rd8(uint32_t addr) {
    uint8_t  bank = (uint8_t)((addr >> 16) & 0xFFU);
    uint16_t off  = (uint16_t)(addr & 0xFFFFU);
    if (bank == 0x7E || (bank < 0x40 && off < 0x2000)) {
        return sn_wram[off & 0x1FFFU];
    }
    if (bank < 0x40 && off == 0x4210) return 0x82; /* VBlank ready */
    if (bank < 0x40 && off == 0x4218) return (uint8_t)(sn_joy1 & 0xFFU);
    if (bank < 0x40 && off == 0x4219) return (uint8_t)(sn_joy1 >> 8);
    if (off >= 0x8000) {
        uint32_t roff = ((uint32_t)(bank & 0x3FU) << 15) | (off & 0x7FFFU);
        if (sn_using_ext && sn_ext_rom && sn_ext_rom_len > 0) {
            return sn_ext_rom[roff % sn_ext_rom_len];
        }
        return sn_rom_builtin[roff & (sizeof(sn_rom_builtin) - 1U)];
    }
    return 0;
}

static void sn_wr8(uint32_t addr, uint8_t val) {
    uint8_t  bank = (uint8_t)((addr >> 16) & 0xFFU);
    uint16_t off  = (uint16_t)(addr & 0xFFFFU);
    if (bank == 0x7E || (bank < 0x40 && off < 0x2000)) {
        sn_wram[off & 0x1FFFU] = val;
        return;
    }
    if (bank < 0x40) {
        switch (off) {
            case 0x2107: sn_bg1sc = val; break;
            case 0x210B: sn_bg12nba = val; break;
            case 0x2116: sn_vram_addr = (uint16_t)((sn_vram_addr & 0xFF00U) | val); break;
            case 0x2117: sn_vram_addr = (uint16_t)((sn_vram_addr & 0x00FFU) | ((uint16_t)val << 8)); break;
            case 0x2118:
                sn_vram[(sn_vram_addr * 2U) & 0x3FFFU] = val;
                break;
            case 0x2119:
                sn_vram[(sn_vram_addr * 2U + 1U) & 0x3FFFU] = val;
                sn_vram_addr++;
                break;
            case 0x2121: sn_cg_addr = (uint16_t)(val * 2U); sn_cg_flip = false; break;
            case 0x2122:
                if (!sn_cg_flip) { sn_cg_latch = val; sn_cg_flip = true; }
                else {
                    sn_cgram[sn_cg_addr & 0x1FEU] = sn_cg_latch;
                    sn_cgram[(sn_cg_addr + 1U) & 0x1FFU] = val;
                    sn_cg_addr = (uint16_t)((sn_cg_addr + 2U) & 0x1FFU);
                    sn_cg_flip = false;
                }
                break;
            case 0x4200: sn_nmitimen = val; break;
            default: break;
        }
    }
}

static void sn_set_nz8(uint8_t v) {
    sn_p = (uint8_t)((sn_p & ~0x82U) | (v == 0 ? 0x02U : 0U) | (v & 0x80U));
}

static void sn_reset_cpu(void) {
    sn_a = 0; sn_x = 0; sn_y = 0;
    sn_sp = 0x01FF;
    sn_p = 0x34; /* E=1 style 8-bit M/X */
    sn_pbr = 0; sn_dbr = 0;
    sn_vram_addr = 0; sn_cg_addr = 0; sn_cg_flip = false;
    sn_halted = false;
    uint8_t lo = sn_rd8(0x00FFFCU);
    uint8_t hi = sn_rd8(0x00FFFDU);
    sn_pc = (uint16_t)(lo | ((uint16_t)hi << 8));
    if (sn_pc < 0x8000) sn_pc = 0x8000;
}

static uint8_t sn_fetch(void) {
    uint8_t v = sn_rd8(((uint32_t)sn_pbr << 16) | sn_pc);
    sn_pc++;
    return v;
}

static void sn_push8(uint8_t v) { sn_wr8(sn_sp, v); sn_sp = (uint16_t)((sn_sp - 1U) & 0x01FFU); }
static uint8_t sn_pop8(void) { sn_sp = (uint16_t)((sn_sp + 1U) & 0x01FFU); return sn_rd8(sn_sp); }

static void sn_step_cpu(int max_ops) {
    for (int i = 0; i < max_ops && !sn_halted; i++) {
        uint8_t op = sn_fetch();
        uint16_t ea;
        uint8_t v;
        switch (op) {
            case 0xEA: break; /* NOP */
            case 0x78: sn_p |= 0x04; break; /* SEI */
            case 0x58: sn_p &= ~0x04; break; /* CLI */
            case 0x18: sn_p &= ~0x01; break; /* CLC */
            case 0x38: sn_p |= 0x01; break; /* SEC */
            case 0xD8: sn_p &= ~0x08; break; /* CLD */
            case 0xFB: break; /* XCE */
            case 0xC2: v = sn_fetch(); sn_p &= (uint8_t)~v; break; /* REP */
            case 0xE2: v = sn_fetch(); sn_p |= v; break; /* SEP */
            case 0xA9: sn_a = sn_fetch(); sn_set_nz8((uint8_t)sn_a); break; /* LDA #imm */
            case 0xA2: sn_x = sn_fetch(); sn_set_nz8((uint8_t)sn_x); break; /* LDX #imm */
            case 0xA0: sn_y = sn_fetch(); sn_set_nz8((uint8_t)sn_y); break; /* LDY #imm */
            case 0xA5: ea = sn_fetch(); sn_a = sn_rd8(ea); sn_set_nz8((uint8_t)sn_a); break; /* LDA zp */
            case 0xAD: ea = sn_fetch(); ea |= (uint16_t)sn_fetch() << 8; sn_a = sn_rd8(ea); sn_set_nz8((uint8_t)sn_a); break; /* LDA abs */
            case 0x85: ea = sn_fetch(); sn_wr8(ea, (uint8_t)sn_a); break; /* STA zp */
            case 0x8D: ea = sn_fetch(); ea |= (uint16_t)sn_fetch() << 8; sn_wr8(ea, (uint8_t)sn_a); break; /* STA abs */
            case 0x8E: ea = sn_fetch(); ea |= (uint16_t)sn_fetch() << 8; sn_wr8(ea, (uint8_t)sn_x); break; /* STX abs */
            case 0x8C: ea = sn_fetch(); ea |= (uint16_t)sn_fetch() << 8; sn_wr8(ea, (uint8_t)sn_y); break; /* STY abs */
            case 0x64: ea = sn_fetch(); sn_wr8(ea, 0); break; /* STZ zp */
            case 0x9C: ea = sn_fetch(); ea |= (uint16_t)sn_fetch() << 8; sn_wr8(ea, 0); break; /* STZ abs */
            case 0x1A: sn_a = (uint8_t)(sn_a + 1); sn_set_nz8((uint8_t)sn_a); break; /* INC A */
            case 0x3A: sn_a = (uint8_t)(sn_a - 1); sn_set_nz8((uint8_t)sn_a); break; /* DEC A */
            case 0xE8: sn_x = (uint8_t)(sn_x + 1); sn_set_nz8((uint8_t)sn_x); break; /* INX */
            case 0xCA: sn_x = (uint8_t)(sn_x - 1); sn_set_nz8((uint8_t)sn_x); break; /* DEX */
            case 0xC8: sn_y = (uint8_t)(sn_y + 1); sn_set_nz8((uint8_t)sn_y); break; /* INY */
            case 0x88: sn_y = (uint8_t)(sn_y - 1); sn_set_nz8((uint8_t)sn_y); break; /* DEY */
            case 0x69: { /* ADC #imm */
                uint16_t t = (sn_a & 0xFFU) + sn_fetch() + (sn_p & 1U);
                sn_p = (uint8_t)((sn_p & ~1U) | (t > 255 ? 1U : 0U));
                sn_a = (uint8_t)t; sn_set_nz8((uint8_t)sn_a); break;
            }
            case 0x29: sn_a &= sn_fetch(); sn_set_nz8((uint8_t)sn_a); break; /* AND #imm */
            case 0x09: sn_a |= sn_fetch(); sn_set_nz8((uint8_t)sn_a); break; /* ORA #imm */
            case 0x49: sn_a ^= sn_fetch(); sn_set_nz8((uint8_t)sn_a); break; /* EOR #imm */
            case 0xC9: v = sn_fetch(); sn_p = (uint8_t)((sn_p & ~1U) | ((uint8_t)sn_a >= v ? 1U : 0U)); sn_set_nz8((uint8_t)(sn_a - v)); break;
            case 0x80: v = sn_fetch(); sn_pc = (uint16_t)(sn_pc + (int8_t)v); break; /* BRA */
            case 0xD0: v = sn_fetch(); if (!(sn_p & 0x02)) sn_pc = (uint16_t)(sn_pc + (int8_t)v); break; /* BNE */
            case 0xF0: v = sn_fetch(); if (sn_p & 0x02) sn_pc = (uint16_t)(sn_pc + (int8_t)v); break; /* BEQ */
            case 0x90: v = sn_fetch(); if (!(sn_p & 0x01)) sn_pc = (uint16_t)(sn_pc + (int8_t)v); break; /* BCC */
            case 0xB0: v = sn_fetch(); if (sn_p & 0x01) sn_pc = (uint16_t)(sn_pc + (int8_t)v); break; /* BCS */
            case 0x10: v = sn_fetch(); if (!(sn_p & 0x80)) sn_pc = (uint16_t)(sn_pc + (int8_t)v); break; /* BPL */
            case 0x30: v = sn_fetch(); if (sn_p & 0x80) sn_pc = (uint16_t)(sn_pc + (int8_t)v); break; /* BMI */
            case 0x4C: ea = sn_fetch(); ea |= (uint16_t)sn_fetch() << 8; sn_pc = ea; break; /* JMP abs */
            case 0x20: ea = sn_fetch(); ea |= (uint16_t)sn_fetch() << 8; sn_push8((uint8_t)(sn_pc >> 8)); sn_push8((uint8_t)sn_pc); sn_pc = ea; break;
            case 0x60: ea = sn_pop8(); ea |= (uint16_t)sn_pop8() << 8; sn_pc = ea; break; /* RTS */
            case 0x40: sn_p = sn_pop8(); ea = sn_pop8(); ea |= (uint16_t)sn_pop8() << 8; sn_pc = ea; break; /* RTI */
            case 0x48: sn_push8((uint8_t)sn_a); break;
            case 0x68: sn_a = sn_pop8(); sn_set_nz8((uint8_t)sn_a); break;
            case 0xAA: sn_x = sn_a; sn_set_nz8((uint8_t)sn_x); break;
            case 0x8A: sn_a = sn_x; sn_set_nz8((uint8_t)sn_a); break;
            case 0xA8: sn_y = sn_a; sn_set_nz8((uint8_t)sn_y); break;
            case 0x98: sn_a = sn_y; sn_set_nz8((uint8_t)sn_a); break;
            case 0x9A: sn_sp = (uint16_t)(0x0100U | (sn_x & 0xFFU)); break;
            case 0xCB: break; /* WAI */
            case 0xDB: sn_halted = true; break; /* STP */
            default: break;
        }
    }
}

static void sn_build_builtin_rom(void) {
    memset(sn_rom_builtin, 0xEA, sizeof(sn_rom_builtin)); /* NOP fill */
    /* Assemble genuine 65C816 boot & VBlank loop at $00:8000 (offset 0) */
    static const uint8_t code[] = {
        0x78,             /* SEI */
        0x18, 0xFB,       /* CLC; XCE */
        0xA2, 0xFF, 0x9A, /* LDX #$FF; TXS */
        0xA9, 0x00, 0x8D, 0x00, 0x21, /* STA $2100 */
        0xA9, 0x80, 0x8D, 0x00, 0x42, /* Enable NMI */
        /* loop @ $8010: read JOY1H ($4219), mirror to $00, increment frame counter $01 */
        0xAD, 0x19, 0x42, /* LDA $4219 */
        0x85, 0x00,       /* STA $00 */
        0xA5, 0x01,       /* LDA $01 */
        0x1A,             /* INC A */
        0x85, 0x01,       /* STA $01 */
        0x4C, 0x10, 0x80, /* JMP $8010 */
    };
    memcpy(sn_rom_builtin, code, sizeof(code));
    /* Reset vector at $FFFC -> offset 0x0FFC in 4KB mirrored ROM */
    sn_rom_builtin[0x0FFC] = 0x00;
    sn_rom_builtin[0x0FFD] = 0x80;
    /* NMI vector -> $8010 */
    sn_rom_builtin[0x0FEA] = 0x10;
    sn_rom_builtin[0x0FEB] = 0x80;

    /* Set 16-bit BGR555 palette in CGRAM for built-in homebrew */
    static const uint16_t pal[8] = {
        0x1041, /* BG dark space */
        0x7FFF, /* white star */
        0x7EA0, /* cyan ship */
        0x03FF, /* yellow laser */
        0x001F, /* red meteor */
        0x03E0, /* green HUD */
        0x7C1F, /* magenta glow */
        0x3DEF, /* gray rock */
    };
    for (int i = 0; i < 8; i++) {
        sn_cgram[i * 2] = (uint8_t)(pal[i] & 0xFFU);
        sn_cgram[i * 2 + 1] = (uint8_t)(pal[i] >> 8);
    }
    /* Write 2BPP star tile (#1), ship tile (#2), meteor tile (#3) to VRAM */
    memset(sn_vram, 0, sizeof(sn_vram));
    sn_vram[1 * 16 + 6] = 0x18; sn_vram[1 * 16 + 8] = 0x18; /* star */
    static const uint8_t ship[8] = { 0x18,0x18,0x3C,0x3C,0x7E,0xFF,0xBD,0x81 };
    for (int r = 0; r < 8; r++) sn_vram[2 * 16 + r * 2 + 1] = ship[r];
    static const uint8_t met[8] = { 0x3C,0x7E,0xFF,0xDB,0xFF,0x7E,0x3C,0x00 };
    for (int r = 0; r < 8; r++) sn_vram[3 * 16 + r * 2] = met[r];
}

static void hb_reset(void) {
    hb_px = 120; hb_score = 0; hb_lives = 3; hb_frame = 0; hb_over = false;
    hb_shot_on = false;
    for (int i = 0; i < 4; i++) {
        hb_en_x[i] = 30 + i * 56;
        hb_en_y[i] = -20 - i * 48;
    }
}

static void sn_init(void) {
    memset(sn_wram, 0, sizeof(sn_wram));
    memset(sn_oam, 0, sizeof(sn_oam));
    sn_build_builtin_rom();
    sn_using_ext = false;
    g_api->k_strcpy(sn_rom_title, "AETHER STAR RUNNER (65C816)");
    g_api->k_strcpy(sn_status, "Homebrew 65C816 ativo! Use Setas + Z/X/Espaco.");
    sn_reset_cpu();
    hb_reset();
}

static uint32_t bgr555_to_rgb(uint16_t c) {
    uint32_t r = (c & 0x1FU) * 8U;
    uint32_t g = ((c >> 5) & 0x1FU) * 8U;
    uint32_t b = ((c >> 10) & 0x1FU) * 8U;
    return RGB(r, g, b);
}

static bool is_snes_ext(const char *name) {
    int n = (int)g_api->k_strlen(name);
    if (n < 5) return false;
    const char *ext = name + n - 4;
    return g_api->k_strcasecmp(ext, ".SMC") == 0 || g_api->k_strcasecmp(ext, ".SFC") == 0;
}

static void sn_scan_roms(void) {
    sn_rom_count = 0;
    if (!g_api->fat32_is_mounted || !g_api->fat32_is_mounted()) {
        g_api->k_strcpy(sn_status, "FAT32 nao montado. Coloque .SMC/.SFC em /ROMS.");
        return;
    }
    static const char *dirs[3] = { "/ROMS", "/SNES", "/" };
    fat32_entry_t list[16];
    for (int d = 0; d < 3 && sn_rom_count < 8; d++) {
        int n = g_api->fat32_list(dirs[d], list, 16);
        for (int i = 0; i < n && sn_rom_count < 8; i++) {
            if (list[i].is_dir) continue;
            if (is_snes_ext(list[i].name)) {
                g_api->k_strcpy(sn_rom_files[sn_rom_count], dirs[d]);
                if (d != 2) g_api->k_strcat(sn_rom_files[sn_rom_count], "/");
                g_api->k_strcat(sn_rom_files[sn_rom_count], list[i].name);
                sn_rom_count++;
            }
        }
    }
    sn_show_picker = true;
    if (sn_rom_count == 0) g_api->k_strcpy(sn_status, "Nenhum .SMC/.SFC encontrado em /ROMS, /SNES ou /.");
    else g_api->k_strcpy(sn_status, "Selecione uma ROM abaixo para carregar na CPU 65C816.");
}

static void sn_load_rom_file(const char *path) {
    uint32_t cap = 262144U; /* up to 256 KB LoROM */
    uint8_t *buf = (uint8_t *)g_api->kmalloc(cap);
    if (!buf) { g_api->k_strcpy(sn_status, "Sem RAM livre para ROM SNES."); return; }
    uint32_t got = 0;
    if (!g_api->fat32_read_file(path, buf, cap, &got) || got < 0x8000U) {
        g_api->kfree(buf);
        g_api->k_strcpy(sn_status, "Erro ao ler ROM .SMC/.SFC (min 32 KB).");
        return;
    }
    uint32_t off = (got % 1024U == 512U) ? 512U : 0U; /* strip SMC copier header */
    if (sn_ext_rom) g_api->kfree(sn_ext_rom);
    sn_ext_rom = buf + off; /* note: keep base pointer leak-free only on reload via copy */
    if (off > 0) memmove(buf, buf + off, got - off);
    sn_ext_rom = buf;
    sn_ext_rom_len = got - off;
    sn_using_ext = true;

    /* Extract LoROM title at 0x7FC0 */
    int k = 0;
    for (int i = 0; i < 21 && (0x7FC0U + (uint32_t)i) < sn_ext_rom_len; i++) {
        char ch = (char)sn_ext_rom[0x7FC0 + i];
        sn_rom_title[k++] = (ch >= 32 && ch <= 126) ? ch : ' ';
    }
    sn_rom_title[k] = '\0';
    sn_show_picker = false;
    sn_reset_cpu();
    g_api->k_strcpy(sn_status, "ROM LoROM carregada! Executando opcodes 65C816.");
}

static void sn_tick(void) {
    sn_step_cpu(64);
    if (!sn_using_ext && !hb_over) {
        hb_frame++;
        if (sn_joy1 & 0x0200U) { if (hb_px > 12) hb_px -= 5; } /* Left */
        if (sn_joy1 & 0x0100U) { if (hb_px < 236) hb_px += 5; } /* Right */
        if (hb_shot_on) {
            hb_shot_y -= 9;
            if (hb_shot_y < 0) hb_shot_on = false;
        }
        for (int i = 0; i < 4; i++) {
            hb_en_y[i] += 2 + (hb_score / 120);
            if (hb_shot_on && iabs32(hb_shot_x - hb_en_x[i]) < 14 && iabs32(hb_shot_y - hb_en_y[i]) < 14) {
                hb_shot_on = false;
                hb_score += 10;
                sfx_tone(720, 40);
                hb_rng = hb_rng * 1664525U + 1013904223U;
                hb_en_x[i] = 18 + (int)((hb_rng >> 16) % 210U);
                hb_en_y[i] = -14;
            }
            if (hb_en_y[i] > 192) {
                hb_rng = hb_rng * 1664525U + 1013904223U;
                hb_en_x[i] = 18 + (int)((hb_rng >> 16) % 210U);
                hb_en_y[i] = -12;
            }
            if (hb_en_y[i] > 168 && iabs32(hb_en_x[i] - hb_px) < 16) {
                hb_lives--;
                hb_en_y[i] = -20;
                sfx_noise(90);
                if (hb_lives <= 0) hb_over = true;
            }
        }
        sn_joy1 = 0;
    }
}

static void sn_draw_tile2bpp(int ox, int oy, int tile, int scale, uint32_t pal_base) {
    int base = tile * 16;
    for (int r = 0; r < 8; r++) {
        uint8_t p0 = sn_vram[(base + r * 2) & 0x3FFFU];
        uint8_t p1 = sn_vram[(base + r * 2 + 1) & 0x3FFFU];
        for (int c = 0; c < 8; c++) {
            uint8_t idx = (uint8_t)(((p0 >> (7 - c)) & 1U) | (((p1 >> (7 - c)) & 1U) << 1));
            if (idx == 0) continue;
            uint16_t bgr = (uint16_t)(sn_cgram[(pal_base + idx * 2) & 0x1FEU] |
                                      ((uint16_t)sn_cgram[(pal_base + idx * 2 + 1) & 0x1FFU] << 8));
            g_api->gfx_fill_rect(ox + c * scale, oy + r * scale, scale, scale, bgr555_to_rgb(bgr));
        }
    }
}

static void sn_draw(int cx, int cy, int cw, int ch) {
    g_api->gfx_fill_rect(cx, cy + 36, cw, ch - 36, C_BG);

    /* Control bar */
    g_api->gfx_fill_rect(cx, cy + 36, cw, 34, RGB(24, 30, 48));
    g_api->gfx_draw_text_bold(cx + 12, cy + 46, sn_rom_title, C_ACCENT);
    g_api->gfx_fill_rounded_rect(cx + cw - 294, cy + 41, 108, 24, 4, RGB(59, 130, 246));
    g_api->gfx_draw_text_bold(cx + cw - 284, cy + 46, "Abrir .SMC", C_WHITE);
    g_api->gfx_fill_rounded_rect(cx + cw - 178, cy + 41, 86, 24, 4, RGB(22, 163, 74));
    g_api->gfx_draw_text_bold(cx + cw - 168, cy + 46, "Homebrew", C_WHITE);
    g_api->gfx_fill_rounded_rect(cx + cw - 84, cy + 41, 72, 24, 4, RGB(124, 58, 237));
    g_api->gfx_draw_text_bold(cx + cw - 70, cy + 46, "Reset", C_WHITE);

    /* SNES 256x200 screen scaled 2x centered */
    int sx = cx + (cw - 512) / 2;
    int sy = cy + 78;
    int sw = 512, sh = 320;
    uint16_t bg_bgr = (uint16_t)(sn_cgram[0] | ((uint16_t)sn_cgram[1] << 8));
    g_api->gfx_fill_rect(sx, sy, sw, sh, sn_using_ext ? RGB(10, 12, 24) : bgr555_to_rgb(bg_bgr));
    g_api->gfx_rect(sx - 2, sy - 2, sw + 4, sh + 4, C_BORDER);

    if (sn_show_picker) {
        g_api->gfx_fill_rounded_rect(sx + 28, sy + 20, sw - 56, sh - 40, 6, RGB(18, 26, 42));
        g_api->gfx_rect(sx + 28, sy + 20, sw - 56, sh - 40, C_ACCENT);
        g_api->gfx_draw_text_bold(sx + 44, sy + 32, "ROMs SNES (.SMC / .SFC) em FAT32:", C_WHITE);
        if (sn_rom_count == 0) {
            g_api->gfx_draw_text(sx + 44, sy + 64, "Nenhuma ROM encontrada em /ROMS, /SNES ou /.", C_YELLOW);
            g_api->gfx_draw_text(sx + 44, sy + 88, "Copie arquivos .SMC/.SFC para o pendrive ou", C_MUTED);
            g_api->gfx_draw_text(sx + 44, sy + 106, "clique em 'Homebrew' para jogar Aether Star Runner.", C_MUTED);
        } else {
            for (int i = 0; i < sn_rom_count; i++) {
                int ry = sy + 62 + i * 28;
                g_api->gfx_fill_rect(sx + 44, ry, sw - 88, 24, RGB(34, 48, 76));
                g_api->gfx_draw_text(sx + 54, ry + 5, sn_rom_files[i], C_WHITE);
            }
        }
        g_api->gfx_fill_rounded_rect(sx + sw - 120, sy + sh - 56, 76, 24, 4, C_RED);
        g_api->gfx_draw_text_bold(sx + sw - 104, sy + sh - 51, "Fechar", C_WHITE);
    } else if (!sn_using_ext) {
        /* Starfield BG1 */
        for (int i = 0; i < 28; i++) {
            int stx = sx + ((i * 73 + hb_frame * (i & 1 ? 0 : 0)) % sw);
            int sty = sy + ((i * 41 + hb_frame * (1 + (i & 1))) % sh);
            g_api->gfx_fill_rect(stx, sty, 2, 2, RGB(210, 225, 255));
        }
        /* Meteors / Enemies rendered using SNES VRAM tile #3 */
        for (int i = 0; i < 4; i++) {
            if (hb_en_y[i] >= 0 && hb_en_y[i] < 190) {
                sn_draw_tile2bpp(sx + hb_en_x[i] * 2, sy + (hb_en_y[i] * sh) / 200, 3, 2, 8);
            }
        }
        /* Laser shot */
        if (hb_shot_on) {
            g_api->gfx_fill_rect(sx + hb_shot_x * 2 + 6, sy + (hb_shot_y * sh) / 200, 4, 14, C_YELLOW);
        }
        /* Player ship rendered using SNES VRAM tile #2 */
        sn_draw_tile2bpp(sx + hb_px * 2, sy + sh - 34, 2, 2, 4);

        char hud[48], nb[12];
        g_api->k_strcpy(hud, "SCORE: "); g_api->k_itoa(hb_score, nb); g_api->k_strcat(hud, nb);
        g_api->k_strcat(hud, "   VIDAS: "); g_api->k_itoa(hb_lives, nb); g_api->k_strcat(hud, nb);
        g_api->gfx_draw_text_bold(sx + 12, sy + 10, hud, C_GREEN);

        if (hb_over) {
            g_api->gfx_draw_text_bold(sx + 185, sy + 140, "GAME OVER!", C_RED);
            g_api->gfx_draw_text(sx + 150, sy + 166, "Pressione Enter/R para jogar", C_WHITE);
        }
    } else {
        /* External ROM live 65C816/VRAM visualizer + tile preview */
        char reg[64], hx[12];
        g_api->gfx_draw_text_bold(sx + 18, sy + 18, "SNES-Lite 65C816 Executando LoROM", C_YELLOW);
        g_api->k_strcpy(reg, "PC=0x"); g_api->k_utoa(sn_pc, hx, 16); g_api->k_strcat(reg, hx);
        g_api->k_strcat(reg, " A=0x"); g_api->k_utoa(sn_a, hx, 16); g_api->k_strcat(reg, hx);
        g_api->k_strcat(reg, " X=0x"); g_api->k_utoa(sn_x, hx, 16); g_api->k_strcat(reg, hx);
        g_api->k_strcat(reg, " Y=0x"); g_api->k_utoa(sn_y, hx, 16); g_api->k_strcat(reg, hx);
        g_api->gfx_draw_text(sx + 18, sy + 44, reg, C_ACCENT);
        g_api->k_strcpy(reg, "VRAM[0..255] Tile Preview | BG1SC=0x");
        g_api->k_utoa(sn_bg1sc, hx, 16); g_api->k_strcat(reg, hx);
        g_api->gfx_draw_text(sx + 18, sy + 68, reg, C_MUTED);
        for (int t = 0; t < 32; t++) {
            sn_draw_tile2bpp(sx + 18 + (t % 8) * 28, sy + 96 + (t / 8) * 28, t, 3, 0);
        }
        g_api->gfx_draw_text(sx + 18, sy + 230, "Nota: SNES-Lite usa subset 65C816 + PPU 2BPP (sem SPC700/Mode7).", C_MUTED);
    }

    /* Footer */
    g_api->gfx_draw_text(cx + 12, cy + ch - 46, sn_status, C_YELLOW);
    g_api->gfx_draw_text(cx + 12, cy + ch - 26, "SNES-Lite | Setas Esq/Dir mover | Z/X/Espaco atirar | Enter/R reiniciar | O abrir ROM", C_MUTED);
}

/* ========================================================================== */
/* Top Bar & .AEX Entry Point                                                 */
/* ========================================================================== */
static void draw_topbar(int cx, int cy, int cw) {
    g_api->gfx_fill_rect(cx, cy, cw, 36, C_BAR);
    g_api->gfx_line(cx, cy + 36, cx + cw, cy + 36, C_ACCENT);

    g_api->gfx_fill_rounded_rect(cx + 10, cy + 6, 124, 24, 4, C_RED);
    g_api->gfx_draw_text_bold(cx + 22, cy + 11, "DOOM Real", C_WHITE);

    g_api->gfx_fill_rounded_rect(cx + 142, cy + 6, 138, 24, 4, g_tab == 1 ? RGB(124, 58, 237) : C_CARD);
    g_api->gfx_draw_text_bold(cx + 158, cy + 11, "Emulador SNES", C_WHITE);

    g_api->gfx_fill_rounded_rect(cx + 288, cy + 6, 128, 24, 4, RGB(22, 163, 74));
    g_api->gfx_draw_text_bold(cx + 306, cy + 11, "Downloads", C_WHITE);

    g_api->gfx_draw_text(cx + cw - 208, cy + 11, "Aether Arcade (.AEX)", C_MUTED);
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_api = api;
    if (!g_inited) {
        g_inited = true;
        dm_reset();
        sn_init();
    }

    switch (op) {
        case AEX_OP_INIT:
            g_inited = true;
            dm_reset();
            sn_init();
            return 1;

        case AEX_OP_DRAW:
            draw_topbar(a, b, c);
            if (g_tab == 0) dm_draw(a, b, c, d);
            else sn_draw(a, b, c, d);
            return 1;

        case AEX_OP_MOUSE: {
            const mouse_state_t *ms = (const mouse_state_t *)ptr;
            if (!ms) return 0;
            int cx = a, cy = b, cw = c, ch = d;
            if (g_tab == 0 && ms->locked && ms->dx != 0 && !ms->left_pressed) {
                dm_ang = (dm_ang + ms->dx / 2) & 255;
                return 1;
            }
            if (!ms->left_pressed) return 0;
            if (hit_rect(ms, cx + 10, cy + 6, 124, 24)) {
                if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(false, 0, 0);
                if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(false);
                if (g_api->gui_open_app) g_api->gui_open_app(WIN_DOOM);
                return 1;
            }
            if (hit_rect(ms, cx + 142, cy + 6, 138, 24)) {
                g_tab = 1;
                if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(false, 0, 0);
                if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(false);
                return 1;
            }
            if (hit_rect(ms, cx + 288, cy + 6, 128, 24)) {
                if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(false, 0, 0);
                if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(false);
                if (g_api->gui_open_app) g_api->gui_open_app(WIN_STORE);
                return 1;
            }
            if (g_tab == 0) {
                if (hit_rect(ms, cx + cw - 224, cy + ch - 48, 100, 28)) {
                    bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
                    if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(!locked, cx + cw / 2, cy + 36 + (ch - 96) / 2);
                    if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(!locked);
                    return 1;
                }
                if (hit_rect(ms, cx + cw - 116, cy + ch - 48, 102, 28)) { dm_reset(); return 1; }
                if (ms->y >= cy + 36 && ms->y < cy + ch - 60) {
                    if (g_api->mouse_set_pointer_lock && (!g_api->mouse_is_pointer_lock || !g_api->mouse_is_pointer_lock())) {
                        g_api->mouse_set_pointer_lock(true, cx + cw / 2, cy + 36 + (ch - 96) / 2);
                        if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(true);
                    }
                    dm_fire();
                    return 1;
                }
            } else {
                if (hit_rect(ms, cx + cw - 294, cy + 41, 108, 24)) { sn_scan_roms(); return 1; }
                if (hit_rect(ms, cx + cw - 178, cy + 41, 86, 24)) { sn_init(); sn_show_picker = false; return 1; }
                if (hit_rect(ms, cx + cw - 84, cy + 41, 72, 24)) { sn_reset_cpu(); hb_reset(); return 1; }
                if (sn_show_picker) {
                    int sx = cx + (cw - 512) / 2, sy = cy + 78;
                    if (hit_rect(ms, sx + 512 - 120, sy + 320 - 56, 76, 24)) { sn_show_picker = false; return 1; }
                    for (int i = 0; i < sn_rom_count; i++) {
                        if (hit_rect(ms, sx + 44, sy + 62 + i * 28, 512 - 88, 24)) {
                            sn_load_rom_file(sn_rom_files[i]);
                            return 1;
                        }
                    }
                }
            }
            return 0;
        }

        case AEX_OP_KEY: {
            uint8_t k = (uint8_t)a;
            if (g_tab == 0) {
                int32_t fx = (fp_cos(dm_ang) * 48) / 1024;
                int32_t fy = (fp_sin(dm_ang) * 48) / 1024;
                int32_t sx = (-fp_sin(dm_ang) * 40) / 1024;
                int32_t sy = (fp_cos(dm_ang) * 40) / 1024;
                if (k == 'l' || k == 'L') {
                    bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
                    if (g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(!locked, 512, 360);
                    if (g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(!locked);
                    return 1;
                }
                if (k == 'w' || k == 'W' || k == KEY_UP)    { dm_move(fx, fy); return 1; }
                if (k == 's' || k == 'S' || k == KEY_DOWN)  { dm_move(-fx, -fy); return 1; }
                if (k == 'a' || k == 'A')                   { dm_move(-sx, -sy); return 1; }
                if (k == 'd' || k == 'D')                   { dm_move(sx, sy); return 1; }
                if (k == 'q' || k == 'Q' || k == KEY_LEFT)  { dm_ang = (dm_ang - 10) & 255; return 1; }
                if (k == 'e' || k == 'E' || k == KEY_RIGHT) { dm_ang = (dm_ang + 10) & 255; return 1; }
                if (k == ' ')                               { dm_fire(); return 1; }
                if (k == 'f' || k == 'F')                   { dm_use_door(); return 1; }
                if (k == 'r' || k == 'R')                   { dm_reset(); return 1; }
            } else {
                if (k == KEY_LEFT || k == 'a' || k == 'A')  { sn_joy1 |= 0x0200U; return 1; }
                if (k == KEY_RIGHT || k == 'd' || k == 'D') { sn_joy1 |= 0x0100U; return 1; }
                if (k == 'z' || k == 'Z' || k == 'x' || k == 'X' || k == ' ') {
                    if (!hb_shot_on && !hb_over) {
                        hb_shot_on = true;
                        hb_shot_x = hb_px;
                        hb_shot_y = 166;
                        sfx_tone(920, 28);
                    }
                    return 1;
                }
                if (k == '\n' || k == '\r' || k == 'r' || k == 'R') { sn_reset_cpu(); hb_reset(); return 1; }
                if (k == 'o' || k == 'O') { sn_scan_roms(); return 1; }
                if (k == KEY_ESC && sn_show_picker) { sn_show_picker = false; return 1; }
            }
            return 0;
        }

        case AEX_OP_TICK: {
            uint32_t now = (uint32_t)a;
            if ((now - g_last_tick_ms) < 50U) return 0;
            g_last_tick_ms = now;
            if (g_tab == 0) dm_tick();
            else sn_tick();
            return 1;
        }

        default: return 0;
    }
}
