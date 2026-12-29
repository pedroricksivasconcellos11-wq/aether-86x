/*
 * Aether-x86 OS v3.11 - Kernel Linker Script (loaded at 0x00010000)
 * Separates RX (.entry/.text/.rodata) and RW (.data/.bss) program headers
 * to eliminate RWX LOAD segment linker warnings.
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
    . = 0x00010000;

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
