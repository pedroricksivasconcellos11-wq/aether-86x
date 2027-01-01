/*
 * Aether-x86 OS v2.0 - PS/2 Keyboard Driver Implementation
 * Supports Interrupt IRQ1 + Polled Fallback for maximum laptop BIOS compatibility.
 */
#include "keyboard.h"
#include "mouse.h"
#include "vga.h"
#include "idt.h"
#include "io.h"
#include "timer.h"
#include "string.h"

#define KBD_BUF_SIZE 128

static volatile uint8_t  g_buf[KBD_BUF_SIZE];
static volatile uint8_t  g_head = 0;
static volatile uint8_t  g_tail = 0;
static volatile bool     g_ctrl_c_flag = false;
static volatile uint32_t g_kbd_events = 0;

static bool g_shift = false;
static bool g_ctrl  = false;
static bool g_alt   = false;
static bool g_altgr = false;
static bool g_caps  = false;
static bool g_ext   = false;
static bool g_is_br = true; /* Default ABNT2 for Brazilian Compaq Presario C700 */
static int  g_repeat_preset = 2; /* 0=Normal, 1=Rapido, 2=Turbo (175ms / 50Hz) */

static volatile uint8_t  g_held_code = 0;
static volatile uint8_t  g_held_key  = KEY_NONE;
static volatile uint32_t g_held_next_ms = 0;
static volatile bool     g_held_soft_active = false;

static void kbd_repeat_params(uint32_t *delay_ms, uint32_t *rate_ms) {
    if (g_repeat_preset >= 2) {
        *delay_ms = 175U;
        *rate_ms  = 20U;
    } else if (g_repeat_preset == 1) {
        *delay_ms = 225U;
        *rate_ms  = 30U;
    } else {
        *delay_ms = 380U;
        *rate_ms  = 50U;
    }
}

static bool kbd_key_repeatable(uint8_t key) {
    if (key >= 0x20U && key < 0x7FU) return true;
    if (key == '\b' || key == KEY_DEL ||
        key == KEY_UP || key == KEY_DOWN || key == KEY_LEFT || key == KEY_RIGHT ||
        key == KEY_HOME || key == KEY_END || key == KEY_PGUP || key == KEY_PGDN) {
        return true;
    }
    return false;
}

static void kbd_clear_held(void) {
    g_held_code = 0U;
    g_held_key = KEY_NONE;
    g_held_soft_active = false;
}

static void kbd_push(uint8_t key);

static void kbd_emit_ps2_make(uint8_t full_code, uint8_t key) {
    if (key == KEY_NONE) return;
    if (full_code == g_held_code) {
        if (g_held_soft_active) return;
        kbd_push(key);
        uint32_t delay_ms, rate_ms;
        kbd_repeat_params(&delay_ms, &rate_ms);
        g_held_next_ms = timer_get_ms() + rate_ms;
        return;
    }
    kbd_push(key);
    if (kbd_key_repeatable(key) && !g_ctrl && !g_alt) {
        uint32_t delay_ms, rate_ms;
        kbd_repeat_params(&delay_ms, &rate_ms);
        g_held_code = full_code;
        g_held_key  = key;
        g_held_soft_active = false;
        g_held_next_ms = timer_get_ms() + delay_ms;
    } else {
        kbd_clear_held();
    }
}

static const char g_map_us[128] = {
    0, 27,'1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,'\\','z','x','c','v','b','n','m',',','.','/',0,
    '*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,0,
    '7','8','9','-','4','5','6','+','1','2','3','0','.',0,0,0,0,0
};

static const char g_map_us_shift[128] = {
    0, 27,'!','@','#','$','%','^','&','*','(',')','_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',
    0,'|','Z','X','C','V','B','N','M','<','>','?',0,
    '*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,0,
    '7','8','9','-','4','5','6','+','1','2','3','0','.',0,0,0,0,0
};

static const char g_map_br[128] = {
    0, 27,'1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','\'','[','\n',
    0,'a','s','d','f','g','h','j','k','l','c','~','\'',
    0,']','z','x','c','v','b','n','m',',','.',';',0,
    '*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,0,
    '7','8','9','-','4','5','6','+','1','2','3','0','.',0,0,'\\',0,0
};

static const char g_map_br_shift[128] = {
    0, 27,'!','@','#','$','%','^','&','*','(',')','_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','`','{','\n',
    0,'A','S','D','F','G','H','J','K','L','C','^','"',
    0,'}','Z','X','C','V','B','N','M','<','>',':',0,
    '*',0,' ',0,0,0,0,0,0,0,0,0,0,0,0,0,
    '7','8','9','-','4','5','6','+','1','2','3','0','.',0,0,'|',0,0
};

