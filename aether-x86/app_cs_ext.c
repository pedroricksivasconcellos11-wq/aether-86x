/*
 * Aether-x86 OS v3.19 - CS.AEX (Counter-Strike 1.6 3D Port - GoldSrc Software Renderer)
 * Pure freestanding 32-bit C (zero libc, zero float, zero 64-bit div).
 * Features:
 *   - 312x168 truecolor RGBA32 software 3D engine (2x upscaled to 624x336 via gfx_blit_rgba32_2x)
 *   - Procedural 64x64 wall & floor textures + DDA raycaster + precomputed floor-cast LUT
 *   - 3 classic maps: de_dust2, de_inferno, cs_assault
 *   - 8 authentic weapons (Knife, USP-S, Deagle, MP5, P90, AK-47, M4A1-S, AWP 2.5x scope)
 *   - Buy menu [B] + HE Grenade [G] + Flashbang [F] + Kevlar+Helmet + Defuse Kit [E]
 *   - AI Bots with patrol/alert/combat, headshots, dynamic C4 planting/defusing, TAB scoreboard
 *   - Mouse Pointer Lock [L] / Click viewport (ESC to release), smooth pitch & yaw look
 */
#include "aex_abi.h"
#include "keyboard.h"
#include "string.h"

/* Window & HUD UI 0x00RRGGBB colors */
#define RGB(r, g, b) ((uint32_t)(((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b)))

/* Framebuffer RGBA32 pixels for gfx_blit_rgba32_2x: LE memory [R,G,B,A] */
#define FB_PX(r, g, b) ((uint32_t)(0xFF000000U | ((uint32_t)(r) & 0xFFU) | (((uint32_t)(g) & 0xFFU) << 8) | (((uint32_t)(b) & 0xFFU) << 16)))

#define C_BG        RGB(14, 18, 24)
#define C_BAR       RGB(20, 26, 36)
#define C_CARD      RGB(28, 36, 48)
#define C_BORDER    RGB(71, 85, 105)
#define C_CT        RGB(56, 189, 248)
#define C_T         RGB(245, 158, 11)
#define C_RED       RGB(239, 68, 68)
#define C_GREEN     RGB(34, 197, 94)
#define C_YELLOW    RGB(250, 204, 21)
#define C_WHITE     RGB(248, 250, 252)
#define C_MUTED     RGB(148, 163, 184)
#define C_HUD_BG    RGB(10, 14, 20)

#define FB_W        312
#define FB_H        168
#define VIEW_W      624
#define VIEW_H      336
#define MAP_W       24
#define MAP_H       20
#define MAP_COUNT   3
#define TEX_SZ      64
#define TEX_COUNT   8
#define MAX_BOTS    5
#define MAX_KILLF   5
#define FP_ONE      256

enum {
    W_KNIFE = 0,
    W_USP   = 1,
    W_DEAGLE= 2,
    W_MP5   = 3,
    W_P90   = 4,
    W_AK47  = 5,
    W_M4A1  = 6,
    W_AWP   = 7,
    W_COUNT = 8
};

typedef struct {
    const char *name;
    const char *short_name;
    int price;
    int dmg;
    int hs_mult;     /* x10 (e.g. 28 = 2.8x) */
    int fire_ms;
    int mag_size;
    int reserve_max;
    int reload_ms;
    int range;       /* in map tiles * 256 */
    int spread_deg;
    int recoil;
    int auto_fire;
} weapon_def_t;

static const weapon_def_t G_WEAPONS[W_COUNT] = {
    { "Knife",        "KNIFE",     0,  55, 20,  340,  0,   0,    0,  390, 0,  6, 0 },
    { "USP-S",        "USP-S",   200,  34, 27,  200, 12,  36, 1050, 3400, 1,  7, 0 },
    { "Desert Eagle", "DEAGLE",  650,  58, 30,  320,  7,  35, 1300, 4200, 1, 14, 0 },
    { "MP5-Navy",     "MP5",    1500,  25, 23,   95, 30, 120, 1400, 2600, 2,  5, 1 },
    { "P90",          "P90",    2350,  23, 21,   78, 50, 100, 1650, 2500, 3,  4, 1 },
    { "AK-47",        "AK-47",  2500,  39, 30,  112, 30,  90, 1600, 4200, 2, 10, 1 },
    { "M4A1-S",       "M4A1-S", 3100,  35, 28,  100, 30,  90, 1500, 4200, 1,  8, 1 },
    { "AWP",          "AWP",    4750, 120, 25, 1100, 10,  30, 2100, 5600, 0, 20, 0 },
};

/*
 * Map tile legend:
 *   0 = standard floor, 8 = Bombsite A marker floor, 9 = CT/T spawn floor
 *   1 = sandstone, 2 = brick/arch, 3 = wooden crate, 4 = double doors,
 *   5 = warehouse metal, 6 = stone pillar, 7 = concrete wall
 */
static const uint8_t G_MAPS[MAP_COUNT][MAP_H][MAP_W] = {
    /* 0: de_dust2 (Long A + Mid + Short/Catwalk + Bombsite A) */
    {
        {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1},
        {1,9,9,0,0,0,1,0,0,0,0,0,0,0,1,8,8,8,8,0,0,0,0,1},
        {1,9,9,0,3,0,1,0,3,0,0,3,0,0,0,8,8,8,8,3,0,3,0,1},
        {1,0,0,0,0,0,2,0,0,0,0,0,0,0,4,8,8,8,8,0,0,0,0,1},
        {1,0,1,1,0,1,1,1,0,0,6,0,0,0,1,0,0,0,0,0,3,0,0,1},
        {1,0,1,0,0,0,0,1,0,0,0,0,0,0,1,0,3,3,0,0,0,0,0,1},
        {1,0,1,0,3,0,0,0,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,1},
        {1,0,1,0,0,0,0,1,0,1,1,4,1,0,1,1,0,0,1,1,0,0,0,1},
        {1,0,2,0,0,0,0,0,0,1,0,0,1,0,0,0,0,0,0,1,0,3,0,1},
        {1,0,1,0,6,0,0,1,0,0,0,0,0,0,0,3,0,0,0,1,0,0,0,1},
        {1,0,1,0,0,0,0,1,0,0,3,0,0,0,0,0,0,0,0,2,0,0,0,1},
        {1,0,1,1,0,1,1,1,0,0,0,0,0,1,0,0,3,0,0,1,0,0,0,1},
        {1,0,0,0,0,0,0,0,0,1,2,1,0,1,0,0,0,0,0,1,0,3,0,1},
        {1,0,3,0,0,6,0,0,0,1,0,1,0,0,0,0,0,3,0,0,0,0,0,1},
        {1,0,0,0,0,0,0,0,0,0,0,0,0,1,0,0,0,0,0,1,0,0,0,1},
        {1,0,0,3,0,0,1,0,0,0,0,0,1,1,0,0,3,0,0,0,0,0,0,1},
        {1,0,0,0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,9,9,9,9,0,1},
        {1,0,3,0,0,0,0,0,0,6,0,0,0,0,0,0,0,0,9,9,9,9,0,1},
        {1,0,0,0,0,0,1,0,0,0,0,0,1,0,0,0,3,0,9,9,9,9,0,1},
        {1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1},
    },
    /* 1: de_inferno (Apartments + Mid + Banana + Bombsite A) */
    {
        {2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2},
        {2,9,9,0,0,0,2,0,0,0,0,0,2,0,0,8,8,8,8,0,0,0,0,2},
        {2,9,9,0,3,0,2,0,6,0,0,0,0,0,3,8,8,8,8,0,3,0,0,2},
        {2,0,0,0,0,0,0,0,0,0,3,0,2,0,0,8,8,8,8,0,0,0,0,2},
        {2,0,2,2,0,2,2,0,0,0,0,0,2,2,0,2,2,0,2,2,0,3,0,2},
        {2,0,2,0,0,0,0,0,2,0,6,0,0,0,0,0,0,0,0,0,0,0,0,2},
        {2,0,2,0,3,0,0,0,2,0,0,0,3,0,0,0,6,0,0,3,0,0,0,2},
        {2,0,0,0,0,0,2,0,2,2,0,2,2,0,2,0,0,0,2,2,0,2,0,2},
        {2,0,2,0,6,0,2,0,0,0,0,0,0,0,2,0,3,0,0,0,0,2,0,2},
        {2,0,2,0,0,0,0,0,3,0,0,3,0,0,0,0,0,0,0,0,0,0,0,2},
        {2,0,2,2,0,2,2,0,0,0,6,0,0,2,2,0,2,0,3,0,2,2,0,2},
        {2,0,0,0,0,0,0,0,2,0,0,0,0,2,0,0,2,0,0,0,0,2,0,2},
        {2,0,3,0,0,3,0,0,2,0,3,0,0,0,0,0,0,0,6,0,0,0,0,2},
        {2,0,0,0,2,2,2,0,0,0,0,0,2,0,3,0,2,0,0,0,3,0,0,2},
        {2,0,6,0,0,0,0,0,0,0,0,0,2,0,0,0,2,0,0,0,0,0,0,2},
        {2,0,0,0,3,0,0,2,0,3,0,0,0,0,0,0,0,0,9,9,9,0,0,2},
        {2,0,0,0,0,0,0,2,0,0,0,0,0,2,0,3,0,0,9,9,9,0,0,2},
        {2,0,3,0,0,0,0,0,0,6,0,0,0,2,0,0,0,0,9,9,9,0,0,2},
        {2,0,0,0,0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2},
        {2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2},
    },
    /* 2: cs_assault (Warehouse Steel + Loading Bay + Roof Corridor + Hostage/Bomb Room) */
    {
        {5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5},
        {5,9,9,0,0,0,0,5,0,0,0,0,0,0,5,8,8,8,8,0,0,0,0,5},
        {5,9,9,0,3,0,0,0,0,3,0,0,3,0,0,8,8,8,8,0,3,0,0,5},
        {5,0,0,0,0,0,0,5,0,0,0,0,0,0,5,8,8,8,8,0,0,0,0,5},
        {5,0,5,5,0,5,5,5,0,0,7,0,0,0,5,5,0,5,5,5,0,0,0,5},
        {5,0,5,0,0,0,0,0,0,0,0,0,3,0,0,0,0,0,0,5,0,3,0,5},
        {5,0,5,0,3,0,3,0,5,0,0,0,0,0,7,0,0,7,0,0,0,0,0,5},
        {5,0,0,0,0,0,0,0,5,5,0,5,5,0,5,0,0,5,0,5,5,0,0,5},
        {5,0,5,0,7,0,0,0,0,0,0,0,0,0,0,0,3,0,0,0,5,0,0,5},
        {5,0,5,0,0,0,3,0,5,0,3,0,5,0,5,0,0,0,0,0,0,0,0,5},
        {5,0,5,5,0,5,5,0,5,0,0,0,5,0,5,5,0,5,5,0,5,0,0,5},
        {5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5,0,0,5},
        {5,0,3,0,0,7,0,0,0,5,0,5,0,0,3,0,0,3,0,0,0,0,0,5},
        {5,0,0,0,0,0,0,3,0,5,0,5,0,5,5,0,5,5,0,0,3,0,0,5},
        {5,0,5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,5},
        {5,0,5,0,3,0,5,0,0,7,0,0,0,3,0,0,0,0,9,9,9,0,0,5},
        {5,0,0,0,0,0,5,0,0,0,0,0,0,0,0,0,0,0,9,9,9,0,0,5},
        {5,0,0,3,0,0,0,0,0,0,3,0,5,0,0,3,0,0,9,9,9,0,0,5},
        {5,0,0,0,0,0,5,0,0,0,0,0,5,0,0,0,0,0,0,0,0,0,0,5},
        {5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5,5},
    }
};

