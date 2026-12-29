/*
 * Aether-x86 OS v3.14 - External Program Loader (.AEX)
 */
#ifndef AETHER_AEX_LOADER_H
#define AETHER_AEX_LOADER_H

#include "types.h"
#include "gfx.h"
#include "mouse.h"

void aex_loader_init(void);
bool aex_ensure_loaded(const char *name);
bool aex_get_meta(const char *name, char *title, int *w, int *h);
bool aex_draw(const char *name, int cx, int cy, int cw, int ch);
bool aex_mouse(const char *name, int cx, int cy, int cw, int ch, const mouse_state_t *ms);
bool aex_key(const char *name, uint8_t key);
bool aex_tick(const char *name, uint32_t now_ms);
bool aex_press_label(const char *name, const char *lbl);

/* Multi-app / parameterized .AEX dispatch (e.g. CHROME, EXTRA, MORE, XPAPPS, STUDIO) */
bool aex_sub_meta(const char *name, int id, char *title, int *w, int *h);
bool aex_sub_open(const char *name, int id, const void *arg);
bool aex_sub_draw(const char *name, int id, int cx, int cy, int cw, int ch, int flags);
bool aex_sub_mouse(const char *name, int id, int cx, int cy, int cw, int ch,
                   const mouse_state_t *ms, cursor_style_t *out_cursor);
bool aex_sub_key(const char *name, int id, uint8_t key);
bool aex_sub_tick(const char *name, int id, uint32_t now_ms);

int         aex_loaded_count(void);
int         aex_bundle_count(void);
const char *aex_get_status_msg(void);
void        aex_print_status(void);

#endif