static void kbd_push(uint8_t key) {
    if (key == KEY_NONE) return;
    if (key == KEY_CTRL_C) g_ctrl_c_flag = true;
    g_kbd_events++;
    uint8_t next = (uint8_t)((g_head + 1U) % KBD_BUF_SIZE);
    if (next != g_tail) {
        g_buf[g_head] = key;
        g_head = next;
    }
}

static void process_scancode(uint8_t sc) {
    if (sc == 0xE0) {
        g_ext = true;
        return;
    }
    if (sc == 0xE1) {
        return;
    }
    bool release = (sc & 0x80) != 0;
    uint8_t code = (uint8_t)(sc & 0x7F);

    if (g_ext) {
        g_ext = false;
        uint8_t full = (uint8_t)(code | 0x80U);
        if (code == 0x2A || code == 0x36) return;
        if (release) {
            if (code == 0x1D) g_ctrl = false;
            else if (code == 0x38) g_altgr = false;
            if (g_held_code == full) kbd_clear_held();
            return;
        }
        switch (code) {
            case 0x1D: g_ctrl = true; break;
            case 0x38: g_altgr = true; break;
            case 0x48: kbd_emit_ps2_make(full, KEY_UP); break;
            case 0x50: kbd_emit_ps2_make(full, KEY_DOWN); break;
            case 0x4B: kbd_emit_ps2_make(full, KEY_LEFT); break;
            case 0x4D: kbd_emit_ps2_make(full, KEY_RIGHT); break;
            case 0x47: kbd_emit_ps2_make(full, KEY_HOME); break;
            case 0x4F: kbd_emit_ps2_make(full, KEY_END); break;
            case 0x53: kbd_emit_ps2_make(full, KEY_DEL); break;
            case 0x49: kbd_emit_ps2_make(full, KEY_PGUP); break;
            case 0x51: kbd_emit_ps2_make(full, KEY_PGDN); break;
            case 0x35: kbd_emit_ps2_make(full, '/'); break;
            case 0x5B:
            case 0x5C: kbd_clear_held(); kbd_push(KEY_WIN); break;
            case 0x1C: kbd_clear_held(); kbd_push('\n'); break;
            default: break;
        }
        return;
    }

    if (code == 0x2A || code == 0x36) { g_shift = !release; if (release) kbd_clear_held(); return; }
    if (code == 0x1D) { g_ctrl = !release; kbd_clear_held(); return; }
    if (code == 0x38) { g_alt = !release; kbd_clear_held(); return; }
    if (code == 0x3A && !release) { g_caps = !g_caps; return; }

    if (release) {
        if (g_held_code == code) kbd_clear_held();
        return;
    }

    if (g_is_br && code == 0x73) {
        kbd_emit_ps2_make(code, (uint8_t)(g_shift ? '?' : '/'));
        return;
    }

    if (code == 0x3B) { kbd_clear_held(); kbd_push(KEY_F1); return; }
    if (code == 0x3F) { kbd_clear_held(); kbd_push(KEY_F5); return; }

    if (g_altgr && !g_alt) {
        if (code == 0x10) { kbd_emit_ps2_make(code, '/'); return; }
        if (code == 0x11) { kbd_emit_ps2_make(code, '?'); return; }
    }

    const char *base = g_is_br ? g_map_br : g_map_us;
    const char *shft = g_is_br ? g_map_br_shift : g_map_us_shift;
    char ch = g_shift ? shft[code] : base[code];

    if (ch >= 'a' && ch <= 'z' && g_caps) ch = (char)(ch - 32);
    else if (ch >= 'A' && ch <= 'Z' && g_caps && g_shift) ch = (char)(ch + 32);

    if (g_ctrl && ch != 0) {
        kbd_clear_held();
        if (ch == 'c' || ch == 'C') { kbd_push(KEY_CTRL_C); return; }
        if (ch == 'q' || ch == 'Q') { kbd_push(KEY_CTRL_Q); return; }
        if (ch == 's' || ch == 'S') { kbd_push(KEY_CTRL_S); return; }
        if (ch == 'l' || ch == 'L') { kbd_push(KEY_CTRL_L); return; }
    }

    if (ch != 0) kbd_emit_ps2_make(code, (uint8_t)ch);
}

static bool ps2_wait_ibf_clear(void) {
    for (int i = 0; i < 20000; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU) return false;
        if ((st & 0x02U) == 0U) return true;
        io_wait();
    }
    return false;
}

static bool ps2_kbd_send_ack(uint8_t byte) {
    if (!ps2_wait_ibf_clear()) return false;
    outb(0x60, byte);
    for (int i = 0; i < 25000; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU) return false;
        if (st & 0x01U) {
            uint8_t d = inb(0x60);
            if (st & 0x20U) { mouse_handle_byte(d); continue; }
            if (d == 0xFAU) return true;
            if (d == 0xFEU) return false;
        }
        io_wait();
    }
    return false;
}

