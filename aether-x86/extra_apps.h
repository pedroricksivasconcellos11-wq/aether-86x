/*
 * Aether-x86 OS v3.8 - Extra Native Apps & Games Suite
 * Tetris Pro, Flappy Aether, AetherPiano (Intel HDA/PC Speaker),
 * Cronometro & Relogio Analogico, Conversor Universal & IMC.
 */
#ifndef AETHER_EXTRA_APPS_H
#define AETHER_EXTRA_APPS_H

#include "gui.h"
#include "mouse.h"

void extra_app_get_meta(win_app_t app, char *title, int *w, int *h);
void extra_app_draw(win_app_t app, int x, int y, int w, int h);
bool extra_app_handle_mouse(win_app_t app, int x, int y, int w, int h, const mouse_state_t *ms);
bool extra_app_handle_key(win_app_t app, uint8_t key);
bool extra_app_tick(win_app_t app, uint32_t now_ms);

#endif