static const char *G_MAP_NAMES[MAP_COUNT] = { "de_dust2", "de_inferno", "cs_assault" };

typedef struct {
    int32_t  x, y;       /* fixed-point * 256 */
    int32_t  vx, vy;
    int      hp;
    int      max_hp;
    bool     alive;
    int      state;      /* 0=patrol, 1=alert */
    uint32_t next_shot_ms;
    uint32_t hurt_until_ms;
    uint32_t flash_until_ms;
    uint32_t blind_until_ms;
    const char *name;
    int      kills_on_us;
} bot_t;

typedef struct {
    char     text[40];
    uint32_t color;
    uint32_t until_ms;
} killfeed_t;

typedef struct {
    bool     active;
    bool     is_flash;
    int32_t  x, y;
    int32_t  vx, vy;
    uint32_t detonate_ms;
} nade_t;

static const aex_api_t *g_api = NULL;
static bool      g_inited = false;
static uint32_t *g_fb = NULL;                  /* 312x168 RGBA32 framebuffer */
static uint32_t *g_tex = NULL;                 /* 8 * 64x64 procedural textures */
static int32_t   g_zbuf[FB_W];                 /* perpendicular distance per ray column */
static int32_t   g_row_dist[FB_H];             /* precomputed floor/ceil distance LUT */
static uint32_t  g_rng = 0xC5162026U;
static uint32_t  g_last_tick_ms = 0;

/* Game phase: 0=title, 1=playing, 2=round_win, 3=round_loss, 4=buy_menu */
static int g_phase = 0;
static int g_map_idx = 0;
static int g_ct_score = 0;
static int g_t_score = 0;
static int g_round = 1;
static int g_money = 1600;
static int g_kills = 0;
static int g_deaths = 0;
static int g_headshots = 0;
static bool g_show_scoreboard = false;

/* Player */
static int32_t  g_px = 0, g_py = 0;
static int      g_ang = 0;         /* 0..255 */
static int      g_pitch = 0;       /* -36..+36 software horizon offset */
static int      g_hp = 100;
static int      g_armor = 0;
static bool     g_helmet = false;
static bool     g_has_kit = false;
static int      g_he_count = 0;
static int      g_flash_count = 0;
static int      g_weapon = W_USP;
static bool     g_owned[W_COUNT];
static int      g_ammo[W_COUNT];
static int      g_reserve[W_COUNT];
static bool     g_reloading = false;
static uint32_t g_reload_done_ms = 0;
static uint32_t g_next_fire_ms = 0;
static uint32_t g_muzzle_until_ms = 0;
static uint32_t g_hitmark_until_ms = 0;
static bool     g_hitmark_hs = false;
static uint32_t g_hurt_until_ms = 0;
static uint32_t g_flash_screen_until_ms = 0;
static int      g_recoil_kick = 0;
static int      g_cross_spread = 0;
static bool     g_scoped = false;
static int      g_bob = 0;

/* Objective (C4 Bomb at Bombsite A) */
static bool     g_bomb_planted = false;
static int32_t  g_bomb_x = 16 * FP_ONE + 128;
static int32_t  g_bomb_y = 2 * FP_ONE + 128;
static uint32_t g_bomb_explode_ms = 0;
static uint32_t g_bomb_next_beep_ms = 0;
static uint32_t g_bomb_autoplant_ms = 0;
static int      g_defuse_pct = 0;
static uint32_t g_round_end_ms = 0;
static uint32_t g_round_msg_until_ms = 0;
static char     g_round_msg[52];
static char     g_status_msg[60];

static bot_t      g_bots[MAX_BOTS];
static killfeed_t g_kf[MAX_KILLF];
static nade_t     g_nade;
static int        g_last_mx = -1;
static int        g_last_my = -1;

static const int16_t G_SIN64[65] = {
       0,   6,  12,  19,  25,  31,  37,  44,
      50,  56,  62,  68,  74,  80,  86,  92,
      98, 104, 109, 115, 121, 126, 132, 137,
     142, 147, 152, 157, 162, 167, 172, 176,
     181, 185, 189, 194, 198, 202, 206, 209,
     213, 216, 220, 223, 226, 229, 232, 234,
     237, 239, 241, 243, 245, 247, 248, 250,
     251, 252, 253, 254, 255, 255, 256, 256,
     256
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
    .win_w       = 640,
    .win_h       = 468,
    .title       = "Counter-Strike 1.6 (3D .AEX)",
    .reserved    = { 0, 0 },
};

static int32_t fp_sin(int ang) {
    ang &= 255;
    if (ang < 64)  return G_SIN64[ang];
    if (ang < 128) return G_SIN64[128 - ang];
    if (ang < 192) return -G_SIN64[ang - 128];
    return -G_SIN64[256 - ang];
}

static int32_t fp_cos(int ang) { return fp_sin(ang + 64); }
static int32_t iabs32(int32_t v) { return v < 0 ? -v : v; }

static uint32_t cs_rand(void) {
    if (g_api && g_api->timer_get_ticks) g_rng ^= g_api->timer_get_ticks() * 2654435761U;
    g_rng = g_rng * 1664525U + 1013904223U;
    return g_rng;
}

static uint32_t isqrt32(uint32_t n) {
    uint32_t x = n, y = 1U;
    if (n == 0U) return 0U;
    while (x > y) {
        x = (x + y) >> 1;
        y = n / x;
    }
    return x;
}

static uint32_t scale_fb_px(uint32_t px, int num, int den) {
    if (den <= 0 || num >= den) return px;
    if (num <= 0) return FB_PX(0, 0, 0);
    uint32_t r = ((px & 0xFFU) * (uint32_t)num) / (uint32_t)den;
    uint32_t g = (((px >> 8) & 0xFFU) * (uint32_t)num) / (uint32_t)den;
    uint32_t b = (((px >> 16) & 0xFFU) * (uint32_t)num) / (uint32_t)den;
    return FB_PX(r, g, b);
}

static void sfx_tone(uint32_t hz, uint32_t ms) {
    if (g_api && g_api->hda_play_sfx) g_api->hda_play_sfx(hz, ms);
}

static void sfx_noise(uint32_t ms) {
    if (g_api && g_api->hda_play_noise) g_api->hda_play_noise(ms);
    else sfx_tone(130, ms);
}

static void cs_set_lock(bool on, int lx, int ly) {
    if (g_api && g_api->mouse_set_pointer_lock) g_api->mouse_set_pointer_lock(on, lx, ly);
    if (g_api && g_api->gfx_set_cursor_hidden) g_api->gfx_set_cursor_hidden(on);
    g_last_mx = -1;
    g_last_my = -1;
}

static bool hit_rect(const mouse_state_t *ms, int x, int y, int w, int h) {
    return ms->x >= x && ms->x < x + w && ms->y >= y && ms->y < y + h;
}

static uint8_t map_at(int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= MAP_W || ty >= MAP_H) return 1U;
    return G_MAPS[g_map_idx][ty][tx];
}

static bool is_solid_tile(uint8_t t) {
    return (t >= 1U && t <= 7U);
}

static bool is_solid_xy(int32_t x, int32_t y) {
    return is_solid_tile(map_at(x >> 8, y >> 8));
}

static bool line_of_sight(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    int32_t dx = x1 - x0;
    int32_t dy = y1 - y0;
    int32_t adx = iabs32(dx), ady = iabs32(dy);
    int steps = (int)((adx > ady ? adx : ady) >> 5);
    if (steps < 2) steps = 2;
    if (steps > 180) steps = 180;
    for (int i = 1; i < steps; i++) {
        int32_t sx = x0 + (dx * i) / steps;
        int32_t sy = y0 + (dy * i) / steps;
        if (is_solid_xy(sx, sy)) return false;
    }
    return true;
}

/* Generate crisp 64x64 procedural GoldSrc-style textures */
static void init_engine_buffers(void) {
    if (!g_fb && g_api && g_api->kmalloc) {
        g_fb = (uint32_t *)g_api->kmalloc(FB_W * FB_H * 4U);
    }
    if (!g_tex && g_api && g_api->kmalloc) {
        g_tex = (uint32_t *)g_api->kmalloc(TEX_COUNT * TEX_SZ * TEX_SZ * 4U);
    }
    /* Floor/ceiling perpendicular row distance LUT */
    for (int d = 1; d < FB_H; d++) {
        g_row_dist[d] = (int32_t)((128U * (uint32_t)FB_H) / (uint32_t)d);
    }
    g_row_dist[0] = 8192;

    if (!g_tex) return;
    for (int t = 0; t < TEX_COUNT; t++) {
        uint32_t *tp = g_tex + t * TEX_SZ * TEX_SZ;
        for (int y = 0; y < TEX_SZ; y++) {
            for (int x = 0; x < TEX_SZ; x++) {
                uint32_t h = (uint32_t)((x * 73856093U) ^ (y * 19349663U) ^ ((uint32_t)t * 83492791U));
                int noise = (int)((h >> 8) & 15U) - 8;
                int r = 140, g = 140, b = 140;

                if (t == 0) { /* Floor sand / cobblestone / concrete */
                    r = 178 + noise; g = 152 + noise; b = 108 + noise;
                    if ((x & 31) == 0 || (y & 31) == 0) { r -= 16; g -= 16; b -= 12; }
                } else if (t == 1) { /* Dust2 Sandstone Wall */
                    int mortar = ((y & 15) == 0) || (((x + ((y >> 4) & 1) * 16) & 31) == 0);
                    r = mortar ? 148 : 204 + noise;
                    g = mortar ? 124 : 174 + noise;
                    b = mortar ? 88  : 122 + noise;
                    if (y < 6) { r -= 24; g -= 20; b -= 16; }
                } else if (t == 2) { /* Inferno Red/Brown Brick */
                    int mortar = ((y & 7) == 0) || (((x + ((y >> 3) & 1) * 8) & 15) == 0);
                    r = mortar ? 110 : 162 + noise;
                    g = mortar ? 98  : 86 + (noise >> 1);
                    b = mortar ? 86  : 68 + (noise >> 1);
                } else if (t == 3) { /* Military Wooden Ammo Crate */
                    int edge = (x < 4 || x >= 60 || y < 4 || y >= 60);
                    int diag = (iabs32(x - y) < 3 || iabs32((63 - x) - y) < 3);
                    int plank = ((y & 7) == 0);
                    r = (edge || diag) ? 118 : (plank ? 94 : 158 + (noise >> 1));
                    g = (edge || diag) ? 84  : (plank ? 68 : 114 + (noise >> 1));
                    b = (edge || diag) ? 46  : (plank ? 38 : 62);
                } else if (t == 4) { /* Mid Steel/Oak Double Door */
                    int frame = (x < 5 || x >= 59 || x == 31 || x == 32);
                    int rivet = ((x == 9 || x == 54) && (y == 12 || y == 32 || y == 52));
                    r = rivet ? 190 : (frame ? 58 : 108 + (noise >> 1));
                    g = rivet ? 195 : (frame ? 44 : 80 + (noise >> 1));
                    b = rivet ? 205 : (frame ? 32 : 52 + (noise >> 1));
                } else if (t == 5) { /* cs_assault Ribbed Metal Wall + Hazard Band */
                    int rib = (x & 7) < 3 ? 16 : -10;
                    if (y >= 46 && y <= 54) {
                        int stripe = ((x + y) & 15) < 8;
                        r = stripe ? 220 : 28; g = stripe ? 175 : 28; b = stripe ? 22 : 28;
                    } else {
                        r = 92 + rib + (noise >> 1);
                        g = 104 + rib + (noise >> 1);
                        b = 118 + rib + (noise >> 1);
                    }
                } else if (t == 6) { /* Carved Stone Pillar */
                    int groove = ((x >= 12 && x <= 16) || (x >= 47 && x <= 51));
                    r = groove ? 96 : 152 + noise;
                    g = groove ? 92 : 146 + noise;
                    b = groove ? 84 : 134 + noise;
                } else { /* 7: Tactical Concrete Wall */
                    int band = (y >= 26 && y <= 32);
                    r = band ? 52 : 132 + noise;
                    g = band ? 86 : 138 + noise;
                    b = band ? 124 : 144 + noise;
                }

                if (r < 0) r = 0; if (r > 255) r = 255;
                if (g < 0) g = 0; if (g > 255) g = 255;
                if (b < 0) b = 0; if (b > 255) b = 255;
                tp[y * TEX_SZ + x] = FB_PX(r, g, b);
            }
        }
    }
}

