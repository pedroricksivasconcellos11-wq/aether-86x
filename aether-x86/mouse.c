/*
 * Aether-x86 OS v3.0 - PS/2 Mouse & Laptop Touchpad Driver (IRQ12 + Polling)
 * Supports standard 3-byte PS/2 and 4-byte IntelliMouse scroll wheel.
 */
#include "mouse.h"
#include "idt.h"
#include "io.h"
#include "timer.h"

static int  g_max_w = 1024;
static int  g_max_h = 768;
static volatile int  g_x = 512;
static volatile int  g_y = 384;
static volatile bool g_left_down  = false;
static volatile bool g_right_down = false;
static volatile bool g_left_pressed  = false;
static volatile bool g_left_released = false;
static volatile bool g_right_pressed = false;
static volatile int  g_wheel_accum   = 0;
static volatile int  g_raw_dx        = 0;
static volatile int  g_raw_dy        = 0;
static volatile bool g_pointer_lock  = false;
static volatile int  g_lock_x        = 512;
static volatile int  g_lock_y        = 384;

static uint8_t  g_pkt[4];
static uint8_t  g_idx = 0;
static uint32_t g_last_byte_ms = 0;
static bool     g_has_wheel = false;
static bool     g_is_synaptics = false;
static uint16_t g_syn_ver = 0;
static bool     g_active    = false;
static bool     g_touch_seen = false;
static bool     g_usb_hid_seen = false;
static int      g_sensitivity_tenth = 25; /* 2.5x default speed + dynamic acceleration */

void mouse_set_sensitivity_tenths(int tenths) {
    if (tenths < 5)  tenths = 5;
    if (tenths > 50) tenths = 50;
    g_sensitivity_tenth = tenths;
}

int mouse_get_sensitivity_tenths(void) {
    return g_sensitivity_tenth;
}

void mouse_set_sensitivity(int scale) {
    if (scale <= 1)      g_sensitivity_tenth = 10;
    else if (scale == 2) g_sensitivity_tenth = 25; /* 2.5x selected */
    else if (scale == 3) g_sensitivity_tenth = 35;
    else if (scale == 4) g_sensitivity_tenth = 45;
    else                 g_sensitivity_tenth = 50;
}

int mouse_get_sensitivity(void) {
    return (g_sensitivity_tenth + 5) / 10;
}

const char *mouse_get_device_desc(void) {
    if (g_usb_hid_seen) return "Mouse USB HID (2.4GHz / Sem Fio)";
    if (g_touch_seen) return "Touchscreen I2C + USB HID (Absoluto)";
    if (g_is_synaptics) return "Synaptics Touchpad PS/2 (2.5x)";
    return g_has_wheel ? "PS/2 + Touchpad + USB HID (Wheel 2.5x)" : "PS/2 + Touchpad + USB HID (2.5x)";
}

bool mouse_is_synaptics(void) { return g_is_synaptics; }
uint16_t mouse_synaptics_ver(void) { return g_syn_ver; }

void mouse_handle_usb_hid_report(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel) {
    g_usb_hid_seen = true;
    g_active = true;

    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;
    int scale = g_sensitivity_tenth;
    /* Dynamic speed acceleration:
     * Gentle movement preserves single-pixel targeting;
     * Quick flicks get accelerated to easily span 1024x768 resolution. */
    if (adx > 5 || ady > 5)   scale += 8;
    if (adx > 12 || ady > 12) scale += 12;

    int mdx = ((int)dx * scale) / 10;
    int mdy = ((int)dy * scale) / 10;

    uint32_t irq = irq_save();
    g_raw_dx += mdx;
    g_raw_dy += mdy;
    if (g_pointer_lock) {
        g_x = g_lock_x;
        g_y = g_lock_y;
    } else {
        int nx = g_x + mdx;
        int ny = g_y + mdy;
        if (nx < 0) nx = 0;
        if (ny < 0) ny = 0;
        if (nx >= g_max_w) nx = g_max_w - 1;
        if (ny >= g_max_h) ny = g_max_h - 1;
        g_x = nx;
        g_y = ny;
    }

    bool new_l = (buttons & 0x01U) != 0;
    bool new_r = (buttons & 0x02U) != 0;
    if (new_l && !g_left_down)  g_left_pressed  = true;
    if (!new_l && g_left_down)  g_left_released = true;
    if (new_r && !g_right_down) g_right_pressed = true;
    g_left_down  = new_l;
    g_right_down = new_r;

    if (wheel != 0) {
        g_wheel_accum += wheel;
    }
    irq_restore(irq);
}

void mouse_handle_touch_abs(int abs_x, int abs_y, bool touching) {
    g_touch_seen = true;
    g_active = true;
    if (abs_x < 0) abs_x = 0;
    if (abs_y < 0) abs_y = 0;
    if (abs_x >= g_max_w) abs_x = g_max_w - 1;
    if (abs_y >= g_max_h) abs_y = g_max_h - 1;

    uint32_t irq = irq_save();
    g_x = abs_x;
    g_y = abs_y;
    if (touching && !g_left_down)  g_left_pressed  = true;
    if (!touching && g_left_down)  g_left_released = true;
    g_left_down = touching;
    irq_restore(irq);
}

