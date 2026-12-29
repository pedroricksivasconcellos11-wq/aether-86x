/*
 * Aether-x86 OS v3.8 - Minicraft Pro 8.2 Native 3D Voxel Engine
 * Adapted directly from user's minicraft-pro-8-2 zip (biomes, blocks, jetpack,
 * Lucky Blocks, magic staffs & bosses) in 100% pure freestanding 32-bit C.
 */
#ifndef AETHER_MINICRAFT_H
#define AETHER_MINICRAFT_H

#include "types.h"
#include "mouse.h"

void minicraft_init(void);
void minicraft_draw(int x, int y, int w, int h);
bool minicraft_handle_mouse(int x, int y, int w, int h, const mouse_state_t *ms);
bool minicraft_handle_key(uint8_t key);
bool minicraft_tick(uint32_t now_ms);

#endif
