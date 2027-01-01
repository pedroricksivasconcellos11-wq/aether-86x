/*
 * Aether-x86 OS v3.8 - Minicraft Pro 8.2 Native 3D Voxel Engine
 * Ported from the user's minicraft-pro-8-2 project (biomes, blocks, jetpack,
 * Lucky Block, magic staffs, Iron Guardian / Skeleton King / Volcanic Titan).
 * Uses 100% freestanding fixed-point integer math (zero libc, zero float SSE).
 * World map lives in free extended RAM at 0x00160000 (16 KB) so .bss stays tiny.
 */
#include "minicraft.h"
#include "gfx.h"
#include "hda.h"
#include "timer.h"
#include "keyboard.h"
#include "string.h"

#ifdef AEX_APP
#include "aex_sdk.h"
#endif

#define MC_SX 32
#define MC_SY 14
#define MC_SZ 32
#define MC_WORLD_ADDR 0x00160000U

/* Block IDs matching user's Minicraft Pro 8.2 palette & biome content */
enum {
    B_AIR      = 0,
    B_GRASS    = 1,
    B_DIRT     = 2,
    B_STONE    = 3,
    B_WOOD     = 4,
    B_LEAVES   = 5,
    B_SAND     = 6,
    B_SNOW     = 7,
    B_ICE      = 8,
    B_CACTUS   = 9,
    B_SANDSTN  = 10,
    B_BASALT   = 11,
    B_MAGMA    = 12,
    B_CRYSTAL  = 13,
    B_LUCKY    = 14,
    B_ALTAR    = 15,
};

#define MC_FP 256 /* 8-bit fixed-point unit */

/* 64-entry sine lookup for 0..63 (full circle = 256 angles -> quarter table) */
static const int16_t MC_SIN64[64] = {
       0,   25,   50,   74,   98,  121,  142,  162,
     181,  198,  213,  226,  237,  245,  251,  255,
     256,  255,  251,  245,  237,  226,  213,  198,
     181,  162,  142,  121,   98,   74,   50,   25,
       0,  -25,  -50,  -74,  -98, -121, -142, -162,
    -181, -198, -213, -226, -237, -245, -251, -255,
    -256, -255, -251, -245, -237, -226, -213, -198,
    -181, -162, -142, -121,  -98,  -74,  -50,  -25
};

static inline int mc_sin(int ang) { return MC_SIN64[(ang >> 2) & 63]; }
static inline int mc_cos(int ang) { return MC_SIN64[((ang >> 2) + 16) & 63]; }

static const char *mc_block_name(uint8_t b) {
    switch (b) {
        case B_GRASS:   return "Grama";
        case B_DIRT:    return "Terra";
        case B_STONE:   return "Pedra";
        case B_WOOD:    return "Madeira";
        case B_LEAVES:  return "Folhas";
        case B_SAND:    return "Areia";
        case B_SNOW:    return "Neve";
        case B_ICE:     return "Gelo";
        case B_CACTUS:  return "Cacto";
        case B_SANDSTN: return "Arenito";
        case B_BASALT:  return "Basalto";
        case B_MAGMA:   return "Magma";
        case B_CRYSTAL: return "Cristal";
        case B_LUCKY:   return "LuckyBlock";
        case B_ALTAR:   return "AltarBoss";
        default:        return "Ar";
    }
}

static uint32_t mc_block_color(uint8_t b, int shade) {
    uint32_t c;
    switch (b) {
        case B_GRASS:   c = RGB(74, 173, 58);   break;
        case B_DIRT:    c = RGB(134, 96, 67);   break;
        case B_STONE:   c = RGB(128, 132, 138); break;
        case B_WOOD:    c = RGB(122, 82, 48);   break;
        case B_LEAVES:  c = RGB(44, 128, 52);   break;
        case B_SAND:    c = RGB(226, 206, 134); break;
        case B_SNOW:    c = RGB(238, 245, 252); break;
        case B_ICE:     c = RGB(135, 205, 240); break;
        case B_CACTUS:  c = RGB(56, 146, 54);   break;
        case B_SANDSTN: c = RGB(208, 180, 124); break;
        case B_BASALT:  c = RGB(52, 52, 60);    break;
        case B_MAGMA:   c = RGB(234, 88, 12);   break;
        case B_CRYSTAL: c = RGB(139, 92, 246);  break;
        case B_LUCKY:   c = RGB(245, 197, 24);  break;
        case B_ALTAR:   c = RGB(109, 40, 217);  break;
        default:        c = RGB(120, 180, 255); break;
    }
    int r = (int)((c >> 16) & 0xFF);
    int g = (int)((c >> 8) & 0xFF);
    int bl = (int)(c & 0xFF);
    r  = (r  * shade) >> 8;
    g  = (g  * shade) >> 8;
    bl = (bl * shade) >> 8;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (bl > 255) bl = 255;
    return RGB(r, g, bl);
}

