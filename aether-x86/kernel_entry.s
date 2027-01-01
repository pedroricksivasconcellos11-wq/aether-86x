/*
 * Aether-x86 OS v3.5 - Kernel Entry & Persistent BIOS OTA Trampoline
 * Zeroes .bss cleanly, sets safe 32-bit stack, and enters kmain().
 *
 * ota_trampoline (copied to 0x00009000):
 *   esi = OTA_STAGING_ADDR (0x00100000)
 *   ecx = kernel byte length (<= 393216)
 *   edx = 1 to persist kernel (LBA 1..N) + apkg (LBA 800..N) + OTA cfg (LBA 1910), 0 for RAM-only
 *   ebx = OTA_APKG_STAGING_ADDR (0x00180000) or 0 to skip APKG
 *   edi = apkg byte length (<= 524288)
 *   Reads BIOS boot_drive from 0x04F8.
 *   Writes result byte to 0x04F9:
 *     0 = RAM-only / not attempted
 *     1 = Kernel + APKG saved & verified on USB/HDD
 *     2 = Aborted write (MBR signature mismatch - protects other OS disks!)
 *     3 = BIOS INT 13h kernel write/verify error (e.g. write-protected USB)
 *     4 = Kernel OK, BIOS INT 13h APKG write/verify error (LBA 800)
 */

.code32
.section .entry, "ax", @progbits
.global _start
.extern kmain
.extern __bss_start
.extern __bss_end

_start:
    cli
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x003E0000, %esp
    xorl %ebp, %ebp

    movl $__bss_start, %edi
    movl $__bss_end, %ecx
    subl %edi, %ecx
    xorb %al, %al
    cld
    rep stosb

    /* Load APKG external app bundle (LBA 800 -> 0x00880000) via BIOS INT 13h only on BIOS boot.
     * UEFI sets BOOT_DRIVE_P (0x04F8) = 0xFE and preloads \AETHER\APKG.BIN directly to 0x00880000. */
    cmpb $0xFE, (BOOT_DRIVE_P)
    je .skip_bios_apkg
    movl $apkg_boot_start, %esi
    movl $TRAMP_BASE, %edi
    movl $(apkg_boot_end - apkg_boot_start), %ecx
    cld
    rep movsb
    movl $TRAMP_BASE, %eax
    call *%eax
.skip_bios_apkg:

    call kmain

.halt_forever:
    cli
    hlt
    jmp .halt_forever

/* -------------------------------------------------------------------------- */
/* Boot-time BIOS APKG bundle loader (copied & executed at 0x00009000)        */
/* Reads LBA 800+ if magic == "APKG" into 0x00880000 (max 512 KB)             */
/* -------------------------------------------------------------------------- */
.set APKG_BOOT_LBA_NUM, 1600
.set APKG_BOOT_DST,     0x00880000
#define AADDR(sym) (TRAMP_BASE + ((sym) - apkg_boot_start))

.code32
apkg_boot_start:
    cli
    popl %eax
    movl %eax, (AADDR(a_ret_addr))
    movl %esp, (AADDR(a_saved_esp))
    sgdt (AADDR(a_orig_gdt))
    lgdt (AADDR(a_gdt_desc))
    ljmp $0x08, $AADDR(.a_cs_ok)
.a_cs_ok:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss

    /* Clear APKG header magic at staging address */
    movl $0, (APKG_BOOT_DST)
    movb (BOOT_DRIVE_P), %al
    movb %al, (AADDR(a_drive))

    /* Read header sector LBA 800 -> BOUNCE_BUF */
    movw $1, (AADDR(a_dap_cnt))
    movw $BOUNCE_BUF, (AADDR(a_dap_off))
    movw $0, (AADDR(a_dap_seg))
    movl $APKG_BOOT_LBA_NUM, (AADDR(a_dap_lba))
    movl $AADDR(.a_after_hdr), (AADDR(a_ret_pm32))
    jmp .a_do_int13

.a_after_hdr:
    cmpb $0, (AADDR(a_int13_err))
    jne .a_done
    cmpl $0x474B5041, (BOUNCE_BUF)   /* "APKG" */
    jne .a_done

    movl (BOUNCE_BUF + 8), %eax      /* total_bytes */
    cmpl $64, %eax
    jb .a_done
    cmpl $524288, %eax
    jbe .a_len_ok
    movl $524288, %eax