static void fb_pixel(int x, int y, uint32_t px) {
    if ((uint32_t)x < FB_W && (uint32_t)y < FB_H) {
        g_fb[y * FB_W + x] = px;
    }
}

static void fb_rect(int x, int y, int w, int h, uint32_t px) {
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w; if (x1 > FB_W) x1 = FB_W;
    int y1 = y + h; if (y1 > FB_H) y1 = FB_H;
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *row = g_fb + yy * FB_W;
        for (int xx = x0; xx < x1; xx++) row[xx] = px;
    }
}

static void push_killfeed(const char *txt, uint32_t col, uint32_t now) {
    for (int i = MAX_KILLF - 1; i > 0; i--) g_kf[i] = g_kf[i - 1];
    g_api->k_strncpy(g_kf[0].text, txt, 39);
    g_kf[0].text[39] = '\0';
    g_kf[0].color = col;
    g_kf[0].until_ms = now + 5500U;
}

static int alive_bots_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_BOTS; i++) if (g_bots[i].alive) n++;
    return n;
}

static void reset_round(bool full_match) {
    static const char *bot_names[MAX_BOTS] = { "Phoenix", "Leet", "Arctic", "Guerilla", "Balkan" };
    static const int spawns[MAP_COUNT][MAX_BOTS][2] = {
        { {15,2}, {17,4}, {11,2}, {8,6}, {16,10} },
        { {16,2}, {18,4}, {10,2}, {9,8}, {15,11} },
        { {16,2}, {18,5}, {10,2}, {9,6}, {15,11} }
    };
    uint32_t now = g_api ? g_api->timer_get_ms() : 0;

    if (full_match) {
        g_ct_score = 0;
        g_t_score = 0;
        g_round = 1;
        g_money = 1600;
        g_kills = 0;
        g_deaths = 0;
        g_headshots = 0;
        g_armor = 0;
        g_helmet = false;
        g_has_kit = false;
        g_he_count = 0;
        g_flash_count = 0;
        for (int i = 0; i < W_COUNT; i++) g_owned[i] = false;
        g_owned[W_KNIFE] = true;
        g_owned[W_USP] = true;
        g_weapon = W_USP;
    }

    for (int i = 0; i < W_COUNT; i++) {
        g_ammo[i] = G_WEAPONS[i].mag_size;
        g_reserve[i] = G_WEAPONS[i].reserve_max;
    }

    g_px = 2 * FP_ONE + 128;
    g_py = 2 * FP_ONE + 128;
    g_ang = 20;
    g_pitch = 0;
    g_hp = 100;
    g_reloading = false;
    g_scoped = false;
    g_recoil_kick = 0;
    g_cross_spread = 0;
    g_defuse_pct = 0;
    g_nade.active = false;
    g_bomb_x = 16 * FP_ONE + 128;
    g_bomb_y = 2 * FP_ONE + 128;
    g_bomb_planted = (g_round >= 2);
    g_bomb_autoplant_ms = now + 15000U;
    g_bomb_explode_ms = now + 45000U;
    g_bomb_next_beep_ms = now + 1000U;
    g_round_end_ms = now + 120000U;

    for (int i = 0; i < MAX_BOTS; i++) {
        g_bots[i].x = spawns[g_map_idx][i][0] * FP_ONE + 128;
        g_bots[i].y = spawns[g_map_idx][i][1] * FP_ONE + 128;
        g_bots[i].vx = (i & 1) ? 17 : -17;
        g_bots[i].vy = (i & 2) ? 13 : -13;
        g_bots[i].max_hp = 100 + (g_round - 1) * 5;
        if (g_bots[i].max_hp > 125) g_bots[i].max_hp = 125;
        g_bots[i].hp = g_bots[i].max_hp;
        g_bots[i].alive = true;
        g_bots[i].state = 0;
        g_bots[i].next_shot_ms = now + 1200U + (uint32_t)i * 280U;
        g_bots[i].hurt_until_ms = 0;
        g_bots[i].flash_until_ms = 0;
        g_bots[i].blind_until_ms = 0;
        g_bots[i].name = bot_names[i];
        g_bots[i].kills_on_us = 0;
    }

    g_phase = 1;
    g_api->k_strcpy(g_round_msg, g_bomb_planted ? "C4 armada no Bombsite A!" : "Elimine os Terroristas!");
    g_round_msg_until_ms = now + 3500U;
    g_api->k_strcpy(g_status_msg, "WASD Mover | Mouse Mirar | [B] Loja | [G] HE | [L] Lock");
    sfx_tone(660, 45);
}

static void finish_round(bool ct_win, const char *msg, uint32_t now) {
    if (ct_win) {
        g_ct_score++;
        g_money += 3250;
        g_phase = 2;
        sfx_tone(880, 90);
    } else {
        g_t_score++;
        g_deaths++;
        g_money += 1900;
        g_phase = 3;
        sfx_tone(180, 140);
    }
    if (g_money > 16000) g_money = 16000;
    g_round++;
    g_scoped = false;
    g_api->k_strncpy(g_round_msg, msg, 51);
    g_round_msg[51] = '\0';
    g_round_msg_until_ms = now + 6000U;
    cs_set_lock(false, 0, 0);
}

static void move_player(int32_t dx, int32_t dy) {
    const int32_t r = 60;
    int32_t nx = g_px + dx;
    if (!is_solid_xy(nx + r, g_py + r) && !is_solid_xy(nx - r, g_py + r) &&
        !is_solid_xy(nx + r, g_py - r) && !is_solid_xy(nx - r, g_py - r)) {
        g_px = nx;
    }
    int32_t ny = g_py + dy;
    if (!is_solid_xy(g_px + r, ny + r) && !is_solid_xy(g_px - r, ny + r) &&
        !is_solid_xy(g_px + r, ny - r) && !is_solid_xy(g_px - r, ny - r)) {
        g_py = ny;
    }
    g_bob = (g_bob + 1) & 15;
}

static void do_reload(uint32_t now) {
    const weapon_def_t *w = &G_WEAPONS[g_weapon];
    if (g_weapon == W_KNIFE || g_reloading) return;
    if (g_ammo[g_weapon] >= w->mag_size || g_reserve[g_weapon] <= 0) return;
    g_reloading = true;
    g_scoped = false;
    g_reload_done_ms = now + (uint32_t)w->reload_ms;
    g_api->k_strcpy(g_status_msg, "Recarregando...");
    sfx_tone(320, 35);
}

static void fire_weapon(uint32_t now) {
    if (g_phase != 1 || g_reloading) return;
    const weapon_def_t *w = &G_WEAPONS[g_weapon];
    if (now < g_next_fire_ms) return;

    if (g_weapon != W_KNIFE && g_ammo[g_weapon] <= 0) {
        if (g_reserve[g_weapon] > 0) do_reload(now);
        else { sfx_tone(200, 20); g_next_fire_ms = now + 220U; }
        return;
    }

    g_next_fire_ms = now + (uint32_t)w->fire_ms;
    if (g_weapon != W_KNIFE) {
        g_ammo[g_weapon]--;
        g_muzzle_until_ms = now + 65U;
    }
    g_recoil_kick = w->recoil;
    g_cross_spread = (g_cross_spread + w->recoil) > 16 ? 16 : (g_cross_spread + w->recoil);

    if (g_weapon == W_KNIFE)      sfx_tone(540, 28);
    else if (g_weapon == W_AWP)   sfx_noise(150);
    else if (g_weapon == W_DEAGLE) sfx_noise(105);
    else if (g_weapon == W_USP || g_weapon == W_M4A1) sfx_tone(380, 32);
    else if (g_weapon == W_AK47)  sfx_noise(85);
    else                          sfx_noise(55);

    int best_bot = -1;
    int32_t best_dist = w->range;
    bool best_hs = false;
    int spread = g_scoped ? 0 : w->spread_deg;

    for (int i = 0; i < MAX_BOTS; i++) {
        if (!g_bots[i].alive) continue;
        int32_t dx = g_bots[i].x - g_px;
        int32_t dy = g_bots[i].y - g_py;
        int32_t dist = (int32_t)isqrt32((uint32_t)(dx * dx + dy * dy));
        if (dist > best_dist || dist < 16) continue;

        int32_t dir_x = fp_cos(g_ang);
        int32_t dir_y = fp_sin(g_ang);
        int32_t cam_x = -dir_y;
        int32_t cam_y = dir_x;
        int32_t fwd  = (dx * dir_x + dy * dir_y) >> 8;
        int32_t side = (dx * cam_x + dy * cam_y) >> 8;
        if (fwd <= 16) continue;

        int32_t cone = (64 + spread * 14) + (fwd / 12);
        if (iabs32(side) > cone) continue;
        if (!line_of_sight(g_px, g_py, g_bots[i].x, g_bots[i].y)) continue;

        best_dist = dist;
        best_bot = i;
        /* Center aim + upper-torso pitch = headshot! */
        best_hs = (iabs32(side) < (24 + fwd / 26)) && (g_pitch >= -6 && g_pitch <= 18);
    }

    if (best_bot >= 0) {
        bot_t *bt = &g_bots[best_bot];
        int dmg = w->dmg;
        if (best_hs) dmg = (dmg * w->hs_mult) / 10;
        bt->hp -= dmg;
        bt->hurt_until_ms = now + 220U;
        g_hitmark_until_ms = now + 180U;
        g_hitmark_hs = best_hs;
        sfx_tone(best_hs ? 1380 : 720, 32);

        if (bt->hp <= 0) {
            bt->hp = 0;
            bt->alive = false;
            g_kills++;
            if (best_hs) g_headshots++;
            g_money += (g_weapon == W_KNIFE) ? 1500 : (best_hs ? 450 : 300);
            if (g_money > 16000) g_money = 16000;

            char kf[40];
            g_api->k_strcpy(kf, "CT [");
            g_api->k_strcat(kf, w->short_name);
            if (best_hs) g_api->k_strcat(kf, " HS");
            g_api->k_strcat(kf, "] ");
            g_api->k_strcat(kf, bt->name);
            push_killfeed(kf, best_hs ? C_YELLOW : C_CT, now);

            if (alive_bots_count() == 0 && !g_bomb_planted) {
                finish_round(true, "Terroristas eliminados! CT Win!", now);
            }
        }
    }
}