static inline uint8_t *mc_world_ptr(void) {
    return (uint8_t *)(uintptr_t)MC_WORLD_ADDR;
}

static inline uint8_t mc_get(int x, int y, int z) {
    if (x < 0 || x >= MC_SX || y < 0 || y >= MC_SY || z < 0 || z >= MC_SZ) return B_AIR;
    return mc_world_ptr()[(y * MC_SZ + z) * MC_SX + x];
}

static inline void mc_set(int x, int y, int z, uint8_t v) {
    if (x < 0 || x >= MC_SX || y < 0 || y >= MC_SY || z < 0 || z >= MC_SZ) return;
    mc_world_ptr()[(y * MC_SZ + z) * MC_SX + x] = v;
}

/* Hotbar slots (classic blocks + Lucky Block + Crystal + Magma + Altar) */
static const uint8_t g_hotbar[9] = {
    B_GRASS, B_DIRT, B_STONE, B_WOOD, B_SAND, B_SNOW, B_MAGMA, B_CRYSTAL, B_LUCKY
};

/* Game State */
static bool     g_mc_ready = false;
static int      g_px, g_py, g_pz;      /* Player position in fixed-point MC_FP */
static int      g_vy = 0;              /* Vertical velocity */
static int      g_yaw = 32;            /* 0..255 */
static int      g_pitch = 0;           /* -30..30 screen offset */
static int      g_slot = 0;            /* 0..8 */
static int      g_hp = 100;
static int      g_fuel = 100;          /* Jetpack fuel 0..100 */
static int      g_score = 0;
static int      g_broken = 0;
static int      g_lucky_opened = 0;
static int      g_time_of_day = 20;    /* 0..255 day/night */
static uint32_t g_last_tick = 0;
static uint32_t g_rng = 0xCAFEBABEU;
static uint32_t g_flash_ms = 0;
static char     g_toast[52] = "WASD andar | Q/E girar | Espaco Jetpack | F Cajado";

/* Active Boss Entity */
static bool g_boss_alive = false;
static int  g_boss_type = 0;           /* 0=Guardiao Ferro, 1=Rei Esqueleto, 2=Tita Vulcanico */
static int  g_boss_x, g_boss_y, g_boss_z;
static int  g_boss_hp = 0;
static int  g_boss_max_hp = 100;

/* Camera drag */
static bool g_drag_look = false;
static int  g_drag_lx = 0;
static int  g_drag_ly = 0;

static uint32_t mc_rand(void) {
    g_rng = g_rng * 1103515245U + 12345U;
    return (g_rng >> 8);
}

static const char *boss_name(int t) {
    if (t == 1) return "Rei Esqueleto";
    if (t == 2) return "Tita Vulcanico";
    return "Guardiao de Ferro";
}

static uint32_t boss_color(int t) {
    if (t == 1) return RGB(241, 245, 249);
    if (t == 2) return RGB(249, 115, 22);
    return RGB(148, 163, 184);
}

static void mc_toast(const char *msg) {
    k_strncpy(g_toast, msg, sizeof(g_toast));
}

static void mc_spawn_boss(int type) {
    g_boss_type = type % 3;
    g_boss_alive = true;
    g_boss_max_hp = (type == 2) ? 160 : (type == 1 ? 120 : 100);
    g_boss_hp = g_boss_max_hp;
    g_boss_x = g_px + mc_cos(g_yaw) * 6;
    g_boss_z = g_pz + mc_sin(g_yaw) * 6;
    if (g_boss_x < 2 * MC_FP) g_boss_x = 4 * MC_FP;
    if (g_boss_x > 29 * MC_FP) g_boss_x = 27 * MC_FP;
    if (g_boss_z < 2 * MC_FP) g_boss_z = 4 * MC_FP;
    if (g_boss_z > 29 * MC_FP) g_boss_z = 27 * MC_FP;
    g_boss_y = g_py;
    hda_play_sfx(196, 120);
    k_strcpy(g_toast, "CHEFE! ");
    k_strcat(g_toast, boss_name(g_boss_type));
    k_strcat(g_toast, " invocado! (F atacar)");
}

