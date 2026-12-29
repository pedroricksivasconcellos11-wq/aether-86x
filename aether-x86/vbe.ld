/*
 * Aether-x86 OS v3.0 - Linker Script for VBE Real-Mode Stage (0x8000)
 */
ENTRY(_vbe_start)
OUTPUT_FORMAT(elf32-i386)

SECTIONS
{
    . = 0x8000;
    .text : {
        *(.text*)
        *(.rodata*)
        *(.data*)
    }
    /DISCARD/ : {
        *(.eh_frame*)
        *(.comment*)
        *(.note*)
    }
}
