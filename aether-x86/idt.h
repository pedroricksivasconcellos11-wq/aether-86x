/*
 * Aether-x86 OS v2.0 - IDT & 8259 PIC Interrupt Controller
 */
#ifndef AETHER_IDT_H
#define AETHER_IDT_H

#include "types.h"

typedef struct PACKED {
    uint32_t ds;
    uint32_t edi, esi, ebp, esp, ebx, edx, ecx, eax;
    uint32_t int_no, err_code;
    uint32_t eip, cs, eflags, useresp, ss;
} int_frame_t;

typedef void (*irq_callback_t)(int_frame_t *frame);

void idt_init(void);
void irq_register_handler(uint8_t irq, irq_callback_t handler);
void pic_clear_mask(uint8_t irq);

#endif