static void i8042_wait_write(void) {
    for (int i = 0; i < 60000; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU || (st & 0x02U) == 0) return;
        io_wait();
    }
}

static bool i8042_wait_read(void) {
    for (int i = 0; i < 60000; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU) return false;
        if (st & 0x01U) return true;
        io_wait();
    }
    return false;
}

static void mouse_write(uint8_t val) {
    i8042_wait_write();
    outb(0x64, 0xD4);
    i8042_wait_write();
    outb(0x60, val);
}

static uint8_t mouse_read_ack(void) {
    if (i8042_wait_read()) return inb(0x60);
    return 0;
}

static void mouse_cmd(uint8_t cmd) {
    mouse_write(cmd);
    (void)mouse_read_ack();
}

static bool mouse_cmd_ack(uint8_t cmd) {
    mouse_write(cmd);
    return mouse_read_ack() == 0xFAU;
}

static void mouse_set_rate(uint8_t rate) {
    mouse_cmd(0xF3);
    mouse_cmd(rate);
}

void mouse_handle_byte(uint8_t b) {
    uint32_t now = timer_get_ms();
    if (g_idx > 0 && (now - g_last_byte_ms) > 150U) {
        g_idx = 0; /* Resync after dropped byte */
    }
    g_last_byte_ms = now;
    if (g_idx == 0 && (b & 0x08U) == 0) {
        return; /* Wait for valid sync packet byte 0 */
    }
    g_pkt[g_idx++] = b;
    uint8_t needed = g_has_wheel ? 4 : 3;
    if (g_idx < needed) return;
    g_idx = 0;

    uint8_t flags = g_pkt[0];
    if (flags & 0xC0U) return; /* Discard overflow */

    int dx = (int)g_pkt[1];
    int dy = (int)g_pkt[2];
    if (flags & 0x10U) dx -= 256;
    if (flags & 0x20U) dy -= 256;

    /* Apply 2.5x sensitivity multiplier & dynamic acceleration */
    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;
    int scale = g_sensitivity_tenth;
    if (adx > 5 || ady > 5)   scale += 8;
    if (adx > 12 || ady > 12) scale += 12;
    dx = (dx * scale) / 10;
    dy = (dy * scale) / 10;

    g_raw_dx += dx;
    g_raw_dy -= dy; /* PS/2 +dy is up; screen +dy is down */
    if (g_pointer_lock) {
        g_x = g_lock_x;
        g_y = g_lock_y;
    } else {
        int nx = g_x + dx;
        int ny = g_y - dy;
        if (nx < 0) nx = 0;
        if (ny < 0) ny = 0;
        if (nx >= g_max_w) nx = g_max_w - 1;
        if (ny >= g_max_h) ny = g_max_h - 1;
        g_x = nx;
        g_y = ny;
    }

    bool new_l = (flags & 0x01U) != 0;
    bool new_r = (flags & 0x02U) != 0;
    if (new_l && !g_left_down)  g_left_pressed  = true;
    if (!new_l && g_left_down)  g_left_released = true;
    if (new_r && !g_right_down) g_right_pressed = true;
    g_left_down  = new_l;
    g_right_down = new_r;

    if (g_has_wheel) {
        int8_t w = (int8_t)(g_pkt[3] & 0x0FU);
        if (w & 0x08) w = (int8_t)(w | 0xF0);
        g_wheel_accum += w;
    }
}

static void mouse_irq_cb(int_frame_t *frame) {
    (void)frame;
    for (int i = 0; i < 16; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU || (st & 0x01U) == 0) break;
        if (st & 0x20U) {
            mouse_handle_byte(inb(0x60));
        } else {
            break;
        }
    }
}

void mouse_poll(void) {
    uint32_t irq = irq_save();
    for (int i = 0; i < 16; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU) break;
        if ((st & 0x21U) == 0x21U) {
            mouse_handle_byte(inb(0x60));
        } else {
            break;
        }
    }
    irq_restore(irq);
}