static void mc_generate_world(void) {
    uint8_t *w = mc_world_ptr();
    memset(w, 0, MC_SX * MC_SY * MC_SZ);
    g_rng = timer_get_ticks() ^ 0x82AB41C7U;

    for (int z = 0; z < MC_SZ; z++) {
        for (int x = 0; x < MC_SX; x++) {
            /* 5 Biomes matching Minicraft Pro 8.2 */
            int biome = 0; /* 0=Planicie, 1=Deserto, 2=Neve, 3=Vulcao, 4=Cristal */
            if (x < 12 && z < 14) biome = 1;       /* Deserto */
            else if (x >= 20 && z < 14) biome = 2; /* Neve/Gelo */
            else if (x < 13 && z >= 20) biome = 3; /* Vulcao */
            else if (x >= 20 && z >= 20) biome = 4;/* Cristal */

            int h = 3 + (((x * 3 + z * 5) ^ (x * z)) & 1);
            if (biome == 3 && x < 7 && z > 25) h = 5;
            if (biome == 4 && x > 25 && z > 25) h = 5;

            uint8_t top = B_GRASS, sub = B_DIRT;
            if (biome == 1)      { top = B_SAND;    sub = B_SANDSTN; }
            else if (biome == 2) { top = B_SNOW;    sub = B_ICE; }
            else if (biome == 3) { top = B_BASALT;  sub = B_MAGMA; }
            else if (biome == 4) { top = B_CRYSTAL; sub = B_STONE; }

            for (int y = 0; y <= h; y++) {
                if (y == 0) mc_set(x, y, z, B_STONE);
                else if (y == h) mc_set(x, y, z, top);
                else if (y == h - 1) mc_set(x, y, z, sub);
                else mc_set(x, y, z, B_STONE);
            }

            /* Trees in plains/snow, Cactus in desert, Crystal spires */
            if (x > 2 && x < 29 && z > 2 && z < 29 && !(x >= 14 && x <= 18 && z >= 14 && z <= 18)) {
                uint32_t r = mc_rand() % 100U;
                if (biome == 0 && r < 4 && h + 5 < MC_SY) {
                    for (int ty = 1; ty <= 3; ty++) mc_set(x, h + ty, z, B_WOOD);
                    for (int dz = -1; dz <= 1; dz++)
                        for (int dx = -1; dx <= 1; dx++)
                            mc_set(x + dx, h + 4, z + dz, B_LEAVES);
                    mc_set(x, h + 5, z, B_LEAVES);
                } else if (biome == 1 && r < 4 && h + 3 < MC_SY) {
                    mc_set(x, h + 1, z, B_CACTUS);
                    mc_set(x, h + 2, z, B_CACTUS);
                } else if (biome == 3 && r < 5) {
                    mc_set(x, h, z, B_MAGMA);
                } else if (biome == 4 && r < 5 && h + 3 < MC_SY) {
                    mc_set(x, h + 1, z, B_CRYSTAL);
                    mc_set(x, h + 2, z, B_CRYSTAL);
                } else if (r == 55 && h + 1 < MC_SY) {
                    mc_set(x, h + 1, z, B_LUCKY);
                }
            }
        }
    }

    /* Central Spawn Plaza with Lucky Blocks & Boss Altar */
    mc_set(16, 4, 16, B_ALTAR);
    mc_set(14, 4, 16, B_LUCKY);
    mc_set(18, 4, 16, B_LUCKY);
    mc_set(16, 4, 14, B_CRYSTAL);
    mc_set(16, 4, 19, B_MAGMA);

    g_px = 16 * MC_FP + MC_FP / 2;
    g_pz = 11 * MC_FP + MC_FP / 2;
    g_py = 6 * MC_FP;
    g_vy = 0;
    g_yaw = 64; /* Looking +Z toward Altar & Lucky Blocks */
    g_pitch = 0;
    g_hp = 100;
    g_fuel = 100;
    g_score = 0;
    g_broken = 0;
    g_lucky_opened = 0;
    g_boss_alive = false;
    g_mc_ready = true;
}

void minicraft_init(void) {
    if (!g_mc_ready) mc_generate_world();
}

static bool mc_is_solid(int bx, int by, int bz) {
    if (bx < 0 || bx >= MC_SX || bz < 0 || bz >= MC_SZ) return true;
    if (by < 0) return true;
    if (by >= MC_SY) return false;
    return mc_get(bx, by, bz) != B_AIR;
}

