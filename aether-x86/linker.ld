/*
 * Aether-x86 OS - Phase 10 Kernel Linker Script (loaded at 0x00A00000 = 10 MB)
 * Moved above 1 MB to eliminate the 0x000A0000 (640 KB) VGA/EBDA wall and
 * double kernel.bin capacity from 384 KB to 768 KB (with 1.25 MB+ .bss room).
 */
ENTRY(_start)
OUTPUT_FORMAT(elf32-i386)

PHDRS
{
    text PT_LOAD FLAGS(5); /* PF_R | PF_X */
    data PT_LOAD FLAGS(6); /* PF_R | PF_W */
}

SECTIONS
{
    . = 0x00A00000;

    .entry ALIGN(16) : {
        KEEP(*(.entry))
    } :text

    .text ALIGN(16) : {
        *(.text*)
    } :text

    .rodata ALIGN(16) : {
        *(.rodata*)
    } :text

    .data ALIGN(16) : {
        *(.data*)
    } :data

    .bss ALIGN(16) : {
        __bss_start = .;
        *(COMMON)
        *(.bss*)
        . = ALIGN(16);
        __bss_end = .;
    } :data

    __kernel_end = .;

    /DISCARD/ : {
        *(.eh_frame*)
        *(.comment*)
        *(.note*)
    }
}