.a_len_ok:
    addl $511, %eax
    shrl $9, %eax
    cmpl $1024, %eax
    jbe .a_secs_ok
    movl $1024, %eax
.a_secs_ok:
    movl %eax, (AADDR(a_total_secs))
    movl $0, (AADDR(a_cur_sec))

.a_read_loop:
    movl (AADDR(a_cur_sec)), %eax
    movl (AADDR(a_total_secs)), %ebx
    cmpl %ebx, %eax
    jae .a_done

    subl %eax, %ebx
    cmpl $8, %ebx
    jbe .a_cnt_ok
    movl $8, %ebx
.a_cnt_ok:
    movl %ebx, (AADDR(a_chunk_secs))

    movw %bx, (AADDR(a_dap_cnt))
    movw $BOUNCE_BUF, (AADDR(a_dap_off))
    movw $0, (AADDR(a_dap_seg))
    addl $APKG_BOOT_LBA_NUM, %eax
    movl %eax, (AADDR(a_dap_lba))
    movl $AADDR(.a_after_chunk), (AADDR(a_ret_pm32))
    jmp .a_do_int13

.a_after_chunk:
    cmpb $0, (AADDR(a_int13_err))
    je .a_copy_chunk
    movl $0, (APKG_BOOT_DST)
    jmp .a_done

.a_copy_chunk:
    movl $BOUNCE_BUF, %esi
    movl (AADDR(a_cur_sec)), %eax
    shll $9, %eax
    addl $APKG_BOOT_DST, %eax
    movl %eax, %edi
    movl (AADDR(a_chunk_secs)), %ecx
    shll $7, %ecx
    cld
    rep movsl

    movl (AADDR(a_chunk_secs)), %eax
    addl %eax, (AADDR(a_cur_sec))
    jmp .a_read_loop

.a_done:
    cli
    lgdt (AADDR(a_orig_gdt))
    ljmp $0x08, $AADDR(.a_done_cs)
.a_done_cs:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl (AADDR(a_saved_esp)), %esp
    movl (AADDR(a_ret_addr)), %eax
    jmp *%eax

.a_do_int13:
    cli
    lidt (AADDR(a_rm_idt_desc))
    ljmp $0x18, $AADDR(.a_pm16)

.code16
.a_pm16:
    movw $0x20, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl %cr0, %eax
    andl $0x7FFFFFFE, %eax
    movl %eax, %cr0
    ljmp $0x0000, $AADDR(.a_rm16)

.a_rm16:
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $RM_STACK, %sp
    sti

    movw $3, %di
.a_retry:
    movw $AADDR(a_dap), %si
    movb (AADDR(a_drive)), %dl
    movb $0x42, %ah
    xorb %al, %al
    clc
    int  $0x13
    jnc  .a_ok
    xorw %ax, %ax
    movb (AADDR(a_drive)), %dl
    int  $0x13
    decw %di
    jnz  .a_retry
    movb $1, (AADDR(a_int13_err))
    jmp  .a_back_pm32

.a_ok:
    movb $0, (AADDR(a_int13_err))

.a_back_pm32:
    cli
    lgdtl (AADDR(a_gdt_desc))
    movl %cr0, %eax
    orl  $1, %eax
    movl %eax, %cr0
    ljmp $0x08, $AADDR(.a_pm32_reenter)

.code32
.a_pm32_reenter:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl (AADDR(a_saved_esp)), %esp
    movl (AADDR(a_ret_pm32)), %eax
    jmp *%eax

.align 8
a_gdt:
    .quad 0x0000000000000000
    .quad 0x00CF9A000000FFFF
    .quad 0x00CF92000000FFFF
    .quad 0x00009A000000FFFF
    .quad 0x000092000000FFFF
a_gdt_end:

a_gdt_desc:
    .word a_gdt_end - a_gdt - 1
    .long AADDR(a_gdt)

a_orig_gdt:
    .word 0
    .long 0

a_rm_idt_desc:
    .word 0x03FF
    .long 0x00000000

.align 4
a_dap:
    .byte 0x10, 0x00
a_dap_cnt:
    .word 0
a_dap_off:
    .word 0
a_dap_seg:
    .word 0
a_dap_lba:
    .long 0
    .long 0

