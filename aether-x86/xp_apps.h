/*
 * Aether-x86 OS v3.5 - Complete Interactive Windows XP Native Applications Suite
 * Freestanding C: 100% Original Graphics, Physics, Card Games & Real System Tools.
 */
#ifndef AETHER_XP_APPS_H
#define AETHER_XP_APPS_H

#include "types.h"
#include "gui.h"
#include "mouse.h"

/* Returns title and default window dimensions for application */
void xp_app_get_meta(win_app_t app, char *out_title, int *out_w, int *out_h);

/* Render application client area */
void xp_app_draw(win_app_t app, int cx, int cy, int cw, int ch);

/* Handle mouse press/drag/hover; returns true if handled and window should redraw */
bool xp_app_handle_mouse(win_app_t app, int cx, int cy, int cw, int ch, const mouse_state_t *ms);

/* Handle keyboard input; returns true if handled */
bool xp_app_handle_key(win_app_t app, uint8_t key);

/* Periodic animation/physics tick (~50 ms) for active window; returns true to redraw */
bool xp_app_tick(win_app_t app, uint32_t now_ms);

#endif
