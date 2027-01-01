/*
 * Aether-x86 OS v3.0 - PS/2 Mouse & Laptop Touchpad Driver (IRQ12 + i8042)
 */
#ifndef AETHER_MOUSE_H
#define AETHER_MOUSE_H

#include "types.h"

typedef struct {
    int  x;
    int  y;
    bool left_down;
    bool right_down;
    bool left_pressed;
    bool left_released;
    bool right_pressed;
    int  wheel;
    int  dx;
    int  dy;
    bool locked;
} mouse_state_t;

void mouse_init(int screen_w, int screen_h);
void mouse_set_bounds(int screen_w, int screen_h);
void mouse_set_pointer_lock(bool locked, int lock_x, int lock_y);
bool mouse_is_pointer_lock(void);
void mouse_handle_byte(uint8_t b);
void mouse_handle_usb_hid_report(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel);
void mouse_handle_touch_abs(int abs_x, int abs_y, bool touching);
void mouse_set_sensitivity(int scale);
int  mouse_get_sensitivity(void);
void mouse_set_sensitivity_tenths(int tenths);
int  mouse_get_sensitivity_tenths(void);
const char *mouse_get_device_desc(void);
bool mouse_is_synaptics(void);
uint16_t mouse_synaptics_ver(void);
void mouse_poll(void);
void mouse_get_state(mouse_state_t *out);
void mouse_peek_state(mouse_state_t *out);
bool mouse_is_active(void);
void mouse_shutdown(void);

#endif
