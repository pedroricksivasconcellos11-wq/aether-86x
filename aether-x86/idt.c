/*
 * Aether-x86 OS v2.0 - IDT & 8259 PIC Implementation
 */
#include "idt.h"
#include "io.h"
#include "vga.h"
#include "sched.h"
#include "string.h"

typedef struct PACKED {
    uint16_t base_lo;
    uint16_t sel;
    uint8_t  always0;
    uint8_t  flags;
    uint16_t base_hi;
} idt_entry_t;

typedef struct PACKED {
    uint16_t limit;
    uint32_t base;
} idt_ptr_t;

static idt_entry_t g_idt[256];
static idt_ptr_t   g_idtp;
static irq_callback_t g_irq_handlers[16];
static volatile uint32_t g_fault_count = 0;

extern void idt_load(uint32_t ptr);

extern void isr0(void);  extern void isr1(void);  extern void isr2(void);  extern void isr3(void);
extern void isr4(void);  extern void isr5(void);  extern void isr6(void);  extern void isr7(void);
extern void isr8(void);  extern void isr9(void);  extern void isr10(void); extern void isr11(void);
extern void isr12(void); extern void isr13(void); extern void isr14(void); extern void isr15(void);
extern void isr16(void); extern void isr17(void); extern void isr18(void); extern void isr19(void);
extern void isr20(void); extern void isr21(void); extern void isr22(void); extern void isr23(void);
extern void isr24(void); extern void isr25(void); extern void isr26(void); extern void isr27(void);
extern void isr28(void); extern void isr29(void); extern void isr30(void); extern void isr31(void);

extern void irq0(void);  extern void irq1(void);  extern void irq2(void);  extern void irq3(void);
extern void irq4(void);  extern void irq5(void);  extern void irq6(void);  extern void irq7(void);
extern void irq8(void);  extern void irq9(void);  extern void irq10(void); extern void irq11(void);
extern void irq12(void); extern void irq13(void); extern void irq14(void); extern void irq15(void);
extern void isr128(void);

static const char *g_exc_names[32] = {
    "Divisao por zero", "Debug", "NMI", "Breakpoint",
    "Overflow", "Bound Range", "Opcode invalido", "Device Not Available",
    "Double Fault", "Coprocessor Overrun", "Invalid TSS", "Segment Not Present",
    "Stack Fault", "General Protection Fault", "Page Fault", "Reserved",
    "x87 FPU Error", "Alignment Check", "Machine Check", "SIMD Exception",
    "Virtualization", "Control Protection", "Reserved", "Reserved",
    "Reserved", "Reserved", "Reserved", "Reserved",
    "Hypervisor", "VMM Comm", "Security", "Reserved"
};

static void idt_set_gate(uint8_t num, uint32_t base, uint16_t sel, uint8_t flags) {
    g_idt[num].base_lo = (uint16_t)(base & 0xFFFF);
    g_idt[num].base_hi = (uint16_t)((base >> 16) & 0xFFFF);
    g_idt[num].sel     = sel;
    g_idt[num].always0 = 0;
    g_idt[num].flags   = flags;
}

static void pic_remap(void) {
    /* Start initialization (ICW1) */
    outb(0x20, 0x11); io_wait();
    outb(0xA0, 0x11); io_wait();
    /* Vector offsets (ICW2): master = 0x20 (32), slave = 0x28 (40) */
    outb(0x21, 0x20); io_wait();
    outb(0xA1, 0x28); io_wait();
    /* Cascade (ICW3) */
    outb(0x21, 0x04); io_wait();
    outb(0xA1, 0x02); io_wait();
    /* 8086 mode (ICW4) */
    outb(0x21, 0x01); io_wait();
    outb(0xA1, 0x01); io_wait();
    /* Mask all IRQs except cascade IRQ2 initially */
    outb(0x21, 0xFB);
    outb(0xA1, 0xFF);
}

void pic_clear_mask(uint8_t irq) {
    uint16_t port = (irq < 8) ? 0x21 : 0xA1;
    if (irq >= 8) irq = (uint8_t)(irq - 8);
    uint8_t val = (uint8_t)(inb(port) & ~(1U << irq));
    outb(port, val);
}

void irq_register_handler(uint8_t irq, irq_callback_t handler) {
    if (irq < 16) g_irq_handlers[irq] = handler;
}

static void panic_reboot(void) {
    cpu_cli();
    for (int i = 0; i < 65536; i++) {
        if ((inb(0x64) & 0x02U) == 0) break;
    }
    outb(0x64, 0xFE);
    for (;;) cpu_hlt();
}