a_ret_addr:   .long 0
a_saved_esp:  .long 0
a_total_secs: .long 0
a_cur_sec:    .long 0
a_chunk_secs: .long 0
a_ret_pm32:   .long 0
a_drive:      .byte 0x80
a_int13_err:  .byte 0
apkg_boot_end:

/* -------------------------------------------------------------------------- */
/* Position-fixed persistent OTA trampoline (executed at 0x00009000)          */
/* -------------------------------------------------------------------------- */
.set TRAMP_BASE,   0x00009000
.set BOUNCE_BUF,   0x0000A000
.set CFG_BUF,      0x00008800
.set KERNEL_ADDR,  0x00A00000
.set BOOT_DRIVE_P, 0x000004F8
.set OTA_STATUS_P, 0x000004F9
.set RM_STACK,     0x00007BE0

#define TADDR(sym) (TRAMP_BASE + ((sym) - ota_trampoline_start))

.global ota_trampoline_start
.global ota_trampoline_end

.code32
ota_trampoline_start:
    cli
    movl %cr0, %eax
    andl $0x7FFFFFFF, %eax       /* Disable CR0.PG before GDT/real-mode switches */
    movl %eax, %cr0
    xorl %eax, %eax
    movl %eax, %cr3
    movl %esi, (TADDR(t_src_base))
    movl %ecx, (TADDR(t_total_len))
    movl %ebx, (TADDR(t_apkg_base))
    movl %edi, (TADDR(t_apkg_len))
    movb $0, (TADDR(t_apkg_ok))
    movb $0, (OTA_STATUS_P)

    /* Use our own flat GDT so 16-bit & 32-bit selectors are guaranteed */
    lgdt (TADDR(t_gdt_desc))
    ljmp $0x08, $TADDR(.t_cs_ok)
.t_cs_ok:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x003E0000, %esp

    /* Skip disk persistence if edx == 0 (RAM-only) or edx == 2 (UEFI FAT32 already saved) */
    testl %edx, %edx
    jz .t_relocate_ram
    cmpl $2, %edx
    jne .t_bios_persist
    movb $1, (OTA_STATUS_P)
    jmp .t_relocate_ram
.t_bios_persist:

    /* Restore legacy BIOS PIC vectors (0x08 / 0x70) */
    movb $0x11, %al
    outb %al, $0x20
    outb %al, $0xA0
    movb $0x08, %al
    outb %al, $0x21
    movb $0x70, %al
    outb %al, $0xA1
    movb $0x04, %al
    outb %al, $0x21
    movb $0x02, %al
    outb %al, $0xA1
    movb $0x01, %al
    outb %al, $0x21
    outb %al, $0xA1
    movb $0xB8, %al      /* Enable IRQ0 timer, IRQ1 kbd, IRQ2 cascade, IRQ6 */
    outb %al, $0x21
    movb $0x3F, %al      /* Enable IRQ14/15 IDE */
    outb %al, $0xA1
    movb $0x20, %al      /* Clear any pending PIC ISR via EOI */
    outb %al, $0x20
    outb %al, $0xA0

    movb (BOOT_DRIVE_P), %al
    movb %al, (TADDR(t_drive))

    /* Save total sectors = ceil(t_total_len / 512), capped at 768 */
    movl (TADDR(t_total_len)), %eax
    addl $511, %eax
    shrl $9, %eax
    cmpl $1536, %eax
    jbe .t_secs_ok
    movl $1536, %eax
.t_secs_ok:
    movl %eax, (TADDR(t_total_secs))

    /* Step 1: Read MBR (LBA 0) into BOUNCE_BUF to verify Aether-x86 signature */
    movw $1, (TADDR(t_dap_cnt))
    movw $BOUNCE_BUF, (TADDR(t_dap_off))
    movw $0, (TADDR(t_dap_seg))
    movl $0, (TADDR(t_dap_lba))
    movb $0x42, (TADDR(t_int13_ah))
    movl $TADDR(.t_after_mbr), (TADDR(t_ret_pm32))
    jmp .t_do_int13

.t_after_mbr:
    cmpb $0, (TADDR(t_int13_err))
    jne .t_err_disk

    /* Check 0xAA55 signature at BOUNCE_BUF + 510 */
    cmpw $0xAA55, (BOUNCE_BUF + 510)
    jne .t_err_mbr

    /* Search BOUNCE_BUF[0..500] for "Aether-x86" (10 bytes) */
    movl $BOUNCE_BUF, %esi
    movl $490, %ecx
