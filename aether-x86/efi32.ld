ENTRY(efi_main)
OUTPUT_FORMAT(elf32-i386)

SECTIONS
{
    . = 0x00401000;
    .text ALIGN(16) : { *(.text*) }
    .rodata ALIGN(16) : { *(.rodata*) }
    .data ALIGN(16) : { *(.data*) }
    .bss ALIGN(16) : {
        *(COMMON)
        *(.bss*)
    }
    /DISCARD/ : { *(.eh_frame*) *(.comment*) *(.note*) }
}