static void throw_grenade(bool is_flash, uint32_t now) {
    if (g_phase != 1 || g_nade.active) return;
    if (is_flash && g_flash_count <= 0) return;
    if (!is_flash && g_he_count <= 0) return;
    if (is_flash) g_flash_count--; else g_he_count--;

    g_nade.active = true;
    g_nade.is_flash = is_flash;
    g_nade.x = g_px + (fp_cos(g_ang) * 70) / 256;
    g_nade.y = g_py + (fp_sin(g_ang) * 70) / 256;
    g_nade.vx = (fp_cos(g_ang) * 52) / 256;
    g_nade.vy = (fp_sin(g_ang) * 52) / 256;
    g_nade.detonate_ms = now + (is_flash ? 950U : 1200U);
    sfx_tone(480, 35);
    push_killfeed(is_flash ? "Fire in the hole! (Flash)" : "Fire in the hole! (HE)", C_YELLOW, now);
}

/* Software 3D GoldSrc Renderer into 312x168 RGBA32 framebuffer */
static void render_3d_fb(uint32_t now) {
    if (!g_fb || !g_tex) return;
    int horizon = (FB_H / 2) + g_pitch + ((g_bob & 4) ? 1 : 0);
    if (horizon < 24) horizon = 24;
    if (horizon > FB_H - 24) horizon = FB_H - 24;

    /* 1. Sky gradient (per-map atmosphere) */
    int sr0 = 64, sg0 = 118, sb0 = 186, sr1 = 198, sg1 = 212, sb1 = 218;
    if (g_map_idx == 1) { sr0 = 96; sg0 = 78; sb0 = 128; sr1 = 224; sg1 = 166; sb1 = 122; } /* Inferno sunset */
    else if (g_map_idx == 2) { sr0 = 48; sg0 = 56; sb0 = 68; sr1 = 118; sg1 = 128; sb1 = 142; } /* Assault overcast */

    for (int y = 0; y < horizon; y++) {
        int r = sr0 + ((sr1 - sr0) * y) / horizon;
        int g = sg0 + ((sg1 - sg0) * y) / horizon;
        int b = sb0 + ((sb1 - sb0) * y) / horizon;
        uint32_t px = FB_PX(r, g, b);
        uint32_t *row = g_fb + y * FB_W;
        for (int x = 0; x < FB_W; x++) row[x] = px;
    }

    /* 2. Fast textured floor-casting using precomputed g_row_dist[] LUT */
    int32_t dir_x = fp_cos(g_ang);
    int32_t dir_y = fp_sin(g_ang);
    int fov_scale = g_scoped ? 68 : 170; /* 256 scale plane vector */
    int32_t pln_x = (-dir_y * fov_scale) / 256;
    int32_t pln_y = ( dir_x * fov_scale) / 256;
    int32_t rdir_x0 = dir_x - pln_x, rdir_y0 = dir_y - pln_y;
    int32_t rdir_x1 = dir_x + pln_x, rdir_y1 = dir_y + pln_y;
    const uint32_t *floor_tex = g_tex; /* t=0 */

    for (int y = horizon; y < FB_H; y++) {
        int p = y - horizon;
        int32_t row_d = g_row_dist[p > 0 ? p : 1];
        if (g_scoped) row_d = (row_d * 210) / 100;
        int32_t step_x = ((rdir_x1 - rdir_x0) * row_d) / FB_W;
        int32_t step_y = ((rdir_y1 - rdir_y0) * row_d) / FB_W;
        int32_t fx = (g_px << 8) + rdir_x0 * row_d;
        int32_t fy = (g_py << 8) + rdir_y0 * row_d;
        int shade = 256 - (row_d >> 4);
        if (shade < 84) shade = 84;
        if (shade > 256) shade = 256;

        uint32_t *dst = g_fb + y * FB_W;
        for (int x = 0; x < FB_W; x++) {
            int tx = (fx >> 14) & 63;
            int ty = (fy >> 14) & 63;
            int mx = (fx >> 16);
            int my = (fy >> 16);
            uint8_t tile = map_at(mx, my);
            uint32_t c = floor_tex[(ty << 6) | tx];
            if (tile == 8U) {
                /* Bombsite A red/cream tactical zone */
                c = (((tx ^ ty) & 16) != 0) ? FB_PX(188, 64, 52) : FB_PX(216, 184, 132);
            } else if (tile == 9U || g_map_idx == 2) {
                c = FB_PX(((c & 0xFFU) * 3) >> 2, (((c >> 8) & 0xFFU) * 3) >> 2, (((c >> 16) & 0xFFU) * 14) >> 4);
            }
            dst[x] = (shade < 248) ? scale_fb_px(c, shade, 256) : c;
            fx += step_x;
            fy += step_y;
        }
    }

    /* 3. Textured DDA Raycaster across all 312 columns */
    for (int x = 0; x < FB_W; x++) {
        int32_t cam_x = ((2 * x - FB_W) * 256) / FB_W; /* -256..+256 */
        int32_t rdx = dir_x + ((pln_x * cam_x) >> 8);
        int32_t rdy = dir_y + ((pln_y * cam_x) >> 8);
        if (rdx == 0 && rdy == 0) rdx = 1;

        int map_x = g_px >> 8;
        int map_y = g_py >> 8;
        int32_t adx = iabs32(rdx); if (adx == 0) adx = 1;
        int32_t ady = iabs32(rdy); if (ady == 0) ady = 1;
        int32_t dd_x = (256 * 256) / adx;
        int32_t dd_y = (256 * 256) / ady;

        int step_x, step_y;
        int32_t sd_x, sd_y;
        if (rdx < 0) { step_x = -1; sd_x = ((g_px - (map_x << 8)) * dd_x) >> 8; }
        else         { step_x =  1; sd_x = ((((map_x + 1) << 8) - g_px) * dd_x) >> 8; }
        if (rdy < 0) { step_y = -1; sd_y = ((g_py - (map_y << 8)) * dd_y) >> 8; }
        else         { step_y =  1; sd_y = ((((map_y + 1) << 8) - g_py) * dd_y) >> 8; }

        int side = 0;
        uint8_t hit_t = 1;
        for (int it = 0; it < 48; it++) {
            if (sd_x < sd_y) { sd_x += dd_x; map_x += step_x; side = 0; }
            else             { sd_y += dd_y; map_y += step_y; side = 1; }
            if (map_x < 0 || map_y < 0 || map_x >= MAP_W || map_y >= MAP_H) { hit_t = 1; break; }
            uint8_t t = G_MAPS[g_map_idx][map_y][map_x];
            if (is_solid_tile(t)) { hit_t = t; break; }
        }

        int32_t perp = (side == 0) ? (sd_x - dd_x) : (sd_y - dd_y);
        if (perp < 24) perp = 24;
        if (g_scoped) perp = (perp * 130) / 256;
        g_zbuf[x] = perp;

        int wall_h = (int)((230U * 256U) / (uint32_t)perp);
        int draw0 = horizon - wall_h / 2;
        int draw1 = draw0 + wall_h;
        int y0 = draw0 < 0 ? 0 : draw0;
        int y1 = draw1 >= FB_H ? (FB_H - 1) : draw1;

        /* Texture X coordinate */
        int32_t hit_u = (side == 0) ? (g_py + ((perp * rdy) >> 8)) : (g_px + ((perp * rdx) >> 8));
        if (g_scoped) hit_u = (side == 0) ? (g_py + (((perp * 256 / 130) * rdy) >> 8))
                                          : (g_px + (((perp * 256 / 130) * rdx) >> 8));
        int tex_x = (hit_u >> 2) & 63;

        int tid = (hit_t < TEX_COUNT) ? (int)hit_t : 1;
        const uint32_t *tcol = g_tex + tid * TEX_SZ * TEX_SZ;
        int shade = 256 - (perp >> 4);
        if (side) shade = (shade * 3) >> 2;
        if (shade < 56) shade = 56;

        int32_t ty_step = (wall_h > 0) ? ((TEX_SZ << 16) / wall_h) : 0;
        int32_t ty_pos = (y0 - draw0) * ty_step;
        for (int y = y0; y <= y1; y++) {
            int tex_y = (ty_pos >> 16) & 63;
            uint32_t px = tcol[(tex_y << 6) | tex_x];
            if (shade < 248) px = scale_fb_px(px, shade, 256);
            g_fb[y * FB_W + x] = px;
            ty_pos += ty_step;
        }
    }

    /* 4. Depth-sorted 3D entities: Terrorists, Planted C4, Active Grenade */
    int order[MAX_BOTS];
    int32_t dists[MAX_BOTS];
    int count = 0;
    for (int i = 0; i < MAX_BOTS; i++) {
        if (!g_bots[i].alive) continue;
        int32_t dx = g_bots[i].x - g_px;
        int32_t dy = g_bots[i].y - g_py;
        order[count] = i;
        dists[count] = dx * dx + dy * dy;
        count++;
    }
    for (int i = 0; i < count; i++) {
        for (int j = i + 1; j < count; j++) {
            if (dists[j] > dists[i]) {
                int32_t td = dists[i]; dists[i] = dists[j]; dists[j] = td;
                int to = order[i]; order[i] = order[j]; order[j] = to;
            }
        }
    }

    int32_t inv_det_div = (pln_x * dir_y - dir_x * pln_y);
    if (iabs32(inv_det_div) < 16) inv_det_div = 16;

    for (int oi = 0; oi < count; oi++) {
        bot_t *bt = &g_bots[order[oi]];
        int32_t sx = bt->x - g_px;
        int32_t sy = bt->y - g_py;
        int32_t tz = (dir_x * sx + dir_y * sy) >> 8;
        int32_t tx = (-dir_y * sx + dir_x * sy) >> 8;
        if (tz < 32) continue;

        int32_t z_adj = g_scoped ? ((tz * 130) / 256) : tz;
        if (z_adj < 24) z_adj = 24;
        int scr_x = (FB_W / 2) + (int)((tx * (int32_t)(FB_W / 2)) / (g_scoped ? ((tz * fov_scale) >> 8) : ((tz * 170) >> 8)));
        int sp_h = (int)((188U * 256U) / (uint32_t)z_adj);
        int sp_w = sp_h / 2;
        if (sp_w < 4) sp_w = 4;
        if (sp_h < 8) sp_h = 8;
        int top = horizon - sp_h / 2;
        int left = scr_x - sp_w / 2;
        bool hurt = (now < bt->hurt_until_ms);
        bool flash = (now < bt->flash_until_ms);
        bool blind = (now < bt->blind_until_ms);
        int stride = ((now >> 7) & 1) ? 1 : -1;

        uint32_t c_skin  = hurt ? FB_PX(255, 110, 110) : FB_PX(216, 168, 126);
        uint32_t c_head  = hurt ? FB_PX(255, 80, 80)   : FB_PX(188, 42, 42); /* T red bandana */
        uint32_t c_vest  = hurt ? FB_PX(255, 150, 90)  : (bt->state ? FB_PX(184, 118, 42) : FB_PX(96, 108, 72));
        uint32_t c_pants = FB_PX(54, 62, 74);
        uint32_t c_gun   = FB_PX(32, 34, 38);

        for (int cx = 0; cx < sp_w; cx++) {
            int xx = left + cx;
            if ((uint32_t)xx >= FB_W) continue;
            if (z_adj >= g_zbuf[xx]) continue;

            int u = (cx * 16) / sp_w; /* 0..15 normalized sprite X */
            for (int cy = 0; cy < sp_h; cy++) {
                int yy = top + cy;
                if ((uint32_t)yy >= FB_H) continue;
                int v = (cy * 32) / sp_h; /* 0..31 normalized sprite Y */
                uint32_t px = 0;

                if (v >= 2 && v <= 7 && u >= 5 && u <= 10) {
                    px = (v <= 4) ? c_head : c_skin; /* Head + bandana */
                    if (v == 5 && (u == 6 || u == 9)) px = FB_PX(20, 20, 20); /* Eyes */
                } else if (v >= 8 && v <= 18 && u >= 3 && u <= 12) {
                    px = c_vest;
                    if (v >= 12 && v <= 14 && u >= 9 && u <= 15) px = c_gun; /* Rifle held out */
                    if (flash && v == 13 && u >= 14) px = FB_PX(255, 224, 96);
                } else if (v >= 19 && v <= 30) {
                    int leg_l = (u >= 4 && u <= 6) && (v < 29 + stride);
                    int leg_r = (u >= 9 && u <= 11) && (v < 29 - stride);
                    if (leg_l || leg_r) px = (v >= 28) ? FB_PX(28, 24, 20) : c_pants;
                }
                if (px != 0) fb_pixel(xx, yy, px);
            }
            /* Blinded icon / HP mini-bar above bot */
            if (cx >= 2 && cx < sp_w - 2 && top >= 4) {
                int bar_w = sp_w - 4;
                int fill = (bar_w * bt->hp) / bt->max_hp;
                fb_pixel(xx, top - 3, (cx - 2 < fill) ? FB_PX(239, 68, 68) : FB_PX(40, 44, 52));
                if (blind && cx == sp_w / 2 && top >= 7) fb_pixel(xx, top - 6, FB_PX(255, 255, 255));
            }
        }
    }

    /* Planted C4 / Thrown Grenade projection */
    if (g_bomb_planted) {
        int32_t bx = g_bomb_x - g_px, by = g_bomb_y - g_py;
        int32_t tz = (dir_x * bx + dir_y * by) >> 8;
        int32_t tx = (-dir_y * bx + dir_x * by) >> 8;
        if (tz > 32) {
            int scr_x = (FB_W / 2) + (int)((tx * (int32_t)(FB_W / 2)) / ((tz * fov_scale) >> 8));
            int bh = (int)((48U * 256U) / (uint32_t)tz);
            if (bh < 3) bh = 3; if (bh > 24) bh = 24;
            int by0 = horizon + bh;
            bool blink = ((now >> 8) & 1) != 0;
            for (int dx = -bh; dx <= bh; dx++) {
                int xx = scr_x + dx;
                if ((uint32_t)xx < FB_W && tz < g_zbuf[xx]) {
                    fb_rect(xx, by0, 1, bh / 2 + 2, FB_PX(120, 110, 64));
                    if (dx == 0 && blink) fb_pixel(xx, by0, FB_PX(255, 32, 32));
                }
            }
        }
    }
    if (g_nade.active) {
        int32_t nx = g_nade.x - g_px, ny = g_nade.y - g_py;
        int32_t tz = (dir_x * nx + dir_y * ny) >> 8;
        int32_t tx = (-dir_y * nx + dir_x * ny) >> 8;
        if (tz > 32) {
            int scr_x = (FB_W / 2) + (int)((tx * (int32_t)(FB_W / 2)) / ((tz * fov_scale) >> 8));
            if ((uint32_t)scr_x < FB_W && tz < g_zbuf[scr_x]) {
                fb_rect(scr_x - 2, horizon + 6, 4, 5, g_nade.is_flash ? FB_PX(220, 224, 240) : FB_PX(68, 108, 62));
            }
        }
    }

    /* 5. First-Person Viewmodel OR AWP 2.5x Tactical Scope */
    int cxm = FB_W / 2, cym = FB_H / 2;
    if (g_scoped && g_weapon == W_AWP) {
        for (int y = 0; y < FB_H; y++) {
            uint32_t *row = g_fb + y * FB_W;
            int dy = y - cym;
            for (int x = 0; x < FB_W; x++) {
                int dx = x - cxm;
                if (dx * dx + dy * dy > 5600) row[x] = FB_PX(8, 10, 14);
                else if (x == cxm || y == cym) row[x] = FB_PX(12, 12, 16);
            }
        }
    } else {
        int bob_x = (g_bob & 8) ? 2 : -2;
        int bob_y = (g_bob & 4) ? 2 : 0;
        int wx = FB_W - 96 + bob_x;
        int wy = FB_H - 54 + bob_y + g_recoil_kick + (g_reloading ? 22 : 0);

        if (now < g_muzzle_until_ms) {
            fb_rect(wx + 6, wy - 10, 14, 14, FB_PX(255, 212, 64));
            fb_rect(wx + 10, wy - 6, 6, 6, FB_PX(255, 255, 230));
        }

        if (g_weapon == W_KNIFE) {
            for (int k = 0; k < 28; k++) {
                fb_rect(wx + 24 - k, wy + k / 2, 7, 4, k < 18 ? FB_PX(190, 202, 218) : FB_PX(48, 52, 60));
            }
        } else if (g_weapon == W_USP || g_weapon == W_DEAGLE) {
            uint32_t slide = (g_weapon == W_DEAGLE) ? FB_PX(196, 204, 214) : FB_PX(46, 52, 60);
            fb_rect(wx + 10, wy + 8, 34, 10, slide);
            if (g_weapon == W_USP) fb_rect(wx - 4, wy + 10, 16, 6, FB_PX(30, 34, 40)); /* Silencer */
            fb_rect(wx + 32, wy + 18, 12, 28, FB_PX(32, 36, 42));
            fb_rect(wx + 28, wy + 34, 20, 22, FB_PX(196, 152, 118)); /* Glove/hand */
        } else {
            /* Long rifle / SMG / AWP */
            uint32_t body = FB_PX(38, 42, 48);
            uint32_t stock = (g_weapon == W_AK47) ? FB_PX(148, 86, 42) :
                             (g_weapon == W_AWP)  ? FB_PX(68, 104, 62) : FB_PX(48, 54, 62);
            fb_rect(wx - 12, wy + 14, 72, 10, body);
            fb_rect(wx + 18, wy + 18, 32, 12, stock);
            if (g_weapon == W_M4A1) fb_rect(wx - 28, wy + 16, 18, 5, FB_PX(28, 32, 38));
            if (g_weapon == W_AWP)  fb_rect(wx + 16, wy + 6, 24, 6, FB_PX(28, 32, 38)); /* Scope */
            if (g_weapon == W_AK47 || g_weapon == W_MP5) fb_rect(wx + 12, wy + 26, 9, 18, FB_PX(56, 52, 44));
            fb_rect(wx + 38, wy + 26, 18, 28, FB_PX(34, 44, 58)); /* Sleeve */
        }

        /* Classic CS 1.6 green dynamic crosshair */
        int gap = 3 + (g_cross_spread >> 1);
        uint32_t cc = FB_PX(54, 255, 84);
        fb_rect(cxm - gap - 5, cym, 5, 1, cc);
        fb_rect(cxm + gap + 1, cym, 5, 1, cc);
        fb_rect(cxm, cym - gap - 5, 1, 5, cc);
        fb_rect(cxm, cym + gap + 1, 1, 5, cc);
    }

    if (now < g_hitmark_until_ms) {
        uint32_t hc = g_hitmark_hs ? FB_PX(255, 224, 32) : FB_PX(255, 64, 64);
        for (int k = 3; k <= 7; k++) {
            fb_pixel(cxm - k, cym - k, hc); fb_pixel(cxm + k, cym - k, hc);
            fb_pixel(cxm - k, cym + k, hc); fb_pixel(cxm + k, cym + k, hc);
        }
    }

    /* Screen overlays: hurt red edges / flashbang whiteout */
    if (now < g_hurt_until_ms) {
        for (int x = 0; x < FB_W; x++) {
            fb_pixel(x, 0, FB_PX(230, 32, 32)); fb_pixel(x, 1, FB_PX(230, 32, 32));
            fb_pixel(x, FB_H - 1, FB_PX(230, 32, 32)); fb_pixel(x, FB_H - 2, FB_PX(230, 32, 32));
        }
    }
    if (now < g_flash_screen_until_ms) {
        int rem = (int)(g_flash_screen_until_ms - now);
        int white_pct = rem > 800 ? 80 : (rem / 10);
        for (int i = 0; i < FB_W * FB_H; i++) {
            uint32_t c = g_fb[i];
            int r = (int)(c & 0xFFU); r += ((255 - r) * white_pct) / 100;
            int g = (int)((c >> 8) & 0xFFU); g += ((255 - g) * white_pct) / 100;
            int b = (int)((c >> 16) & 0xFFU); b += ((255 - b) * white_pct) / 100;
            g_fb[i] = FB_PX(r, g, b);
        }
    }

    /* 6. CS 1.6 Circular-styled Radar Minimap (top-left of 3D viewport) */
    int rx0 = 6, ry0 = 6, rw = MAP_W * 2, rh = MAP_H * 2;
    fb_rect(rx0 - 1, ry0 - 1, rw + 2, rh + 2, FB_PX(16, 48, 28));
    for (int my = 0; my < MAP_H; my++) {
        for (int mx = 0; mx < MAP_W; mx++) {
            uint8_t t = G_MAPS[g_map_idx][my][mx];
            uint32_t rc = is_solid_tile(t) ? FB_PX(48, 128, 72) :
                          (t == 8U ? FB_PX(132, 74, 48) : FB_PX(14, 38, 24));
            fb_rect(rx0 + mx * 2, ry0 + my * 2, 2, 2, rc);
        }
    }
    fb_rect(rx0 + (g_px >> 8) * 2, ry0 + (g_py >> 8) * 2, 2, 2, FB_PX(72, 224, 255));
    if (g_bomb_planted && ((now >> 8) & 1)) {
        fb_rect(rx0 + (g_bomb_x >> 8) * 2, ry0 + (g_bomb_y >> 8) * 2, 3, 3, FB_PX(255, 64, 64));
    }
    for (int i = 0; i < MAX_BOTS; i++) {
        if (!g_bots[i].alive) continue;
        if (g_bots[i].state) fb_rect(rx0 + (g_bots[i].x >> 8) * 2, ry0 + (g_bots[i].y >> 8) * 2, 2, 2, FB_PX(255, 160, 40));
    }
}