.t_sig_scan:
    cmpl $0x68746541, (%esi)     /* "Aeth" */
    jne .t_sig_next
    cmpl $0x782D7265, 4(%esi)    /* "er-x" */
    jne .t_sig_next
    cmpw $0x3638, 8(%esi)        /* "86" */
    je .t_sig_ok
.t_sig_next:
    incl %esi
    loop .t_sig_scan
    jmp .t_err_mbr

.t_sig_ok:
    /* Step 2: Write kernel in chunks of 8 sectors (4 KB) to LBA 1..N */
    movl $0, (TADDR(t_cur_sec))

.t_write_loop:
    movl (TADDR(t_cur_sec)), %eax
    movl (TADDR(t_total_secs)), %ebx
    cmpl %ebx, %eax
    jae .t_write_apkg

    subl %eax, %ebx              /* remaining sectors */
    cmpl $8, %ebx
    jbe .t_cnt_ok
    movl $8, %ebx
.t_cnt_ok:
    movl %ebx, (TADDR(t_chunk_secs))

    /* Zero bounce buffer (4 KB) so final partial sector is cleanly padded */
    movl $BOUNCE_BUF, %edi
    movl $1024, %ecx
    xorl %eax, %eax
    cld
    rep stosl

    /* Copy chunk from staging (0x00100000 + cur_sec*512) -> BOUNCE_BUF */
    movl (TADDR(t_cur_sec)), %eax
    shll $9, %eax                /* byte offset from staging */
    movl (TADDR(t_total_len)), %ecx
    subl %eax, %ecx              /* remaining bytes in kernel */
    movl (TADDR(t_chunk_secs)), %edx
    shll $9, %edx                /* chunk byte capacity */
    cmpl %edx, %ecx
    jbe .t_cpy_ok
    movl %edx, %ecx
.t_cpy_ok:
    movl (TADDR(t_src_base)), %esi
    addl %eax, %esi
    movl $BOUNCE_BUF, %edi
    cld
    rep movsb

    /* Set DAP: LBA = 1 + cur_sec, count = chunk_secs */
    movw (TADDR(t_chunk_secs)), %ax
    movw %ax, (TADDR(t_dap_cnt))
    movw $BOUNCE_BUF, (TADDR(t_dap_off))
    movw $0, (TADDR(t_dap_seg))
    movl (TADDR(t_cur_sec)), %eax
    incl %eax
    movl %eax, (TADDR(t_dap_lba))
    movb $0x43, (TADDR(t_int13_ah))
    movl $TADDR(.t_after_chunk), (TADDR(t_ret_pm32))
    jmp .t_do_int13

.t_after_chunk:
    cmpb $0, (TADDR(t_int13_err))
    jne .t_err_disk
    movl (TADDR(t_chunk_secs)), %eax
    addl %eax, (TADDR(t_cur_sec))
    jmp .t_write_loop

.t_write_apkg:
    /* Step 2b: Write APKG bundle in 8-sector (4 KB) chunks to LBA 800..N */
    movl (TADDR(t_apkg_base)), %eax
    testl %eax, %eax
    jz .t_write_cfg
    movl (TADDR(t_apkg_len)), %eax
    cmpl $64, %eax
    jb .t_write_cfg
    cmpl $524288, %eax
    jbe .t_apkg_len_ok
    movl $524288, %eax
    movl %eax, (TADDR(t_apkg_len))
.t_apkg_len_ok:
    addl $511, %eax
    shrl $9, %eax
    cmpl $1024, %eax
    jbe .t_apkg_secs_ok
    movl $1024, %eax
.t_apkg_secs_ok:
    movl %eax, (TADDR(t_apkg_secs))
    movl $0, (TADDR(t_cur_sec))

.t_apkg_loop:
    movl (TADDR(t_cur_sec)), %eax
    movl (TADDR(t_apkg_secs)), %ebx
    cmpl %ebx, %eax
    jae .t_verify_apkg

    subl %eax, %ebx
    cmpl $8, %ebx
    jbe .t_apkg_cnt_ok
    movl $8, %ebx