/* Raycast center crosshair for break/place */
static bool mc_target_block(int max_steps, int *hit_x, int *hit_y, int *hit_z,
                            int *prev_x, int *prev_y, int *prev_z) {
    int dx = mc_cos(g_yaw);
    int dz = mc_sin(g_yaw);
    int dy = (-g_pitch) * 6; /* vertical aim */
    int rx = g_px, ry = g_py + MC_FP / 2, rz = g_pz;
    int px = rx >> 8, py = ry >> 8, pz = rz >> 8;

    for (int i = 0; i < max_steps; i++) {
        rx += dx / 5;
        ry += dy / 5;
        rz += dz / 5;
        int bx = rx >> 8, by = ry >> 8, bz = rz >> 8;
        if (bx == px && by == py && bz == pz) continue;
        if (bx >= 0 && bx < MC_SX && by >= 0 && by < MC_SY && bz >= 0 && bz < MC_SZ) {
            if (mc_get(bx, by, bz) != B_AIR) {
                *hit_x = bx; *hit_y = by; *hit_z = bz;
                *prev_x = px; *prev_y = py; *prev_z = pz;
                return true;
            }
        }
        px = bx; py = by; pz = bz;
    }
    return false;
}

static void mc_break_action(void) {
    int hx, hy, hz, px, py, pz;
    if (!mc_target_block(28, &hx, &hy, &hz, &px, &py, &pz)) {
        mc_toast("Nenhum bloco ao alcance.");
        return;
    }
    uint8_t blk = mc_get(hx, hy, hz);
    if (hy == 0) { mc_toast("Rocha mae indestrutivel!"); return; }
    mc_set(hx, hy, hz, B_AIR);
    g_broken++;
    g_score += 5;
    hda_play_sfx(520, 45);
    if (blk == B_LUCKY) {
        g_lucky_opened++;
        uint32_t ev = mc_rand() % 4U;
        if (ev == 0) { g_score += 100; g_fuel = 100; mc_toast("LUCKY: +100 pts e Combustivel CHEIO!"); hda_play_sfx(880, 90); }
        else if (ev == 1) { g_hp = 100; g_score += 50; mc_toast("LUCKY: Pocao Solar! Vida 100%"); hda_play_sfx(740, 80); }
        else if (ev == 2) { mc_toast("LUCKY: Chuva de Cristal (+75 pts)"); g_score += 75; mc_set(hx, hy, hz, B_CRYSTAL); }
        else { mc_spawn_boss((int)(mc_rand() % 3U)); }
    } else if (blk == B_ALTAR) {
        mc_spawn_boss((int)(mc_rand() % 3U));
    } else {
        k_strcpy(g_toast, "Quebrou: ");
        k_strcat(g_toast, mc_block_name(blk));
    }
}

static void mc_place_action(void) {
    int hx, hy, hz, px, py, pz;
    if (!mc_target_block(28, &hx, &hy, &hz, &px, &py, &pz)) return;
    if (px == (g_px >> 8) && pz == (g_pz >> 8) && (py == (g_py >> 8) || py == (g_py >> 8) - 1)) {
        mc_toast("Nao pode colocar dentro de voce!");
        return;
    }
    if (px >= 0 && px < MC_SX && py >= 0 && py < MC_SY && pz >= 0 && pz < MC_SZ) {
        uint8_t blk = g_hotbar[g_slot];
        mc_set(px, py, pz, blk);
        hda_play_sfx(330, 35);
        k_strcpy(g_toast, "Colocou: ");
        k_strcat(g_toast, mc_block_name(blk));
    }
}

static void mc_cast_staff(void) {
    g_flash_ms = timer_get_ms() + 140U;
    hda_play_sfx(980, 60);
    if (g_boss_alive) {
        int ddx = (g_boss_x - g_px) >> 8;
        int ddz = (g_boss_z - g_pz) >> 8;
        int dist2 = ddx * ddx + ddz * ddz;
        if (dist2 < 140) {
            g_boss_hp -= 25;
            if (g_boss_hp <= 0) {
                g_boss_alive = false;
                g_score += 250;
                g_fuel = 100;
                hda_play_sfx(1046, 120);
                mc_toast("CHEFE DERROTADO! +250 pontos!");
            } else {
                mc_toast("Cajado acertou o chefe! -25 HP");
            }
            return;
        }
    }
    mc_toast("Raio do Cajado disparado! (B invoca chefe)");
}