void isr_exception_handler(int_frame_t *frame) {
    g_fault_count++;
    uint32_t cr0 = cpu_read_cr0();
    uint32_t cr2 = cpu_read_cr2();
    uint32_t cr3 = cpu_read_cr3();

    vga_set_color(VGA_WHITE, VGA_RED);
    vga_puts("\n[FALHA CPU] Excecao #");
    vga_print_dec(frame->int_no);
    vga_puts(" - ");
    if (frame->int_no < 32) vga_puts(g_exc_names[frame->int_no]);
    vga_puts(" (total="); vga_print_dec(g_fault_count);
    vga_puts(", tarefa="); vga_puts(sched_current_name()); vga_puts(")\n");

    vga_puts("EIP=0x"); vga_print_hex(frame->eip, 8);
    vga_puts(" CS=0x"); vga_print_hex(frame->cs, 4);
    vga_puts(" EFLAGS=0x"); vga_print_hex(frame->eflags, 8);
    vga_puts(" ERR=0x"); vga_print_hex(frame->err_code, 8); vga_putc('\n');

    vga_puts("EAX=0x"); vga_print_hex(frame->eax, 8);
    vga_puts(" EBX=0x"); vga_print_hex(frame->ebx, 8);
    vga_puts(" ECX=0x"); vga_print_hex(frame->ecx, 8);
    vga_puts(" EDX=0x"); vga_print_hex(frame->edx, 8); vga_putc('\n');

    vga_puts("ESI=0x"); vga_print_hex(frame->esi, 8);
    vga_puts(" EDI=0x"); vga_print_hex(frame->edi, 8);
    vga_puts(" EBP=0x"); vga_print_hex(frame->ebp, 8);
    vga_puts(" ESP=0x"); vga_print_hex(frame->esp, 8); vga_putc('\n');

    vga_puts("CR0=0x"); vga_print_hex(cr0, 8);
    vga_puts(" CR2=0x"); vga_print_hex(cr2, 8);
    vga_puts(" CR3=0x"); vga_print_hex(cr3, 8); vga_putc('\n');

    if (frame->int_no == 14) {
        uint32_t e = frame->err_code;
        vga_puts("PageFault: ");
        vga_puts((e & 1U) ? "protecao " : "pagina-ausente ");
        vga_puts((e & 2U) ? "escrita " : "leitura ");
        vga_puts((e & 4U) ? "user " : "kernel ");
        if (e & 8U)  vga_puts("rsvd ");
        if (e & 16U) vga_puts("exec ");
        vga_putc('\n');
    }

    vga_puts("\nPressione [R] para reiniciar com seguranca.\n");
    vga_flush_gfx();

    cpu_cli();
    for (;;) {
        if (inb(0x64) & 0x01U) {
            uint8_t sc = inb(0x60);
            if (sc == 0x13) panic_reboot(); /* 'R' scancode */
        }
        io_wait();
    }
}

void irq_handler(int_frame_t *frame) {
    uint32_t vec = frame->int_no;
    if (vec >= 32 && vec <= 47) {
        uint8_t irq = (uint8_t)(vec - 32);
        if (g_irq_handlers[irq]) {
            g_irq_handlers[irq](frame);
        }
        if (irq >= 8) outb(0xA0, 0x20);
        outb(0x20, 0x20);
    }
}

void idt_init(void) {
    memset(g_idt, 0, sizeof(g_idt));
    memset(g_irq_handlers, 0, sizeof(g_irq_handlers));

    pic_remap();

    void (*isrs[32])(void) = {
        isr0, isr1, isr2, isr3, isr4, isr5, isr6, isr7,
        isr8, isr9, isr10, isr11, isr12, isr13, isr14, isr15,
        isr16, isr17, isr18, isr19, isr20, isr21, isr22, isr23,
        isr24, isr25, isr26, isr27, isr28, isr29, isr30, isr31
    };
    for (int i = 0; i < 32; i++) {
        idt_set_gate((uint8_t)i, (uint32_t)isrs[i], 0x08, 0x8E);
    }

    void (*irqs[16])(void) = {
        irq0, irq1, irq2, irq3, irq4, irq5, irq6, irq7,
        irq8, irq9, irq10, irq11, irq12, irq13, irq14, irq15
    };
    for (int i = 0; i < 16; i++) {
        idt_set_gate((uint8_t)(32 + i), (uint32_t)irqs[i], 0x08, 0x8E);
    }

    /* Phase 8: int 0x80 hardware syscall gate */
    idt_set_gate(0x80, (uint32_t)isr128, 0x08, 0x8E);

    g_idtp.limit = (uint16_t)(sizeof(g_idt) - 1);
    g_idtp.base  = (uint32_t)&g_idt[0];
    idt_load((uint32_t)&g_idtp);
}