.t_apkg_cnt_ok:
    movl %ebx, (TADDR(t_chunk_secs))

    /* Zero bounce buffer (4 KB) */
    movl $BOUNCE_BUF, %edi
    movl $1024, %ecx
    xorl %eax, %eax
    cld
    rep stosl

    /* Copy chunk from apkg staging -> BOUNCE_BUF */
    movl (TADDR(t_cur_sec)), %eax
    shll $9, %eax
    movl (TADDR(t_apkg_len)), %ecx
    subl %eax, %ecx
    movl (TADDR(t_chunk_secs)), %edx
    shll $9, %edx
    cmpl %edx, %ecx
    jbe .t_apkg_cpy_ok
    movl %edx, %ecx
.t_apkg_cpy_ok:
    movl (TADDR(t_apkg_base)), %esi
    addl %eax, %esi
    movl $BOUNCE_BUF, %edi
    cld
    rep movsb

    movw (TADDR(t_chunk_secs)), %ax
    movw %ax, (TADDR(t_dap_cnt))
    movw $BOUNCE_BUF, (TADDR(t_dap_off))
    movw $0, (TADDR(t_dap_seg))
    movl (TADDR(t_cur_sec)), %eax
    addl $1600, %eax
    movl %eax, (TADDR(t_dap_lba))
    movb $0x43, (TADDR(t_int13_ah))
    movl $TADDR(.t_after_apkg_chunk), (TADDR(t_ret_pm32))
    jmp .t_do_int13

.t_after_apkg_chunk:
    cmpb $0, (TADDR(t_int13_err))
    jne .t_apkg_failed
    movl (TADDR(t_chunk_secs)), %eax
    addl %eax, (TADDR(t_cur_sec))
    jmp .t_apkg_loop

.t_verify_apkg:
    movw $1, (TADDR(t_dap_cnt))
    movw $BOUNCE_BUF, (TADDR(t_dap_off))
    movw $0, (TADDR(t_dap_seg))
    movl $1600, (TADDR(t_dap_lba))
    movb $0x42, (TADDR(t_int13_ah))
    movl $TADDR(.t_after_verify_apkg), (TADDR(t_ret_pm32))
    jmp .t_do_int13

.t_after_verify_apkg:
    cmpb $0, (TADDR(t_int13_err))
    jne .t_apkg_failed
    movl $BOUNCE_BUF, %esi
    movl (TADDR(t_apkg_base)), %edi
    movl $4, %ecx
    cld
    rep cmpsl
    jne .t_apkg_failed
    movb $1, (TADDR(t_apkg_ok))
    jmp .t_write_cfg

.t_apkg_failed:
    movb $2, (TADDR(t_apkg_ok))

.t_write_cfg:
    /* Step 3: Persist OTA config sector (CFG_BUF -> LBA 1910) only if APKG did not fail */
    cmpb $2, (TADDR(t_apkg_ok))
    je .t_verify_lba1
    cmpl $0x41544F41, (CFG_BUF)  /* "AOTA" */
    jne .t_verify_lba1
    movw $1, (TADDR(t_dap_cnt))
    movw $CFG_BUF, (TADDR(t_dap_off))
    movw $0, (TADDR(t_dap_seg))
    movl $2710, (TADDR(t_dap_lba))
    movb $0x43, (TADDR(t_int13_ah))
    movl $TADDR(.t_verify_lba1), (TADDR(t_ret_pm32))
    jmp .t_do_int13

.t_verify_lba1:
    /* Step 4: Read back LBA 1 and verify first 16 bytes match staging */
    movw $1, (TADDR(t_dap_cnt))
    movw $BOUNCE_BUF, (TADDR(t_dap_off))
    movw $0, (TADDR(t_dap_seg))
    movl $1, (TADDR(t_dap_lba))
    movb $0x42, (TADDR(t_int13_ah))
    movl $TADDR(.t_after_verify), (TADDR(t_ret_pm32))
    jmp .t_do_int13

.t_after_verify:
    cmpb $0, (TADDR(t_int13_err))
    jne .t_err_disk
    movl $BOUNCE_BUF, %esi
    movl (TADDR(t_src_base)), %edi
    movl $4, %ecx
    cld
    rep cmpsl
    jne .t_err_disk
    cmpb $2, (TADDR(t_apkg_ok))
    je .t_err_apkg
    movb $1, (OTA_STATUS_P)      /* DISK PERSIST VERIFIED OK (kernel + apkg) */
    jmp .t_relocate_ram

