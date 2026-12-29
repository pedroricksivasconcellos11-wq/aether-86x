/*
 * Aether-x86 OS v3.7 - AetherChrome Graphical Browser
 * Pure Bare-Metal C: Multi-tab + HTTPS/TLS 1.2 + MiniJS + BMP Images + AEV1 Video Player.
 */
#ifndef AETHER_BROWSER_GUI_H
#define AETHER_BROWSER_GUI_H

#include "types.h"
#include "gfx.h"
#include "mouse.h"

void browser_gui_init(void);
void browser_gui_open_url(const char *url);
void browser_gui_draw(int wx, int wy, int ww, int wh, bool focused);
/* Returns true if window needs redraw */
bool browser_gui_handle_mouse(int wx, int wy, int ww, int wh,
                              const mouse_state_t *ms, cursor_style_t *out_cursor);
bool browser_gui_handle_key(uint8_t key);
bool browser_gui_is_typing_url(void);
/* Live video frame pump: call from GUI loop; returns true if browser needs redraw */
bool browser_gui_tick(uint32_t now_ms);

#endif
