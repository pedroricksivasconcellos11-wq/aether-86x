/*
 * Aether-x86 OS - Phase 4 SDL-Lite Implementation
 */
#include "sdl_lite.h"
#include "gfx.h"
#include "keyboard.h"
#include "timer.h"
#include "kheap.h"
#include "string.h"

static bool g_asdl_ready = false;

bool asdl_init(void) {
    g_asdl_ready = true;
    return true;
}

void asdl_quit(void) {
    g_asdl_ready = false;
}

bool asdl_is_ready(void) {
    return g_asdl_ready;
}

asdl_surface_t *asdl_create_surface(int w, int h) {
    if (w <= 0 || h <= 0 || w > 1280 || h > 900) return NULL;
    uint32_t bytes = (uint32_t)w * (uint32_t)h * 4U;
    asdl_surface_t *s = (asdl_surface_t *)kzalloc(sizeof(asdl_surface_t));
    if (!s) return NULL;
    s->pixels = (uint32_t *)kzalloc(bytes);
    if (!s->pixels) {
        kfree(s);
        return NULL;
    }
    s->w = w;
    s->h = h;
    return s;
}

void asdl_free_surface(asdl_surface_t *s) {
    if (!s) return;
    if (s->pixels) kfree(s->pixels);
    kfree(s);
}

void asdl_clear_surface(asdl_surface_t *s, uint32_t rgba32) {
    if (!s || !s->pixels) return;
    uint32_t count = (uint32_t)s->w * (uint32_t)s->h;
    for (uint32_t i = 0; i < count; i++) {
        s->pixels[i] = rgba32;
    }
}

void asdl_present_2x(int dx, int dy, const asdl_surface_t *s) {
    if (!s || !s->pixels) return;
    gfx_blit_rgba32_2x(dx, dy, (const uint8_t *)s->pixels, s->w, s->h);
}

uint32_t asdl_get_ticks(void) {
    return timer_get_ms();
}

bool asdl_poll_event(asdl_event_t *ev) {
    if (!ev) return false;
    memset(ev, 0, sizeof(*ev));
    if (kbd_has_key()) {
        ev->type = ASDL_EV_KEY_DOWN;
        ev->key = kbd_getc_nonblock();
        return true;
    }
    mouse_state_t ms;
    mouse_get_state(&ms);
    if (ms.left_pressed || ms.right_pressed) {
        ev->type = ASDL_EV_MOUSE_DOWN;
        ev->mx = ms.x;
        ev->my = ms.y;
        ev->buttons = (uint8_t)((ms.left_pressed ? 1 : 0) | (ms.right_pressed ? 2 : 0));
        return true;
    }
    if (ms.left_released) {
        ev->type = ASDL_EV_MOUSE_UP;
        ev->mx = ms.x;
        ev->my = ms.y;
        ev->buttons = 1;
        return true;
    }
    if (ms.dx != 0 || ms.dy != 0) {
        ev->type = ASDL_EV_MOUSE_MOVE;
        ev->mx = ms.x;
        ev->my = ms.y;
        ev->dx = ms.dx;
        ev->dy = ms.dy;
        return true;
    }
    ev->type = ASDL_EV_NONE;
    return false;
}

void asdl_get_mouse(mouse_state_t *out) {
    if (!out) return;
    mouse_get_state(out);
}