static void mc_move_step(int fwd, int strafe) {
    int speed = 72; /* ~0.28 block per press */
    int dx = (mc_cos(g_yaw) * fwd - mc_sin(g_yaw) * strafe) * speed / 256;
    int dz = (mc_sin(g_yaw) * fwd + mc_cos(g_yaw) * strafe) * speed / 256;
    int nx = g_px + dx;
    int nz = g_pz + dz;
    int by = (g_py >> 8);
    if (!mc_is_solid(nx >> 8, by, g_pz >> 8) && !mc_is_solid(nx >> 8, by - 1, g_pz >> 8)) {
        g_px = nx;
    } else if (!mc_is_solid(nx >> 8, by + 1, g_pz >> 8)) {
        g_px = nx; g_py += MC_FP; /* auto-step 1 block */
    }
    if (!mc_is_solid(g_px >> 8, by, nz >> 8) && !mc_is_solid(g_px >> 8, by - 1, nz >> 8)) {
        g_pz = nz;
    } else if (!mc_is_solid(g_px >> 8, by + 1, nz >> 8)) {
        g_pz = nz; g_py += MC_FP;
    }
}

bool minicraft_tick(uint32_t now_ms) {
    if (!g_mc_ready) minicraft_init();
    if (now_ms - g_last_tick < 90U) return false;
    g_last_tick = now_ms;

    bool changed = false;
    /* Day/night slow progression */
    if ((now_ms & 511U) < 95U) {
        g_time_of_day = (g_time_of_day + 1) & 255;
        changed = true;
    }

    /* Gravity & floor check */
    g_vy -= 18;
    if (g_vy < -120) g_vy = -120;
    int ny = g_py + g_vy;
    int foot_y = (ny - MC_FP) >> 8;
    if (mc_is_solid(g_px >> 8, foot_y, g_pz >> 8)) {
        g_py = (foot_y + 2) * MC_FP;
        if (g_vy != 0) changed = true;
        g_vy = 0;
        if (g_fuel < 100) { g_fuel += 3; if (g_fuel > 100) g_fuel = 100; }
    } else {
        g_py = ny;
        changed = true;
    }
    if (g_py < 2 * MC_FP) { g_py = 6 * MC_FP; g_vy = 0; changed = true; }

    /* Boss chase */
    if (g_boss_alive) {
        int ddx = g_px - g_boss_x;
        int ddz = g_pz - g_boss_z;
        if (ddx > 400) g_boss_x += 18; else if (ddx < -400) g_boss_x -= 18;
        if (ddz > 400) g_boss_z += 18; else if (ddz < -400) g_boss_z -= 18;
        g_boss_y = g_py;
        changed = true;
    }

    return changed;
}

bool minicraft_handle_key(uint8_t k) {
    if (!g_mc_ready) minicraft_init();
    if (k == 'w' || k == 'W' || k == KEY_UP)    { mc_move_step(1, 0); return true; }
    if (k == 's' || k == 'S' || k == KEY_DOWN)  { mc_move_step(-1, 0); return true; }
    if (k == 'a' || k == 'A')                   { mc_move_step(0, -1); return true; }
    if (k == 'd' || k == 'D')                   { mc_move_step(0, 1); return true; }
    if (k == 'q' || k == 'Q' || k == KEY_LEFT)  { g_yaw = (g_yaw - 8) & 255; return true; }
    if (k == 'e' || k == 'E' || k == KEY_RIGHT) { g_yaw = (g_yaw + 8) & 255; return true; }
    if (k == 'r' || k == 'R')              { if (g_pitch > -24) g_pitch -= 4; return true; }
    if (k == 'v' || k == 'V')              { if (g_pitch < 24) g_pitch += 4; return true; }
    if (k == ' ') {
        if (g_fuel >= 5) {
            g_vy = 115;
            g_fuel -= 6;
            if (g_fuel < 0) g_fuel = 0;
            hda_play_sfx(180 + g_fuel * 2, 25);
            mc_toast("Jetpack ATIVO!");
        } else {
            mc_toast("Combustivel do Jetpack baixo!");
        }
        return true;
    }
    if (k == 'x' || k == 'X') { mc_break_action(); return true; }
    if (k == 'c' || k == 'C') { mc_place_action(); return true; }
    if (k == 'f' || k == 'F') { mc_cast_staff(); return true; }
    if (k == 'b' || k == 'B') { mc_spawn_boss((g_boss_type + 1) % 3); return true; }
    if (k == 'n' || k == 'N') { mc_generate_world(); mc_toast("Novo mundo 5 biomas gerado!"); return true; }
    if (k == 'l' || k == 'L') {
#ifdef AEX_APP
        bool locked = (mouse_is_pointer_lock && mouse_is_pointer_lock());
        if (mouse_set_pointer_lock) mouse_set_pointer_lock(!locked, 512, 360);
        if (gfx_set_cursor_hidden) gfx_set_cursor_hidden(!locked);
        mc_toast(!locked ? "Pointer Lock ATIVO! [L] solta" : "Pointer Lock liberado [L]");
#endif
        return true;
    }
    if (k >= '1' && k <= '9') { g_slot = (int)(k - '1'); return true; }
    return false;
}

