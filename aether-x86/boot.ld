/*
 * Aether-x86 OS v2.0 - Bootloader Linker Script (exact 512-byte MBR at 0x7C00)
 */
ENTRY(_boot_start)
OUTPUT_FORMAT(elf32-i386)

SECTIONS
{
    . = 0x7C00;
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
