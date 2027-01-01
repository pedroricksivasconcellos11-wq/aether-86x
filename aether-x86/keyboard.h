/*
 * Aether-x86 OS v2.0 - PS/2 Keyboard Driver (ABNT2 BR & US Layouts)
 */
#ifndef AETHER_KEYBOARD_H
#define AETHER_KEYBOARD_H

#include "types.h"

/* Special key codes (> 0x80) */
#define KEY_NONE   0x00
#define KEY_UP     0x81
#define KEY_DOWN   0x82
#define KEY_LEFT   0x83
#define KEY_RIGHT  0x84
#define KEY_HOME   0x85
#define KEY_END    0x86
#define KEY_DEL    0x87
#define KEY_PGUP   0x88
#define KEY_PGDN   0x89
#define KEY_F1     0x8A
#define KEY_F5     0x8B
#define KEY_WIN    0x8C
#define KEY_ESC    0x1B
#define KEY_CTRL_C 0x03
#define KEY_CTRL_Q 0x11
#define KEY_CTRL_S 0x13
#define KEY_CTRL_L 0x0C

void kbd_init(void);
bool kbd_has_key(void);
uint8_t kbd_getc_nonblock(void);
uint8_t kbd_getc(void);
bool kbd_check_ctrl_c(void);
void kbd_set_keymap(const char *name);
const char *kbd_get_keymap(void);
void kbd_set_repeat_preset(int level); /* 0=Normal, 1=Rapido, 2=Turbo (250ms/30Hz) */
int kbd_get_repeat_preset(void);
const char *kbd_get_repeat_name(void);
uint32_t kbd_get_event_count(void);
void kbd_poll_fallback(void);
void kbd_inject_key(uint8_t key);
void kbd_refresh_typematic(void);
bool kbd_is_key_held(void);

#endif
