/*
 * Aether-x86 OS v2.0 - PS/2 Keyboard Driver Implementation
 * Supports Interrupt IRQ1 + Polled Fallback for maximum laptop BIOS compatibility.
 */
#include "keyboard.h"
#include "mouse.h"
#include "vga.h"
#include "idt.h"
#include "io.h"
#include "string.h"

#define KBD_BUF_SIZE 64

static volatile uint8_t g_buf[KBD_BUF_SIZE];
static volatile uint8_t g_head = 0;
static volatile uint8_t g_tail = 0;
static volatile bool g_ctrl_c_flag = false;

static bool g_shift = false;
static bool g_ctrl  = false;
static bool g_alt   = false;
static bool g_altgr = false;
static bool g_caps  = false;
static bool g_ext   = false;
static bool g_is_br = true; /* Default ABNT2 for Brazilian Compaq Presario C700 */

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
    uint8_t next = (uint8_t)((g_head + 1) % KBD_BUF_SIZE);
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
        /* Pause/Break prefix: ignore safely */
        return;
    }
    bool release = (sc & 0x80) != 0;
    uint8_t code = (uint8_t)(sc & 0x7F);

    if (g_ext) {
        g_ext = false;
        /* Ignore fake shift emitted by NumLock/PrintScreen sequences */
        if (code == 0x2A || code == 0x36) return;
        if (release) {
            if (code == 0x1D) g_ctrl = false;
            else if (code == 0x38) g_altgr = false;
            return;
        }
        switch (code) {
            case 0x1D: g_ctrl = true; break;
            case 0x38: g_altgr = true; break;
            case 0x48: kbd_push(KEY_UP); break;
            case 0x50: kbd_push(KEY_DOWN); break;
            case 0x4B: kbd_push(KEY_LEFT); break;
            case 0x4D: kbd_push(KEY_RIGHT); break;
            case 0x47: kbd_push(KEY_HOME); break;
            case 0x4F: kbd_push(KEY_END); break;
            case 0x53: kbd_push(KEY_DEL); break;
            case 0x49: kbd_push(KEY_PGUP); break;
            case 0x51: kbd_push(KEY_PGDN); break;
            case 0x35: kbd_push('/'); break;
            case 0x5B:
            case 0x5C: kbd_push(KEY_WIN); break;
            case 0x1C: kbd_push('\n'); break;
            default: break;
        }
        return;
    }

    /* Modifiers */
    if (code == 0x2A || code == 0x36) { g_shift = !release; return; }
    if (code == 0x1D) { g_ctrl = !release; return; }
    if (code == 0x38) { g_alt = !release; return; }
    if (code == 0x3A && !release) { g_caps = !g_caps; return; }

    /* ABNT2 '/' key (scancode 0x73) */
    if (g_is_br && code == 0x73 && !release) {
        kbd_push(g_shift ? '?' : '/');
        return;
    }

    if (release) return;

    if (code == 0x3B) { kbd_push(KEY_F1); return; }
    if (code == 0x3F) { kbd_push(KEY_F5); return; }

    /* Common ABNT2 AltGr shortcuts */
    if (g_altgr && !g_alt) {
        if (code == 0x10) { kbd_push('/'); return; }
        if (code == 0x11) { kbd_push('?'); return; }
    }

    const char *base = g_is_br ? g_map_br : g_map_us;
    const char *shft = g_is_br ? g_map_br_shift : g_map_us_shift;
    char ch = g_shift ? shft[code] : base[code];

    if (ch >= 'a' && ch <= 'z' && g_caps) ch = (char)(ch - 32);
    else if (ch >= 'A' && ch <= 'Z' && g_caps && g_shift) ch = (char)(ch + 32);

    if (g_ctrl && ch != 0) {
        if (ch == 'c' || ch == 'C') { kbd_push(KEY_CTRL_C); return; }
        if (ch == 'q' || ch == 'Q') { kbd_push(KEY_CTRL_Q); return; }
        if (ch == 's' || ch == 'S') { kbd_push(KEY_CTRL_S); return; }
        if (ch == 'l' || ch == 'L') { kbd_push(KEY_CTRL_L); return; }
    }

    if (ch != 0) kbd_push((uint8_t)ch);
}

static void kbd_irq_cb(int_frame_t *frame) {
    (void)frame;
    for (int i = 0; i < 16; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU || (st & 0x01U) == 0) break;
        uint8_t data = inb(0x60);
        if (st & 0x20U) mouse_handle_byte(data);
        else process_scancode(data);
    }
}

void kbd_poll_fallback(void) {
    uint32_t irq = irq_save();
    for (int i = 0; i < 8; i++) {
        uint8_t st = inb(0x64);
        if (st == 0xFFU || (st & 0x01U) == 0) break;
        uint8_t data = inb(0x60);
        if (st & 0x20U) mouse_handle_byte(data);
        else process_scancode(data);
    }
    irq_restore(irq);
}

void kbd_init(void) {
    uint32_t irq = irq_save();
    g_shift = g_ctrl = g_alt = g_altgr = g_ext = false;
    g_head = g_tail = 0;
    if (inb(0x64) != 0xFFU) {
        /* Flush any stale bytes in PS/2 controller */
        int tries = 64;
        while (tries-- > 0) {
            uint8_t st = inb(0x64);
            if (st == 0xFFU || (st & 0x01U) == 0) break;
            (void)inb(0x60);
        }
        irq_register_handler(1, kbd_irq_cb);
        pic_clear_mask(1);
    }
    irq_restore(irq);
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
    g_tail = (uint8_t)((g_tail + 1) % KBD_BUF_SIZE);
    irq_restore(irq);
    return key;
}

uint8_t kbd_getc(void) {
    vga_flush_gfx();
    while (!kbd_has_key()) {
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