static void render_scene(int cx, int cy, int cw, int ch, uint32_t now) {
    int vx = cx + (cw - VIEW_W) / 2;
    int vy = cy + 30;
    if (!g_fb) init_engine_buffers();
    render_3d_fb(now);

    if (g_api->gfx_blit_rgba32_2x && g_fb) {
        g_api->gfx_blit_rgba32_2x(vx, vy, (const uint8_t *)g_fb, FB_W, FB_H);
    } else {
        g_api->gfx_fill_rect(vx, vy, VIEW_W, VIEW_H, RGB(20, 28, 38));
    }
    g_api->gfx_rect(vx, vy, VIEW_W, VIEW_H, g_bomb_planted ? C_RED : C_BORDER);

    /* Killfeed overlay (top-right inside viewport) */
    for (int i = 0; i < MAX_KILLF; i++) {
        if (g_kf[i].text[0] && now < g_kf[i].until_ms) {
            g_api->gfx_fill_rect_alpha(vx + VIEW_W - 216, vy + 6 + i * 18, 210, 16, RGB(10, 14, 20), 180);
            g_api->gfx_draw_text(vx + VIEW_W - 210, vy + 8 + i * 18, g_kf[i].text, g_kf[i].color);
        }
    }

    if (now < g_hitmark_until_ms && g_hitmark_hs) {
        g_api->gfx_draw_text_bold(vx + VIEW_W / 2 - 40, vy + 28, "HEADSHOT!", C_YELLOW);
    }
    if (g_defuse_pct > 0 && g_bomb_planted) {
        g_api->gfx_fill_rect(vx + VIEW_W / 2 - 90, vy + VIEW_H - 44, 180, 16, C_HUD_BG);
        g_api->gfx_fill_rect(vx + VIEW_W / 2 - 88, vy + VIEW_H - 42, (176 * g_defuse_pct) / 100, 12, C_CT);
        g_api->gfx_draw_text_bold(vx + VIEW_W / 2 - 52, vy + VIEW_H - 41, "DESARMANDO C4", C_WHITE);
    }
    if (g_round_msg[0] && (now < g_round_msg_until_ms || g_phase == 2 || g_phase == 3)) {
        g_api->gfx_fill_rect_alpha(vx + VIEW_W / 2 - 165, vy + 46, 330, 26, RGB(10, 14, 20), 205);
        g_api->gfx_rect(vx + VIEW_W / 2 - 165, vy + 46, 330, 26, g_phase == 2 ? C_CT : (g_phase == 3 ? C_RED : C_YELLOW));
        g_api->gfx_draw_text_bold(vx + VIEW_W / 2 - 150, vy + 52, g_round_msg, C_WHITE);
    }

    /* TAB Scoreboard overlay */
    if (g_show_scoreboard && g_phase == 1) {
        int sx = vx + 92, sy = vy + 36, sw = 440, sh = 246;
        g_api->gfx_fill_rect_alpha(sx, sy, sw, sh, RGB(15, 23, 42), 230);
        g_api->gfx_rect(sx, sy, sw, sh, C_YELLOW);
        g_api->gfx_draw_text_bold(sx + 16, sy + 10, "PLACAR CS 1.6  -  MAPA:", C_YELLOW);
        g_api->gfx_draw_text_bold(sx + 216, sy + 10, G_MAP_NAMES[g_map_idx], C_WHITE);

        char line[72], nb[16];
        g_api->k_strcpy(line, "Counter-Terrorist: Voce  |  Kills: ");
        g_api->k_itoa(g_kills, nb); g_api->k_strcat(line, nb);
        g_api->k_strcat(line, "  HS: "); g_api->k_itoa(g_headshots, nb); g_api->k_strcat(line, nb);
        g_api->k_strcat(line, "  Mortes: "); g_api->k_itoa(g_deaths, nb); g_api->k_strcat(line, nb);
        g_api->gfx_fill_rect(sx + 12, sy + 36, sw - 24, 24, RGB(24, 52, 82));
        g_api->gfx_draw_text_bold(sx + 20, sy + 41, line, C_CT);

        for (int i = 0; i < MAX_BOTS; i++) {
            int ry = sy + 72 + i * 28;
            g_api->gfx_fill_rect(sx + 12, ry, sw - 24, 22, RGB(34, 26, 22));
            g_api->k_strcpy(line, "[T] ");
            g_api->k_strcat(line, g_bots[i].name);
            g_api->k_strcat(line, g_bots[i].alive ? "  (VIVO HP " : "  (MORTO ");
            g_api->k_itoa(g_bots[i].hp, nb); g_api->k_strcat(line, nb);
            g_api->k_strcat(line, ")");
            g_api->gfx_draw_text(sx + 20, ry + 4, line, g_bots[i].alive ? C_T : C_MUTED);
        }
        g_api->gfx_draw_text(sx + 140, sy + sh - 22, "Segure [TAB] para ver placar", C_MUTED);
    }
    (void)ch;
}

