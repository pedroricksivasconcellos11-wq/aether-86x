/*
 * Aether-x86 OS - Phase 4 SDL-Lite Video, Input & Timing Layer
 * Minimal hardware-facing abstraction over gfx, keyboard, mouse, and timer
 * designed to simplify porting real C game engines onto Aether-x86.
 */
#ifndef AETHER_SDL_LITE_H
#define AETHER_SDL_LITE_H

#include "types.h"
#include "mouse.h"

typedef struct {
    int       w;
    int       h;
    uint32_t *pixels; /* RGBA32 pixel buffer */
} asdl_surface_t;

typedef enum {
    ASDL_EV_NONE = 0,
    ASDL_EV_KEY_DOWN,
    ASDL_EV_MOUSE_MOVE,
    ASDL_EV_MOUSE_DOWN,
    ASDL_EV_MOUSE_UP,
} asdl_event_type_t;

typedef struct {
    asdl_event_type_t type;
    uint8_t           key;
    int               mx;
    int               my;
    int               dx;
    int               dy;
    uint8_t           buttons;
} asdl_event_t;

bool            asdl_init(void);
void            asdl_quit(void);
bool            asdl_is_ready(void);
asdl_surface_t *asdl_create_surface(int w, int h);
void            asdl_free_surface(asdl_surface_t *s);
void            asdl_clear_surface(asdl_surface_t *s, uint32_t rgba32);
void            asdl_present_2x(int dx, int dy, const asdl_surface_t *s);
uint32_t        asdl_get_ticks(void);
bool            asdl_poll_event(asdl_event_t *ev);
void            asdl_get_mouse(mouse_state_t *out);

#endif