bool minicraft_handle_mouse(int x, int y, int w, int h, const mouse_state_t *ms) {
    if (!g_mc_ready) minicraft_init();
    int vx = x + 4, vy = y + 28, vw = w - 8, vh = h - 92;

    /* Top action buttons */
    if (ms->left_pressed && ms->y >= y + 2 && ms->y < y + 24) {
        if (ms->x >= x + w - 84 && ms->x < x + w - 6) {
            mc_generate_world();
            mc_toast("Novo mundo gerado!");
            return true;
        }
        if (ms->x >= x + w - 168 && ms->x < x + w - 90) {
            mc_spawn_boss((g_boss_type + 1) % 3);
            return true;
        }
        if (ms->x >= x + w - 252 && ms->x < x + w - 174) {
            mc_cast_staff();
            return true;
        }
    }

    /* Hotbar slot click */
    int hb_y = y + h - 48;
    if (ms->left_pressed && ms->y >= hb_y && ms->y < hb_y + 28) {
        int slot_w = 40;
        int hb_x = x + (w - 9 * slot_w) / 2;
        if (ms->x >= hb_x && ms->x < hb_x + 9 * slot_w) {
            g_slot = (ms->x - hb_x) / slot_w;
            return true;
        }
    }

    /* Inside 3D viewport */
    if (ms->x >= vx && ms->x < vx + vw && ms->y >= vy && ms->y < vy + vh) {
        if (ms->right_pressed) {
            mc_place_action();
            return true;
        }
        if (ms->left_pressed) {
#ifdef AEX_APP
            if (mouse_set_pointer_lock && (!mouse_is_pointer_lock || !mouse_is_pointer_lock())) {
                mouse_set_pointer_lock(true, vx + vw / 2, vy + vh / 2);
                if (gfx_set_cursor_hidden) gfx_set_cursor_hidden(true);
            }
#endif
            g_drag_look = true;
            g_drag_lx = ms->x;
            g_drag_ly = ms->y;
            mc_break_action();
            return true;
        }
        if (ms->locked) {
            if (ms->dx != 0 || ms->dy != 0) {
                g_yaw = (g_yaw + ms->dx / 2) & 255;
                g_pitch += ms->dy / 3;
                if (g_pitch < -24) g_pitch = -24;
                if (g_pitch > 24) g_pitch = 24;
                return true;
            }
        } else if (ms->left_down && g_drag_look) {
            int dx = ms->x - g_drag_lx;
            int dy = ms->y - g_drag_ly;
            if (dx != 0 || dy != 0) {
                g_yaw = (g_yaw + dx / 2) & 255;
                g_pitch += dy / 3;
                if (g_pitch < -24) g_pitch = -24;
                if (g_pitch > 24) g_pitch = 24;
                g_drag_lx = ms->x;
                g_drag_ly = ms->y;
                return true;
            }
        }
    }
    if (!ms->left_down) g_drag_look = false;
    return false;
}