static void draw_buy_menu(int cx, int cy, int cw, int ch) {
    int bx = cx + cw / 2 - 220, by = cy + 44, bw = 440, bh = 310;
    g_api->gfx_fill_rect(bx, by, bw, bh, RGB(15, 23, 42));
    g_api->gfx_rect(bx, by, bw, bh, C_YELLOW);
    g_api->gfx_draw_text_bold(bx + 16, by + 12, "LOJA DE ARMAS CS 1.6  [1..9 / B Fechar]", C_YELLOW);

    static const char *labels[9] = {
        "[1] Desert Eagle   $650",
        "[2] MP5-Navy      $1500",
        "[3] P90           $2350",
        "[4] AK-47         $2500",
        "[5] M4A1-S        $3100",
        "[6] AWP Sniper    $4750",
        "[7] Kevlar+Capac  $1000",
        "[8] Granada HE     $300  |  [9] Flash $200",
        "[0] Defuse Kit C4  $400"
    };
    for (int i = 0; i < 9; i++) {
        int ry = by + 38 + i * 26;
        g_api->gfx_fill_rect(bx + 14, ry, bw - 28, 22, C_CARD);
        g_api->gfx_rect(bx + 14, ry, bw - 28, 22, C_BORDER);
        g_api->gfx_draw_text(bx + 22, ry + 4, labels[i], C_WHITE);
    }
    g_api->gfx_fill_rect(bx + 150, by + 276, 140, 24, RGB(37, 99, 235));
    g_api->gfx_draw_text_bold(bx + 176, by + 281, "FECHAR (B)", C_WHITE);
    (void)ch;
}

static void buy_item(int idx) {
    uint32_t now = g_api->timer_get_ms();
    static const int wmap[6] = { W_DEAGLE, W_MP5, W_P90, W_AK47, W_M4A1, W_AWP };
    if (idx >= 0 && idx < 6) {
        int w = wmap[idx];
        int price = G_WEAPONS[w].price;
        if (g_money >= price) {
            g_money -= price;
            g_owned[w] = true;
            g_weapon = w;
            g_ammo[w] = G_WEAPONS[w].mag_size;
            g_reserve[w] = G_WEAPONS[w].reserve_max;
            g_reloading = false;
            g_scoped = false;
            g_phase = 1;
            sfx_tone(780, 45);
            g_api->k_strcpy(g_status_msg, G_WEAPONS[w].name);
            g_api->k_strcat(g_status_msg, " comprado!");
        } else {
            sfx_tone(190, 40);
            g_api->k_strcpy(g_status_msg, "Dinheiro insuficiente!");
        }
        return;
    }
    if (idx == 6) {
        if (g_money >= 1000) {
            g_money -= 1000; g_armor = 100; g_helmet = true;
            sfx_tone(720, 45); g_api->k_strcpy(g_status_msg, "Kevlar + Capacete equipados!");
        } else { sfx_tone(190, 40); }
        return;
    }
    if (idx == 7) {
        if (g_money >= 300) {
            g_money -= 300; g_he_count++;
            sfx_tone(640, 40); g_api->k_strcpy(g_status_msg, "Granada HE comprada [G]!");
        } else { sfx_tone(190, 40); }
        return;
    }
    if (idx == 8) {
        if (g_money >= 200) {
            g_money -= 200; g_flash_count++;
            sfx_tone(720, 40); g_api->k_strcpy(g_status_msg, "Flashbang comprada [F]!");
        } else { sfx_tone(190, 40); }
        return;
    }
    if (idx == 9) {
        if (!g_has_kit && g_money >= 400) {
            g_money -= 400; g_has_kit = true;
            sfx_tone(820, 45); g_api->k_strcpy(g_status_msg, "Defuse Kit C4 comprado [E]!");
        } else { sfx_tone(190, 40); }
        return;
    }
    (void)now;
}