void mouse_init(int screen_w, int screen_h) {
    uint32_t irq = irq_save();
    mouse_set_bounds(screen_w, screen_h);
    g_idx = 0;
    g_last_byte_ms = 0;
    g_has_wheel = false;
    g_active = false;

    if (inb(0x64) == 0xFFU) {
        irq_restore(irq);
        return;
    }

    /* Flush stale controller bytes */
    for (int i = 0; i < 32; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU || (st & 0x01U) == 0) break;
        (void)inb(0x60);
    }

    /* Enable PS/2 Auxiliary port */
    i8042_wait_write();
    outb(0x64, 0xA8);

    /* Enable IRQ12 & AUX clock in Controller Command Byte */
    i8042_wait_write();
    outb(0x64, 0x20);
    uint8_t cfg = 0x47;
    if (i8042_wait_read()) cfg = inb(0x60);
    cfg |= 0x03U;  /* Enable IRQ1 + IRQ12 */
    cfg &= ~0x20U; /* Enable Aux Clock */
    i8042_wait_write();
    outb(0x64, 0x60);
    i8042_wait_write();
    outb(0x60, cfg);

    /* Reset/Defaults */
    bool ok_def = mouse_cmd_ack(0xF6);

    /* Non-destructive Synaptics Touchpad Identify Query (E8 00 x4, E9) */
    g_is_synaptics = false;
    g_syn_ver = 0;
    for (int s = 0; s < 4; s++) {
        mouse_cmd(0xE8);
        mouse_cmd(0x00);
    }
    if (mouse_cmd_ack(0xE9)) {
        uint8_t b0 = mouse_read_ack();
        uint8_t b1 = mouse_read_ack();
        uint8_t b2 = mouse_read_ack();
        if (b1 == 0x47U) {
            g_is_synaptics = true;
            g_syn_ver = (uint16_t)(((uint16_t)(b2 & 0x0FU) << 8) | b0);
        }
    }
    /* Restore standard 4 counts/mm resolution */
    mouse_cmd(0xE8);
    mouse_cmd(0x02);

    /* Probe IntelliMouse scroll wheel sequence */
    mouse_set_rate(200);
    mouse_set_rate(100);
    mouse_set_rate(80);
    mouse_write(0xF2);
    uint8_t ack = mouse_read_ack();
    if (ack == 0xFA) {
        uint8_t id = mouse_read_ack();
        if (id == 3 || id == 4) g_has_wheel = true;
    }
    mouse_set_rate(100);

    /* Enable streaming packets */
    bool ok_on = mouse_cmd_ack(0xF4);

    irq_register_handler(12, mouse_irq_cb);
    pic_clear_mask(2);
    pic_clear_mask(12);
    g_active = (ok_def || ok_on);
    irq_restore(irq);
}

void mouse_set_bounds(int screen_w, int screen_h) {
    if (screen_w > 0) g_max_w = screen_w;
    if (screen_h > 0) g_max_h = screen_h;
    g_x = g_max_w / 2;
    g_y = g_max_h / 2;
}

void mouse_set_pointer_lock(bool locked, int lock_x, int lock_y) {
    uint32_t irq = irq_save();
    g_pointer_lock = locked;
    if (locked) {
        if (lock_x < 0) lock_x = 0;
        if (lock_y < 0) lock_y = 0;
        if (lock_x >= g_max_w) lock_x = g_max_w - 1;
        if (lock_y >= g_max_h) lock_y = g_max_h - 1;
        g_lock_x = lock_x;
        g_lock_y = lock_y;
        g_x = lock_x;
        g_y = lock_y;
    }
    g_raw_dx = 0;
    g_raw_dy = 0;
    irq_restore(irq);
}

bool mouse_is_pointer_lock(void) {
    return g_pointer_lock;
}

void mouse_peek_state(mouse_state_t *out) {
    if (!out) return;
    uint32_t irq = irq_save();
    out->x             = g_x;
    out->y             = g_y;
    out->left_down     = g_left_down;
    out->right_down    = g_right_down;
    out->left_pressed  = g_left_pressed;
    out->left_released = g_left_released;
    out->right_pressed = g_right_pressed;
    out->wheel         = g_wheel_accum;
    out->dx            = g_raw_dx;
    out->dy            = g_raw_dy;
    out->locked        = g_pointer_lock;
    irq_restore(irq);
}

void mouse_get_state(mouse_state_t *out) {
    if (!out) return;
    uint32_t irq = irq_save();
    out->x             = g_x;
    out->y             = g_y;
    out->left_down     = g_left_down;
    out->right_down    = g_right_down;
    out->left_pressed  = g_left_pressed;
    out->left_released = g_left_released;
    out->right_pressed = g_right_pressed;
    out->wheel         = g_wheel_accum;
    out->dx            = g_raw_dx;
    out->dy            = g_raw_dy;
    out->locked        = g_pointer_lock;

    g_left_pressed  = false;
    g_left_released = false;
    g_right_pressed = false;
    g_wheel_accum   = 0;
    g_raw_dx        = 0;
    g_raw_dy        = 0;
    irq_restore(irq);
}

bool mouse_is_active(void) { return g_active; }

void mouse_shutdown(void) {
    uint32_t irq = irq_save();
    outb(0xA1, (uint8_t)(inb(0xA1) | 0x10U)); /* Mask IRQ12 */
    if (inb(0x64) != 0xFFU) {
        mouse_cmd(0xF5); /* Disable Data Reporting */
        for (int i = 0; i < 32; i++) {
            uint8_t st = inb(0x64);
            if (st == 0xFFU || (st & 0x01U) == 0) break;
            (void)inb(0x60);
        }
    }
    g_active = false;
    irq_restore(irq);
}
