/*
 * Aether-x86 OS v3.11 - Extended Games & Ported Programs Suite
 * Pure 32-bit Freestanding C (zero 64-bit division, zero libc).
 * Games: Snake Pro, 2048, Breakout, Pong Classic.
 * Programs: Inspetor Hex, Calendario RTC, Fractais 32-bit, Benchmark CPU/RAM.
 */
#ifndef AETHER_MORE_APPS_H
#define AETHER_MORE_APPS_H

#include "gui.h"
#include "mouse.h"

void more_app_get_meta(win_app_t app, char *title, int *w, int *h);
void more_app_draw(win_app_t app, int x, int y, int w, int h);
bool more_app_handle_mouse(win_app_t app, int x, int y, int w, int h, const mouse_state_t *ms);
bool more_app_handle_key(win_app_t app, uint8_t key);
bool more_app_tick(win_app_t app, uint32_t now_ms);

#endif