static void cs_draw(int cx, int cy, int cw, int ch) {
    uint32_t now = g_api->timer_get_ms();
    g_api->gfx_fill_rect(cx, cy, cw, ch, C_BG);

    /* Top score bar */
    g_api->gfx_fill_rect(cx, cy, cw, 28, C_BAR);
    char top[84], nb[16];
    g_api->k_strcpy(top, "CS 1.6  CT ");
    g_api->k_itoa(g_ct_score, nb); g_api->k_strcat(top, nb);
    g_api->k_strcat(top, " x ");
    g_api->k_itoa(g_t_score, nb); g_api->k_strcat(top, nb);
    g_api->k_strcat(top, " T | R");
    g_api->k_itoa(g_round, nb); g_api->k_strcat(top, nb);
    g_api->k_strcat(top, " | ");
    g_api->k_strcat(top, G_MAP_NAMES[g_map_idx]);
    g_api->k_strcat(top, " | Vivos:");
    g_api->k_itoa(alive_bots_count(), nb); g_api->k_strcat(top, nb);
    g_api->gfx_draw_text_bold(cx + 10, cy + 6, top, C_WHITE);

    if (g_bomb_planted) {
        int left_s = (g_bomb_explode_ms > now) ? (int)((g_bomb_explode_ms - now) / 1000U) : 0;
        char c4[20];
        g_api->k_strcpy(c4, "C4: ");
        g_api->k_itoa(left_s, nb); g_api->k_strcat(c4, nb); g_api->k_strcat(c4, "s");
        g_api->gfx_fill_rect(cx + cw - 178, cy + 4, 80, 20, RGB(153, 27, 27));
        g_api->gfx_draw_text_bold(cx + cw - 170, cy + 6, c4, C_YELLOW);
    }

    g_api->gfx_fill_rect(cx + cw - 90, cy + 4, 82, 20, RGB(234, 179, 8));
    g_api->gfx_draw_text_bold(cx + cw - 82, cy + 6, "Loja (B)", RGB(15, 23, 42));

    if (g_phase == 0) {
        int vx = cx + (cw - VIEW_W) / 2;
        int vy = cy + 30;
        g_api->gfx_fill_grad_v(vx, vy, VIEW_W, VIEW_H, RGB(22, 32, 48), RGB(68, 52, 28));
        g_api->gfx_rect(vx, vy, VIEW_W, VIEW_H, C_YELLOW);
        g_api->gfx_draw_text_scale(vx + 116, vy + 36, "COUNTER-STRIKE 1.6", C_YELLOW, 2);
        g_api->gfx_draw_text_bold(vx + 164, vy + 82, "Motor 3D Software 312x168  (GoldSrc .AEX)", C_WHITE);

        /* Map selector buttons */
        g_api->gfx_draw_text_bold(vx + 106, vy + 122, "Escolha o Mapa:", C_MUTED);
        for (int m = 0; m < MAP_COUNT; m++) {
            int mx = vx + 106 + m * 142;
            bool sel = (m == g_map_idx);
            g_api->gfx_fill_rect(mx, vy + 144, 130, 30, sel ? RGB(37, 99, 235) : C_CARD);
            g_api->gfx_rect(mx, vy + 144, 130, 30, sel ? C_YELLOW : C_BORDER);
            g_api->gfx_draw_text_bold(mx + 22, vy + 152, G_MAP_NAMES[m], C_WHITE);
        }

        g_api->gfx_draw_text(vx + 86, vy + 194, "Armas [1-8]: Knife, USP-S, Deagle, MP5, P90, AK-47, M4A1-S, AWP", C_MUTED);
        g_api->gfx_draw_text(vx + 96, vy + 216, "WASD Mover | Mouse/Setas Mirar | Espaco/Clique Atirar | Dir: AWP", C_MUTED);
        g_api->gfx_draw_text(vx + 106, vy + 238, "[B] Loja | [G] Granada HE | [F] Flashbang | [E] C4 | [TAB] Placar", C_MUTED);
        g_api->gfx_fill_rounded_rect(vx + 206, vy + 272, 212, 42, 6, C_GREEN);
        g_api->gfx_draw_text_bold(vx + 246, vy + 285, "JOGAR AGORA!", RGB(10, 24, 14));
    } else {
        render_scene(cx, cy, cw, ch, now);
        if (g_phase == 4) draw_buy_menu(cx, cy, cw, ch);
    }

    /* Bottom tactical HUD */
    int hy = cy + ch - 94;
    g_api->gfx_fill_rect(cx, hy, cw, 94, C_HUD_BG);
    g_api->gfx_fill_rect(cx, hy, cw, 1, C_BORDER);

    char hb[24], ab[24], mb[24], wb[32], gr[32];
    g_api->k_strcpy(hb, "HP "); g_api->k_itoa(g_hp, nb); g_api->k_strcat(hb, nb);
    g_api->k_strcpy(ab, g_helmet ? "AP+H " : "AP "); g_api->k_itoa(g_armor, nb); g_api->k_strcat(ab, nb);
    g_api->k_strcpy(mb, "$"); g_api->k_itoa(g_money, nb); g_api->k_strcat(mb, nb);
    g_api->gfx_draw_text_scale(cx + 16, hy + 10, hb, g_hp > 35 ? C_GREEN : C_RED, 2);
    g_api->gfx_draw_text_bold(cx + 16, hy + 46, ab, C_CT);
    g_api->gfx_draw_text_bold(cx + 104, hy + 46, mb, C_YELLOW);
    g_api->k_strcpy(gr, "HE:"); g_api->k_itoa(g_he_count, nb); g_api->k_strcat(gr, nb);
    g_api->k_strcat(gr, " FL:"); g_api->k_itoa(g_flash_count, nb); g_api->k_strcat(gr, nb);
    if (g_has_kit) g_api->k_strcat(gr, " KIT");
    g_api->gfx_draw_text_bold(cx + 178, hy + 46, gr, C_GREEN);

    g_api->k_strcpy(wb, G_WEAPONS[g_weapon].name);
    g_api->gfx_draw_text_bold(cx + 350, hy + 10, wb, C_YELLOW);
    if (g_weapon == W_KNIFE) {
        g_api->gfx_draw_text_scale(cx + 350, hy + 30, "-- / --", C_MUTED, 1);
    } else {
        char am[32];
        g_api->k_itoa(g_ammo[g_weapon], nb); g_api->k_strcpy(am, nb);
        g_api->k_strcat(am, " / ");
        g_api->k_itoa(g_reserve[g_weapon], nb); g_api->k_strcat(am, nb);
        g_api->gfx_draw_text_scale(cx + 350, hy + 28, am, C_WHITE, 2);
    }

    g_api->gfx_fill_rect(cx + cw - 118, hy + 12, 104, 24, RGB(37, 99, 235));
    g_api->gfx_draw_text_bold(cx + cw - 102, hy + 16, (g_phase == 2 || g_phase == 3) ? "Prox. Rd" : "Reiniciar", C_WHITE);
    g_api->gfx_fill_rect(cx + cw - 118, hy + 42, 104, 22, C_CARD);
    g_api->gfx_rect(cx + cw - 118, hy + 42, 104, 22, C_BORDER);
    g_api->gfx_draw_text(cx + cw - 108, hy + 45, "Mapa / Tab", C_WHITE);

    g_api->gfx_fill_rect(cx, cy + ch - 22, cw, 22, RGB(18, 24, 34));
    g_api->gfx_draw_text(cx + 10, cy + ch - 19, g_status_msg, C_MUTED);
    bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
    g_api->gfx_fill_rect(cx + cw - 110, cy + ch - 20, 102, 18, locked ? RGB(22, 163, 74) : RGB(51, 65, 85));
    g_api->gfx_draw_text_bold(cx + cw - 102, cy + ch - 18, locked ? "Lock:ON [L]" : "Travar [L]", C_WHITE);
}

static bool cs_mouse(int cx, int cy, int cw, int ch, const mouse_state_t *ms) {
    uint32_t now = g_api->timer_get_ms();
    int hy = cy + ch - 94;
    int vx = cx + (cw - VIEW_W) / 2;
    int vy = cy + 30;
    int lcx = vx + VIEW_W / 2, lcy = vy + VIEW_H / 2;

    if (g_phase == 0) {
        if (ms->left_pressed) {
            for (int m = 0; m < MAP_COUNT; m++) {
                if (hit_rect(ms, vx + 106 + m * 142, vy + 144, 130, 30)) {
                    g_map_idx = m;
                    sfx_tone(620, 30);
                    return true;
                }
            }
            reset_round(true);
            cs_set_lock(true, lcx, lcy);
            return true;
        }
        return false;
    }

    if (ms->left_pressed && hit_rect(ms, cx + cw - 110, cy + ch - 20, 102, 18)) {
        bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
        cs_set_lock(!locked, lcx, lcy);
        return true;
    }
    if (ms->left_pressed && hit_rect(ms, cx + cw - 90, cy + 4, 82, 20)) {
        g_phase = (g_phase == 4) ? 1 : 4;
        if (g_phase == 4) cs_set_lock(false, 0, 0);
        return true;
    }
    if (ms->left_pressed && hit_rect(ms, cx + cw - 118, hy + 12, 104, 24)) {
        reset_round(false);
        return true;
    }
    if (ms->left_pressed && hit_rect(ms, cx + cw - 118, hy + 42, 104, 22)) {
        g_map_idx = (g_map_idx + 1) % MAP_COUNT;
        reset_round(true);
        return true;
    }

    if (g_phase == 4 && ms->left_pressed) {
        int bx = cx + cw / 2 - 220, by = cy + 44;
        for (int i = 0; i < 9; i++) {
            if (hit_rect(ms, bx + 14, by + 38 + i * 26, 412, 22)) {
                if (i == 7) {
                    buy_item(ms->x < bx + 220 ? 7 : 8);
                } else {
                    buy_item(i == 8 ? 9 : i);
                }
                return true;
            }
        }
        if (hit_rect(ms, bx + 150, by + 276, 140, 24)) {
            g_phase = 1;
            return true;
        }
        return false;
    }

    if (g_phase == 2 || g_phase == 3) {
        if (ms->left_pressed) {
            reset_round(false);
            cs_set_lock(true, lcx, lcy);
            return true;
        }
        return false;
    }

    /* Aim with Pointer Lock delta or viewport mouse delta */
    bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
    if (locked) {
        int dx = ms->x - lcx;
        int dy = ms->y - lcy;
        if (iabs32(dx) > 0 && iabs32(dx) < 180) {
            int step = dx / 3;
            if (step == 0) step = (dx > 0) ? 1 : -1;
            g_ang = (g_ang + step) & 255;
        }
        if (iabs32(dy) > 0 && iabs32(dy) < 140) {
            g_pitch -= dy / 4;
            if (g_pitch < -34) g_pitch = -34;
            if (g_pitch > 34) g_pitch = 34;
        }
    } else if (hit_rect(ms, vx, vy, VIEW_W, VIEW_H)) {
        if (g_last_mx >= 0) {
            int dx = ms->x - g_last_mx;
            if (iabs32(dx) > 1 && iabs32(dx) < 60) g_ang = (g_ang + dx / 4) & 255;
        }
        g_last_mx = ms->x;
        g_last_my = ms->y;
    }

    if (ms->right_pressed && g_weapon == W_AWP) {
        g_scoped = !g_scoped;
        sfx_tone(920, 24);
        return true;
    }
    if (ms->left_pressed || (G_WEAPONS[g_weapon].auto_fire && ms->left_down)) {
        if (!locked && hit_rect(ms, vx, vy, VIEW_W, VIEW_H)) cs_set_lock(true, lcx, lcy);
        fire_weapon(now);
        return true;
    }
    return false;
}

