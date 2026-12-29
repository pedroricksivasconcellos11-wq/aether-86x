/* Linker script for standalone .AEX programs loaded dynamically at 0x10000000 */
OUTPUT_FORMAT(elf32-i386)
ENTRY(g_aex_hdr)

PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x10000000;

    .aex_hdr : {
        KEEP(*(.aex_hdr))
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
        *(COMMON)
        *(.bss*)
        . = ALIGN(16);
    } :data

    /DISCARD/ : {
        *(.eh_frame*)
        *(.comment*)
        *(.note*)
    }
}
