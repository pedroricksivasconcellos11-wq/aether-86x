/*
 * Aether-x86 OS - Stage-1 Legacy BIOS MBR Bootloader (Phase 10 High-Mem Edition)
 * Loads Stage-2 (vbe_setup.bin at LBA 2700..2703 -> 0x0000:0x8000), which
 * sets VBE mode, loads OTA cfg (LBA 2710), enables A20, and loads 768 KB kernel
 * (LBA 1..1536) into 0x00A00000 (10 MB physical RAM) via PM bounce copy.
 */

.code16
.section .text
.global _boot_start

.set KERNEL_LOAD_ADDR, 0x00A00000
.set STAGE2_LBA,       2700
.set MEMMAP_COUNT_ADDR, 0x04FC
.set MEMMAP_BUF_ADDR,   0x0500

_boot_start:
    cli
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $0x7C00, %sp
    sti

    movb %dl, boot_drive
    movb %dl, (0x04F8)
    movb $0, (0x04F9)

    /* Clear VGA 80x25 text mode */
    movw $0x0003, %ax
    int  $0x10

    movw $msg_banner, %si
    call bios_print

    /* Detect RAM via BIOS E820 */
    movw $MEMMAP_BUF_ADDR, %di
    xorl %ebx, %ebx
    xorl %ebp, %ebp
.e820_loop:
    movl $0x0000E820, %eax
    movl $24, %ecx
    movl $0x534D4150, %edx
    int  $0x15
    jc   .e820_done
    cmpl $0x534D4150, %eax
    jne  .e820_done
    addw $24, %di
    incl %ebp
    cmpl $32, %ebp
    jae  .e820_done
    testl %ebx, %ebx
    jnz  .e820_loop
.e820_done:
    movl %ebp, (MEMMAP_COUNT_ADDR)

    /* Load Stage-2 + VBE loader (LBA 2700..2703 -> 0x0000:0x8000) */
    movw $4, dap_count
    movw $0x0000, dap_segment
    movw $0x8000, dap_offset
    movl $STAGE2_LBA, dap_lba_low
    movw $3, %di
.s2_retry:
    movw $dap_packet, %si
    movb boot_drive, %dl
    movb $0x42, %ah
    int  $0x13
    jnc  .s2_ok
    xorw %ax, %ax
    movb boot_drive, %dl
    int  $0x13
    decw %di
    jnz  .s2_retry
    jmp  .disk_fail

.s2_ok:
    call 0x8000

    /* Ensure A20 is enabled before jumping to 0x00A00000 */
    movw $0x2401, %ax
    int  $0x15
    inb  $0x92, %al
    orb  $0x02, %al
    andb $0xFE, %al
    outb %al, $0x92

    /* Enter 32-bit Protected Mode */
    cli
    lgdt gdt_descriptor
    movl %cr0, %eax
    orl  $1, %eax
    movl %eax, %cr0
    ljmp $0x08, $pm_entry

.disk_fail:
    movw $msg_err, %si
    call bios_print
.hang:
    hlt
    jmp .hang

bios_print:
    movb $0x0E, %ah
.bp_loop:
    lodsb
    testb %al, %al
    jz    .bp_done
    int   $0x10
    jmp   .bp_loop
.bp_done:
    ret

.code32
pm_entry:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x003E0000, %esp
    movl $KERNEL_LOAD_ADDR, %eax
    jmp  *%eax

.align 4
dap_packet:
    .byte 0x10, 0x00
dap_count:
    .word 0
dap_offset:
    .word 0
dap_segment:
    .word 0
dap_lba_low:
    .long 0
dap_lba_high:
    .long 0

.align 8
gdt_start:
    .quad 0x0000000000000000
    .quad 0x00CF9A000000FFFF
    .quad 0x00CF92000000FFFF
gdt_end:

gdt_descriptor:
    .word gdt_end - gdt_start - 1
    .long gdt_start

boot_drive:
    .byte 0x80

msg_banner:
    .asciz "Aether-x86 C700 Boot"
msg_err:
    .asciz " ERR"

.org 446
partition_1:
    .byte 0x80
    .byte 0x00, 0x02, 0x00
    .byte 0x83
    .byte 0x01, 0x20, 0x00
    .long 1
    .long 4095                  /* Reserved for 768 KB kernel + 512 KB APKG + VBE + OTA */
partition_2:
    .byte 0x00
    .byte 0xFE, 0xFF, 0xFF
    .byte 0x0C                  /* FAT32 (LBA) */
    .byte 0xFE, 0xFF, 0xFF
    .long 4096                  /* Start LBA (2 MiB aligned) */
    .long 67584                 /* 33 MiB (66,496 data clusters >= 65,525 FAT32 min) */
.fill 32, 1, 0

.org 510
.word 0xAA55