static void ps2_apply_typematic(int preset) {
    if (inb(0x64) == 0xFFU) return;
    /* PS/2 0xF3 parameter: bits 6:5=delay (00=250ms,01=500ms), bits 4:0=rate (00=30Hz,03=24Hz,08=15Hz) */
    uint8_t val = (preset >= 2) ? 0x00U : (preset == 1 ? 0x03U : 0x28U);
    if (ps2_kbd_send_ack(0xF3U)) {
        (void)ps2_kbd_send_ack(val);
    }
    (void)ps2_kbd_send_ack(0xF4U); /* Ensure keyboard scanning is enabled */
}

static void kbd_irq_cb(int_frame_t *frame) {
    (void)frame;
    for (int i = 0; i < 64; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU || (st & 0x01U) == 0) break;
        uint8_t data = inb(0x60);
        if (st & 0x20U) mouse_handle_byte(data);
        else process_scancode(data);
    }
}

static void kbd_tick_repeat(void) {
    if (g_held_code == 0U || g_held_key == KEY_NONE) return;
    uint32_t now = timer_get_ms();
    if ((int32_t)(now - g_held_next_ms) >= 0) {
        uint32_t delay_ms, rate_ms;
        kbd_repeat_params(&delay_ms, &rate_ms);
        g_held_soft_active = true;
        kbd_push(g_held_key);
        g_held_next_ms = now + rate_ms;
    }
}

void kbd_poll_fallback(void) {
    uint32_t irq = irq_save();
    for (int i = 0; i < 64; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU || (st & 0x01U) == 0) break;
        uint8_t data = inb(0x60);
        if (st & 0x20U) mouse_handle_byte(data);
        else process_scancode(data);
    }
    kbd_tick_repeat();
    irq_restore(irq);
}

void kbd_init(void) {
    uint32_t irq = irq_save();
    g_shift = g_ctrl = g_alt = g_altgr = g_ext = false;
    g_head = g_tail = 0;
    g_kbd_events = 0;
    kbd_clear_held();
    if (inb(0x64) != 0xFFU) {
        int tries = 64;
        while (tries-- > 0) {
            uint8_t st = inb(0x64);
            if (st == 0xFFU || (st & 0x01U) == 0) break;
            (void)inb(0x60);
        }
        ps2_apply_typematic(g_repeat_preset);
        irq_register_handler(1, kbd_irq_cb);
        pic_clear_mask(1);
    }
    irq_restore(irq);
}

void kbd_refresh_typematic(void) {
    uint32_t irq = irq_save();
    ps2_apply_typematic(g_repeat_preset);
    irq_restore(irq);
}

bool kbd_is_key_held(void) {
    return (g_held_code != 0U && g_held_key != KEY_NONE);
}

bool kbd_has_key(void) {
    uint32_t irq = irq_save();
    bool has = (g_head != g_tail);
    irq_restore(irq);
    return has;
}

uint8_t kbd_getc_nonblock(void) {
    uint32_t irq = irq_save();
    if (g_head == g_tail) {
        irq_restore(irq);
        return KEY_NONE;
    }
    uint8_t key = g_buf[g_tail];
    g_tail = (uint8_t)((g_tail + 1U) % KBD_BUF_SIZE);
    irq_restore(irq);
    return key;
}

#include "usb_net.h"

void kbd_inject_key(uint8_t key) {
    uint32_t irq = irq_save();
    kbd_push(key);
    irq_restore(irq);
}

uint8_t kbd_getc(void) {
    vga_flush_gfx();
    while (!kbd_has_key()) {
        kbd_poll_fallback();
        usb_hid_poll();
        if (kbd_has_key()) break;
        cpu_hlt();
    }
    return kbd_getc_nonblock();
}

bool kbd_check_ctrl_c(void) {
    if (g_ctrl_c_flag) {
        g_ctrl_c_flag = false;
        return true;
    }
    return false;
}

void kbd_set_keymap(const char *name) {
    if (k_strcasecmp(name, "br") == 0 || k_strcasecmp(name, "abnt2") == 0) {
        g_is_br = true;
    } else if (k_strcasecmp(name, "us") == 0) {
        g_is_br = false;
    }
}

const char *kbd_get_keymap(void) {
    return g_is_br ? "ABNT2 (BR)" : "US (INTL)";
}

void kbd_set_repeat_preset(int level) {
    if (level < 0) level = 0;
    if (level > 2) level = 2;
    g_repeat_preset = level;
    uint32_t irq = irq_save();
    ps2_apply_typematic(g_repeat_preset);
    irq_restore(irq);
}

int kbd_get_repeat_preset(void) {
    return g_repeat_preset;
}

const char *kbd_get_repeat_name(void) {
    if (g_repeat_preset == 2) return "Turbo (175ms / 50Hz)";
    if (g_repeat_preset == 1) return "Rapido (225ms / 33Hz)";
    return "Normal (380ms / 20Hz)";
}

uint32_t kbd_get_event_count(void) {
    return g_kbd_events;
}