void minicraft_draw(int x, int y, int w, int h) {
    if (!g_mc_ready) minicraft_init();

    /* Background */
    gfx_fill_rect(x, y, w, h, RGB(15, 23, 42));

    /* Top HUD strip */
    gfx_fill_rect(x, y, w, 26, RGB(30, 41, 59));
    char hud[64], tmp[16];
    k_strcpy(hud, "HP:"); k_itoa(g_hp, tmp); k_strcat(hud, tmp);
    k_strcat(hud, " Fuel:"); k_itoa(g_fuel, tmp); k_strcat(hud, tmp);
    k_strcat(hud, "% Pts:"); k_itoa(g_score, tmp); k_strcat(hud, tmp);
    k_strcat(hud, " Blk:"); k_itoa(g_broken, tmp); k_strcat(hud, tmp);
    gfx_draw_text_bold(x + 8, y + 6, hud, RGB(250, 204, 21));

#ifdef AEX_APP
    bool locked = (mouse_is_pointer_lock && mouse_is_pointer_lock());
    gfx_fill_rect(x + w - 344, y + 3, 84, 20, locked ? RGB(22, 163, 74) : RGB(51, 65, 85));
    gfx_draw_text(x + w - 338, y + 6, locked ? "Lock:ON L" : "Lock [L]", RGB(255, 255, 255));
#endif
    gfx_fill_rect(x + w - 252, y + 3, 76, 20, RGB(14, 116, 144));
    gfx_draw_text(x + w - 242, y + 6, "Cajado", RGB(255, 255, 255));
    gfx_fill_rect(x + w - 168, y + 3, 76, 20, RGB(185, 28, 28));
    gfx_draw_text(x + w - 156, y + 6, "Chefe", RGB(255, 255, 255));
    gfx_fill_rect(x + w - 84, y + 3, 78, 20, RGB(21, 128, 61));
    gfx_draw_text(x + w - 76, y + 6, "NovoMapa", RGB(255, 255, 255));

    /* 3D Viewport */
    int vx = x + 4, vy = y + 28, vw = w - 8, vh = h - 92;
    if (vw < 120 || vh < 80) return;

    /* Dynamic Day / Night sky gradient */
    bool is_night = (g_time_of_day >= 128);
    uint32_t sky_top = is_night ? RGB(10, 14, 34) : RGB(56, 152, 236);
    uint32_t sky_bot = is_night ? RGB(30, 41, 78) : RGB(186, 230, 253);
    int horizon = vy + vh / 2 - g_pitch * 2;
    if (horizon < vy + 10) horizon = vy + 10;
    if (horizon > vy + vh - 10) horizon = vy + vh - 10;
    gfx_fill_grad_v(vx, vy, vw, horizon - vy, sky_top, sky_bot);
    gfx_fill_grad_v(vx, horizon, vw, vy + vh - horizon,
                    is_night ? RGB(20, 32, 28) : RGB(62, 118, 52),
                    is_night ? RGB(12, 18, 20) : RGB(38, 72, 34));

    /* Sun or Moon */
    int sun_x = vx + ((g_time_of_day * 3) % (vw - 20)) + 10;
    gfx_fill_circle(sun_x, vy + 24, 11, is_night ? RGB(226, 232, 240) : RGB(253, 224, 71));

    /* Software 3D Voxel Raycaster (column-major vertical bands for high FPS on C700!) */
    int cols = vw / 4;
    int rows = vh / 4;
    if (cols > 152) cols = 152;
    if (rows > 86)  rows = 86;
    int cw = vw / cols;
    int ch = vh / rows;
    if (cw < 1) cw = 1;
    if (ch < 1) ch = 1;

    int fwd_x = mc_cos(g_yaw);
    int fwd_z = mc_sin(g_yaw);
    int rgt_x = -fwd_z;
    int rgt_z = fwd_x;

    for (int cx = 0; cx < cols; cx++) {
        int cam_x = ((cx * 2 - cols) * 180) / cols; /* FOV factor */
        int ray_dx = fwd_x + ((rgt_x * cam_x) >> 8);
        int ray_dz = fwd_z + ((rgt_z * cam_x) >> 8);

        /* Raymarch horizontal distances from near to far for layered terrain & blocks */
        int last_top = rows;
        int sx_px = vx + cx * cw;
        for (int step = 2; step <= 44; step++) {
            int wx = (g_px + ((ray_dx * step * 96) >> 8)) >> 8;
            int wz = (g_pz + ((ray_dz * step * 96) >> 8)) >> 8;
            if (wx < 0 || wx >= MC_SX || wz < 0 || wz >= MC_SZ) break;

            /* Find highest visible block column at (wx, wz) */
            for (int wy = MC_SY - 1; wy >= 0; wy--) {
                uint8_t blk = mc_get(wx, wy, wz);
                if (blk == B_AIR) continue;
                int rel_y = ((wy + 1) * MC_FP) - (g_py + 96);
                int scr_y = (rows / 2) - g_pitch / 2 - ((rel_y * 42) / (step * 128));
                if (scr_y < 0) scr_y = 0;
                if (scr_y < last_top) {
                    int fog = 256 - step * 4;
                    if (is_night) fog = (fog * 140) >> 8;
                    if (fog < 64) fog = 64;
                    uint32_t col_top = mc_block_color(blk, fog);
                    uint32_t col_sid = mc_block_color(blk, (fog * 195) >> 8);
                    int band_h = last_top - scr_y;
                    if (band_h > 0) {
                        gfx_fill_rect(sx_px, vy + scr_y * ch, cw, ch, col_top);
                        if (band_h > 1) {
                            gfx_fill_rect(sx_px, vy + (scr_y + 1) * ch, cw, (band_h - 1) * ch, col_sid);
                        }
                    }
                    last_top = scr_y;
                }
                break;
            }
            if (last_top <= 0) break;
        }
    }

    /* Draw Boss 3D sprite billboard if alive */
    if (g_boss_alive) {
        int bdx = g_boss_x - g_px;
        int bdz = g_boss_z - g_pz;
        int depth = (bdx * fwd_x + bdz * fwd_z) >> 8;
        if (depth > 200 && depth < 4200) {
            int side = (bdx * rgt_x + bdz * rgt_z) >> 8;
            int bx = vx + vw / 2 + (side * vw) / (depth * 2);
            int sz = (12000 / depth);
            if (sz < 14) sz = 14;
            if (sz > 96) sz = 96;
            int by = horizon - sz / 2;
            uint32_t bc = boss_color(g_boss_type);
            gfx_fill_rect(bx - sz / 2, by, sz, sz, bc);
            gfx_rect(bx - sz / 2, by, sz, sz, RGB(15, 23, 42));
            gfx_fill_rect(bx - sz / 4, by + sz / 4, sz / 6 + 2, sz / 6 + 2, RGB(239, 68, 68));
            gfx_fill_rect(bx + sz / 8, by + sz / 4, sz / 6 + 2, sz / 6 + 2, RGB(239, 68, 68));
            /* Boss HP bar */
            int bw = 80;
            gfx_fill_rect(bx - bw / 2, by - 12, bw, 7, RGB(15, 23, 42));
            gfx_fill_rect(bx - bw / 2 + 1, by - 11, ((bw - 2) * g_boss_hp) / g_boss_max_hp, 5, RGB(239, 68, 68));
        }
    }

    /* Magic Staff Flash */
    if (timer_get_ms() < g_flash_ms) {
        gfx_line(vx + vw - 40, vy + vh - 10, vx + vw / 2, vy + vh / 2, RGB(56, 189, 248));
        gfx_fill_circle(vx + vw / 2, vy + vh / 2, 16, RGB(125, 211, 252));
    }

    /* Center Crosshair */
    int ccx = vx + vw / 2, ccy = vy + vh / 2;
    gfx_fill_rect(ccx - 7, ccy - 1, 15, 2, RGB(255, 255, 255));
    gfx_fill_rect(ccx - 1, ccy - 7, 2, 15, RGB(255, 255, 255));
    gfx_rect(vx, vy, vw, vh, RGB(51, 65, 85));

    /* Bottom Hotbar (9 slots) */
    int slot_w = 40;
    int hb_x = x + (w - 9 * slot_w) / 2;
    int hb_y = y + h - 48;
    for (int i = 0; i < 9; i++) {
        int sx = hb_x + i * slot_w;
        gfx_fill_rect(sx + 1, hb_y, slot_w - 2, 26, i == g_slot ? RGB(248, 250, 252) : RGB(30, 41, 59));
        gfx_fill_rect(sx + 6, hb_y + 4, slot_w - 12, 18, mc_block_color(g_hotbar[i], 256));
        gfx_rect(sx + 1, hb_y, slot_w - 2, 26, i == g_slot ? RGB(250, 204, 21) : RGB(100, 116, 139));
        char nb[2] = { (char)('1' + i), '\0' };
        gfx_draw_text(sx + 3, hb_y + 2, nb, i == g_slot ? RGB(15, 23, 42) : RGB(226, 232, 240));
    }

    /* Status toast + controls */
    gfx_draw_text(x + 8, y + h - 18, g_toast, RGB(147, 197, 253));
    gfx_draw_text(x + w - 110, y + h - 18, mc_block_name(g_hotbar[g_slot]), RGB(250, 204, 21));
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
    .win_w       = 640,
    .win_h       = 440,
    .title       = "Minicraft Pro 8.2 (3D)",
    .reserved    = { 0, 0 },
};

int aex_main(const aex_api_t *api, int op, int a, int b, int c, int d, const void *ptr) {
    g_aex_api = api;
    switch (op) {
        case AEX_OP_INIT:
        case AEX_OP_OPEN:
            minicraft_init();
            return 1;
        case AEX_OP_DRAW:
            minicraft_draw(a, b, c, d);
            return 1;
        case AEX_OP_MOUSE:
            return minicraft_handle_mouse(a, b, c, d, (const mouse_state_t *)ptr) ? 1 : 0;
        case AEX_OP_KEY:
            return minicraft_handle_key((uint8_t)a) ? 1 : 0;
        case AEX_OP_TICK:
            return minicraft_tick((uint32_t)a) ? 1 : 0;
        default:
            return 0;
    }
}
#endif