.t_err_apkg:
    movb $4, (OTA_STATUS_P)      /* KERNEL OK, APKG WRITE/VERIFY ERROR */
    jmp .t_relocate_ram

.t_err_mbr:
    movb $2, (OTA_STATUS_P)      /* MBR MISMATCH - SAFE ABORT */
    jmp .t_relocate_ram

.t_err_disk:
    movb $3, (OTA_STATUS_P)      /* BIOS WRITE/VERIFY ERROR */

.t_relocate_ram:
    cli
    lgdt (TADDR(t_gdt_desc))
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x003E0000, %esp

    /* If t_apkg_base != 0 && t_apkg_len > 0, relocate APKG -> 0x00880000 (for UEFI/RAM OTA) */
    movl (TADDR(t_apkg_base)), %esi
    movl (TADDR(t_apkg_len)), %ecx
    testl %esi, %esi
    jz .t_reloc_kernel
    testl %ecx, %ecx
    jz .t_reloc_kernel
    movl $APKG_BOOT_DST, %edi
    cld
    rep movsb

.t_reloc_kernel:
    /* Relocate downloaded kernel from staging -> 0x00010000 and boot it */
    movl (TADDR(t_src_base)), %esi
    movl (TADDR(t_total_len)), %ecx
    movl $KERNEL_ADDR, %edi
    cld
    rep movsb
    ljmp $0x08, $KERNEL_ADDR

/* --- 32-bit -> 16-bit Real Mode BIOS INT 13h helper -> 32-bit return --- */
.t_do_int13:
    cli
    lidt (TADDR(t_rm_idt_desc))
    ljmp $0x18, $TADDR(.t_pm16)

.code16
.t_pm16:
    movw $0x20, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl %cr0, %eax
    andl $0x7FFFFFFE, %eax
    movl %eax, %cr0
    ljmp $0x0000, $TADDR(.t_rm16)

.t_rm16:
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $RM_STACK, %sp
    sti

    movw $5, %di
.t_retry:
    movw $TADDR(t_dap), %si
    movb (TADDR(t_drive)), %dl
    movb (TADDR(t_int13_ah)), %ah
    xorb %al, %al
    clc
    int  $0x13
    jnc  .t_ok
    xorw %ax, %ax
    movb (TADDR(t_drive)), %dl
    int  $0x13
    decw %di
    jnz  .t_retry
    movb $1, (TADDR(t_int13_err))
    jmp  .t_back_pm32

.t_ok:
    movb $0, (TADDR(t_int13_err))

.t_back_pm32:
    cli
    lgdtl (TADDR(t_gdt_desc))
    movl %cr0, %eax
    orl  $1, %eax
    movl %eax, %cr0
    ljmp $0x08, $TADDR(.t_pm32_reenter)

.code32
.t_pm32_reenter:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x003E0000, %esp
    movl (TADDR(t_ret_pm32)), %eax
    jmp *%eax

/* --- Trampoline Data --- */
.align 8
t_gdt:
    .quad 0x0000000000000000
    .quad 0x00CF9A000000FFFF     /* 0x08: 32-bit flat code */
    .quad 0x00CF92000000FFFF     /* 0x10: 32-bit flat data */
    .quad 0x00009A000000FFFF     /* 0x18: 16-bit code base 0 */
    .quad 0x000092000000FFFF     /* 0x20: 16-bit data base 0 */
t_gdt_end:

t_gdt_desc:
    .word t_gdt_end - t_gdt - 1
    .long TADDR(t_gdt)

t_rm_idt_desc:
    .word 0x03FF
    .long 0x00000000

.align 4
t_dap:
    .byte 0x10, 0x00
t_dap_cnt:
    .word 0
t_dap_off:
    .word 0
t_dap_seg:
    .word 0
t_dap_lba:
    .long 0
    .long 0

t_src_base:   .long 0
t_total_len:  .long 0
t_total_secs: .long 0
t_apkg_base:  .long 0
t_apkg_len:   .long 0
t_apkg_secs:  .long 0
t_cur_sec:    .long 0
t_chunk_secs: .long 0
t_ret_pm32:   .long 0
t_drive:      .byte 0x80
t_int13_ah:   .byte 0x42
t_int13_err:  .byte 0
t_apkg_ok:    .byte 0

ota_trampoline_end:

.section .note.GNU-stack,"",@progbits