static bool cs_key(uint8_t k) {
    uint32_t now = g_api->timer_get_ms();
    if (k == 27) {
        if (g_phase == 4) { g_phase = 1; return true; }
        if (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock()) {
            cs_set_lock(false, 0, 0);
            g_api->k_strcpy(g_status_msg, "Pointer Lock solto! Clique na tela ou [L] para travar.");
            return true;
        }
        return false;
    }

    if (g_phase == 0) {
        if (k == '\n' || k == ' ') { reset_round(true); return true; }
        if (k == '1' || k == '2' || k == '3') { g_map_idx = (k - '1'); return true; }
        return false;
    }

    if (g_phase == 2 || g_phase == 3) {
        if (k == '\n' || k == ' ') { reset_round(false); return true; }
        return false;
    }

    if (k == '\t') { g_show_scoreboard = !g_show_scoreboard; return true; }
    if (k == 'b' || k == 'B') {
        g_phase = (g_phase == 4) ? 1 : 4;
        if (g_phase == 4) cs_set_lock(false, 0, 0);
        return true;
    }
    if (k == 'l' || k == 'L') {
        bool locked = (g_api->mouse_is_pointer_lock && g_api->mouse_is_pointer_lock());
        cs_set_lock(!locked, 480, 290);
        return true;
    }

    if (g_phase == 4) {
        if (k >= '1' && k <= '8') { buy_item(k - '1'); return true; }
        if (k == '9') { buy_item(8); return true; }
        if (k == '0') { buy_item(9); return true; }
        return false;
    }

    if (k == ' ') { fire_weapon(now); return true; }
    if (k == 'r' || k == 'R') { do_reload(now); return true; }
    if (k == 'g' || k == 'G') { throw_grenade(false, now); return true; }
    if (k == 'f' || k == 'F') {
        if (g_weapon == W_AWP) { g_scoped = !g_scoped; sfx_tone(920, 24); }
        else throw_grenade(true, now);
        return true;
    }
    if (k >= '1' && k <= '8') {
        int slot = k - '1';
        if (g_owned[slot]) {
            g_weapon = slot;
            g_reloading = false;
            g_scoped = false;
            sfx_tone(440, 24);
        }
        return true;
    }

    int32_t spd = (g_weapon == W_KNIFE) ? 62 : 46;
    if (k == 'w' || k == 'W' || k == KEY_UP)    { move_player((fp_cos(g_ang) * spd) / 256, (fp_sin(g_ang) * spd) / 256); return true; }
    if (k == 's' || k == 'S' || k == KEY_DOWN)  { move_player(-(fp_cos(g_ang) * spd) / 256, -(fp_sin(g_ang) * spd) / 256); return true; }
    if (k == 'a' || k == 'A')                   { move_player((fp_sin(g_ang) * spd) / 256, -(fp_cos(g_ang) * spd) / 256); return true; }
    if (k == 'd' || k == 'D')                   { move_player(-(fp_sin(g_ang) * spd) / 256, (fp_cos(g_ang) * spd) / 256); return true; }
    if (k == KEY_LEFT || k == 'q' || k == 'Q')  { g_ang = (g_ang - 6) & 255; return true; }
    if (k == KEY_RIGHT)                         { g_ang = (g_ang + 6) & 255; return true; }
    if (k == 'e' || k == 'E') {
        if (g_bomb_planted) {
            int32_t dx = g_bomb_x - g_px, dy = g_bomb_y - g_py;
            uint32_t d = isqrt32((uint32_t)(dx * dx + dy * dy));
            if (d < 460U) {
                g_defuse_pct += g_has_kit ? 25 : 12;
                sfx_tone(920, 32);
                if (g_defuse_pct >= 100) {
                    g_bomb_planted = false;
                    finish_round(true, "C4 desarmada! Counter-Terrorists Win!", now);
                }
                return true;
            }
        }
        g_ang = (g_ang + 6) & 255;
        return true;
    }
    return false;
}

static bool cs_tick(uint32_t now) {
    if (g_phase != 1) return false;
    if (now - g_last_tick_ms < 55U) return false;
    g_last_tick_ms = now;
    bool changed = false;

    if (g_recoil_kick > 0) { g_recoil_kick = (g_recoil_kick > 2) ? (g_recoil_kick - 2) : 0; changed = true; }
    if (g_cross_spread > 0) { g_cross_spread--; changed = true; }

    if (g_reloading && now >= g_reload_done_ms) {
        const weapon_def_t *w = &G_WEAPONS[g_weapon];
        int need = w->mag_size - g_ammo[g_weapon];
        int take = (g_reserve[g_weapon] < need) ? g_reserve[g_weapon] : need;
        g_ammo[g_weapon] += take;
        g_reserve[g_weapon] -= take;
        g_reloading = false;
        g_api->k_strcpy(g_status_msg, "Pronto para combate!");
        sfx_tone(540, 35);
        changed = true;
    }

    /* Active thrown grenade simulation */
    if (g_nade.active) {
        int32_t nx = g_nade.x + g_nade.vx;
        int32_t ny = g_nade.y + g_nade.vy;
        if (!is_solid_xy(nx, g_nade.y)) g_nade.x = nx; else g_nade.vx = -g_nade.vx / 2;
        if (!is_solid_xy(g_nade.x, ny)) g_nade.y = ny; else g_nade.vy = -g_nade.vy / 2;
        if (now >= g_nade.detonate_ms) {
            g_nade.active = false;
            if (g_nade.is_flash) {
                sfx_tone(2100, 140);
                int32_t pdx = g_nade.x - g_px, pdy = g_nade.y - g_py;
                if (isqrt32((uint32_t)(pdx * pdx + pdy * pdy)) < 750U) g_flash_screen_until_ms = now + 1100U;
                for (int i = 0; i < MAX_BOTS; i++) {
                    if (!g_bots[i].alive) continue;
                    int32_t dx = g_nade.x - g_bots[i].x, dy = g_nade.y - g_bots[i].y;
                    if (isqrt32((uint32_t)(dx * dx + dy * dy)) < 1200U) g_bots[i].blind_until_ms = now + 3800U;
                }
            } else {
                sfx_noise(220);
                for (int i = 0; i < MAX_BOTS; i++) {
                    if (!g_bots[i].alive) continue;
                    int32_t dx = g_nade.x - g_bots[i].x, dy = g_nade.y - g_bots[i].y;
                    uint32_t d = isqrt32((uint32_t)(dx * dx + dy * dy));
                    if (d < 900U) {
                        int dmg = 95 - (int)(d / 11U);
                        if (dmg > 0) {
                            g_bots[i].hp -= dmg;
                            g_bots[i].hurt_until_ms = now + 260U;
                            if (g_bots[i].hp <= 0) {
                                g_bots[i].hp = 0; g_bots[i].alive = false;
                                g_kills++; g_money += 300; if (g_money > 16000) g_money = 16000;
                                push_killfeed("CT [HE] Terrorist", C_YELLOW, now);
                            }
                        }
                    }
                }
                if (alive_bots_count() == 0 && !g_bomb_planted) {
                    finish_round(true, "Terroristas eliminados! CT Win!", now);
                    return true;
                }
            }
            changed = true;
        }
    }

    /* Dynamic C4 Bomb plant on Round 1 + Bomb timer */
    if (!g_bomb_planted && alive_bots_count() > 0 && now >= g_bomb_autoplant_ms) {
        g_bomb_planted = true;
        g_bomb_explode_ms = now + 45000U;
        g_bomb_next_beep_ms = now + 1000U;
        g_api->k_strcpy(g_round_msg, "C4 plantada no Bombsite A! Corra [E]!");
        g_round_msg_until_ms = now + 4000U;
        sfx_tone(1200, 60);
        changed = true;
    }

    if (g_bomb_planted) {
        if (now >= g_bomb_explode_ms) {
            sfx_noise(360);
            finish_round(false, "C4 explodiu! Terrorists Win!", now);
            return true;
        }
        if (now >= g_bomb_next_beep_ms) {
            uint32_t rem = g_bomb_explode_ms - now;
            uint32_t gap = (rem < 6000U) ? 250U : (rem < 15000U ? 520U : 1000U);
            g_bomb_next_beep_ms = now + gap;
            sfx_tone(2400, 20);
            changed = true;
        }
    }

    /* Bot AI patrol, alert & combat */
    for (int i = 0; i < MAX_BOTS; i++) {
        bot_t *bt = &g_bots[i];
        if (!bt->alive) continue;
        if (now < bt->blind_until_ms) continue;

        int32_t dx = g_px - bt->x;
        int32_t dy = g_py - bt->y;
        uint32_t d = isqrt32((uint32_t)(dx * dx + dy * dy));
        bool los = (d < 2300U) && line_of_sight(bt->x, bt->y, g_px, g_py);

        if (los) {
            bt->state = 1;
            if (now >= bt->next_shot_ms) {
                bt->next_shot_ms = now + 760U + (cs_rand() % 520U);
                bt->flash_until_ms = now + 85U;
                if ((cs_rand() % 100U) < (d < 900U ? 48U : 25U)) {
                    int dmg = 6 + (int)(cs_rand() % 8U);
                    if (g_armor > 0) {
                        int absb = dmg / 2;
                        g_armor -= absb; if (g_armor < 0) g_armor = 0;
                        dmg -= absb;
                    }
                    g_hp -= dmg;
                    g_hurt_until_ms = now + 180U;
                    sfx_tone(120, 38);
                    if (g_hp <= 0) {
                        g_hp = 0;
                        push_killfeed("Terrorist eliminou Voce!", C_RED, now);
                        finish_round(false, "Voce foi eliminado! Terrorists Win!", now);
                        return true;
                    }
                }
                changed = true;
            }
        } else {
            int32_t nx = bt->x + bt->vx;
            int32_t ny = bt->y + bt->vy;
            if (is_solid_xy(nx, bt->y)) bt->vx = -bt->vx; else bt->x = nx;
            if (is_solid_xy(bt->x, ny)) bt->vy = -bt->vy; else bt->y = ny;
            changed = true;
        }
    }

    return changed;
}

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    if (!api) return 0;
    g_api = api;
    if (!g_inited) {
        g_inited = true;
        init_engine_buffers();
        reset_round(true);
        g_phase = 0;
    }

    switch (op) {
        case AEX_OP_INIT:
            if (!g_fb) init_engine_buffers();
            reset_round(true);
            g_phase = 0;
            return 1;
        case AEX_OP_DRAW:
            cs_draw(a, b, c, d);
            return 1;
        case AEX_OP_MOUSE:
            return ptr ? (cs_mouse(a, b, c, d, (const mouse_state_t *)ptr) ? 1 : 0) : 0;
        case AEX_OP_KEY:
            return cs_key((uint8_t)a) ? 1 : 0;
        case AEX_OP_TICK:
            return cs_tick((uint32_t)a) ? 1 : 0;
        default:
            return 0;
    }
}
