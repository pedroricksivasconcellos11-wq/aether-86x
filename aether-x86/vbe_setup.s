/*
 * Aether-x86 OS - Phase 10 Stage-2: High-Memory 768 KB Kernel Loader + VBE Detector
 * Loaded at 0x0000:0x8000 (LBA 2700..2703) by boot.s before permanent Protected Mode.
 * 1. Loads persistent OTA config sector (LBA 2710 -> 0x0000:0x8800).
 * 2. Enables A20 and loads 1536 sectors (768 KB) from LBA 1..1536 into
 *    physical 0x00A00000 (10 MB) via safe 8 KB PM bounce copy (Intel SDM PM->16->RM).
 * 3. Detects and enables linear framebuffer VESA VBE mode (info at 0x00000900).
 */
.code16
.section .text
.global _vbe_start

.set VBE_OUT_INFO,   0x0900
.set VBE_CTRL_BUF,   0x0700
.set VBE_MODE_BUF,   0x0A00
.set VBE_MAGIC,      0x56424531  /* "VBE1" */

.set KERNEL_SECTORS, 1536        /* 768 KB (double of previous 384 KB) */
.set CHUNK_SECTORS,  16          /* 8 KB per INT 13h read */
.set CHUNK_BYTES,    8192
.set CHUNK_DWORDS,   2048
.set BOUNCE_SEG,     0x1000      /* 0x00010000 */
.set BOUNCE_PHYS,    0x00010000
.set KERNEL_DST,     0x00A00000  /* 10 MB physical RAM */

_vbe_start:
    pusha
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es

    /* Clear output magic initially */
    movl $0, (VBE_OUT_INFO)

    /* Load persistent OTA config sector (LBA 2710 -> 0x0000:0x8800) */
    movw $ota_dap, %si
    movb (0x04F8), %dl
    movb $0x42, %ah
    int  $0x13

    /* Enable A20 before copying kernel above 1 MB */
    movw $0x2401, %ax
    int  $0x15
    inb  $0x92, %al
    orb  $0x02, %al
    andb $0xFE, %al
    outb %al, $0x92

    /* Load 768 KB kernel (LBA 1..1536) -> 0x00A00000 via 8 KB bounce chunks */
    movw $KERNEL_SECTORS, (k_rem_secs)
    movl $1, (k_cur_lba)
    movl $KERNEL_DST, (k_cur_dst)
    movw $0, (k_dot_cnt)

.kload_loop:
    movw (k_rem_secs), %cx
    testw %cx, %cx
    jz   .kload_done

    movw $CHUNK_SECTORS, %dx
    cmpw %dx, %cx
    jae  .k_cnt_ok
    movw %cx, %dx
.k_cnt_ok:
    movw %dx, (k_dap_cnt)
    movw $0x0000, (k_dap_off)
    movw $BOUNCE_SEG, (k_dap_seg)
    movl (k_cur_lba), %eax
    movl %eax, (k_dap_lba)

    movw $3, %di
.k_retry:
    movw $k_dap, %si
    movb (0x04F8), %dl
    movb $0x42, %ah
    int  $0x13
    jnc  .k_read_ok
    xorw %ax, %ax
    movb (0x04F8), %dl
    int  $0x13
    decw %di
    jnz  .k_retry

    /* Fatal read error: refuse to boot truncated kernel */
    movw $msg_kerr, %si
    movb $0x0E, %ah
.ke_loop:
    lodsb
    testb %al, %al
    jz   .ke_halt
    int  $0x10
    jmp  .ke_loop
.ke_halt:
    cli
    hlt
    jmp  .ke_halt

.k_read_ok:
    /* Copy chunk from BOUNCE_PHYS (0x10000) -> k_cur_dst (0x00A00000+) in PM32 */
    cli
    lgdt (s2_gdt_desc)
    movl %cr0, %eax
    orl  $1, %eax
    movl %eax, %cr0
    ljmp $0x08, $.k_pm32

.code32
.k_pm32:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl $BOUNCE_PHYS, %esi
    movl (k_cur_dst), %edi
    movzwl (k_dap_cnt), %ecx
    shll $7, %ecx                /* sectors * 512 / 4 = sectors * 128 dwords */
    cld
    rep movsl

    /* Safe return to 16-bit Real Mode via 16-bit PM selectors (0x18 / 0x20) */
    ljmp $0x18, $.k_pm16

.code16
.k_pm16:
    movw $0x20, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movl %cr0, %eax
    andl $0x7FFFFFFE, %eax
    movl %eax, %cr0
    ljmp $0x0000, $.k_rm16

.k_rm16:
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    sti

    /* Advance LBA, destination pointer, remaining count */
    movzwl (k_dap_cnt), %eax
    subw %ax, (k_rem_secs)
    addl %eax, (k_cur_lba)
    shll $9, %eax
    addl %eax, (k_cur_dst)

    /* Print '.' every 8 chunks (64 KB) */
    incw (k_dot_cnt)
    testw $7, (k_dot_cnt)
    jnz  .kload_loop
    xorw %bx, %bx
    movw $0x0E2E, %ax
    int  $0x10
    jmp  .kload_loop

.kload_done:
    /* Prepare "VBE2" signature for VBE 2.0/3.0 info */
    movw $VBE_CTRL_BUF, %di
    movl $0x32454256, (%di)
    movw $0x4F00, %ax
    int  $0x10
    cmpw $0x004F, %ax
    jne  .vbe_done

    cmpl $0x41534556, (VBE_CTRL_BUF) /* "VESA" */
    jne  .vbe_done

    movw (VBE_CTRL_BUF + 0x0E), %si
    movw (VBE_CTRL_BUF + 0x10), %ax
    movw %ax, %fs

    movw $0, best_mode
    movb $0, best_score
    movw $128, %cx

.mode_loop:
    pushw %cx
    movw %fs:(%si), %cx
    cmpw $0xFFFF, %cx
    je   .mode_end
    addw $2, %si

    pushw %fs
    pushw %si
    movw $0x4F01, %ax
    movw $VBE_MODE_BUF, %di
    int  $0x10
    popw %si
    popw %fs
    cmpw $0x004F, %ax
    jne  .next_mode

    movw (VBE_MODE_BUF + 0x00), %ax
    andw $0x0091, %ax
    cmpw $0x0091, %ax
    jne  .next_mode

    cmpb $6, (VBE_MODE_BUF + 0x1B)
    jne  .next_mode

    cmpl $0, (VBE_MODE_BUF + 0x28)
    je   .next_mode

    movb (VBE_MODE_BUF + 0x19), %dl
    cmpb $32, %dl
    je   .bpp_ok
    cmpb $24, %dl
    jne  .next_mode
.bpp_ok:
    movw (VBE_MODE_BUF + 0x12), %ax
    movw (VBE_MODE_BUF + 0x14), %bx

    cmpw $640, %ax
    jb   .next_mode
    cmpw $1366, %ax
    ja   .next_mode
    cmpw $480, %bx
    jb   .next_mode
    cmpw $1024, %bx
    ja   .next_mode

    xorw %di, %di
    cmpw $1024, %ax
    jne  .chk_800
    cmpw $768, %bx
    jne  .chk_other
    movw $80, %di
    jmp  .add_bpp
.chk_800:
    cmpw $800, %ax
    jne  .chk_1280
    cmpw $600, %bx
    jne  .chk_other
    movw $70, %di
    jmp  .add_bpp
.chk_1280:
    cmpw $1280, %ax
    jne  .chk_640
    cmpw $800, %bx
    jne  .chk_other
    movw $65, %di
    jmp  .add_bpp
.chk_640:
    cmpw $640, %ax
    jne  .chk_other
    cmpw $480, %bx
    jne  .chk_other
    movw $50, %di
    jmp  .add_bpp
.chk_other:
    movw $20, %di

.add_bpp:
    cmpb $32, %dl
    jne  .cmp_best
    addw $20, %di
.cmp_best:
    movb best_score, %al
    xorw %bx, %bx
    movb %al, %bl
    cmpw %bx, %di
    jbe  .next_mode
    movw %cx, best_mode
    movw %di, %ax
    movb %al, best_score

.next_mode:
    popw %cx
    decw %cx
    jnz  .mode_loop
    jmp  .mode_chosen

.mode_end:
    popw %cx

.mode_chosen:
    movw best_mode, %cx
    testw %cx, %cx
    jz   .vbe_done

    movw $0x4F01, %ax
    movw $VBE_MODE_BUF, %di
    int  $0x10
    cmpw $0x004F, %ax
    jne  .vbe_done

    movw $0x4F02, %ax
    movw %cx, %bx
    orw  $0x4000, %bx
    int  $0x10
    cmpw $0x004F, %ax
    jne  .vbe_done

    movw (VBE_MODE_BUF + 0x12), %ax
    movw %ax, (VBE_OUT_INFO + 4)
    movw (VBE_MODE_BUF + 0x14), %ax
    movw %ax, (VBE_OUT_INFO + 6)

    movw (VBE_MODE_BUF + 0x32), %ax
    testw %ax, %ax
    jnz  .pitch_ok
    movw (VBE_MODE_BUF + 0x10), %ax
.pitch_ok:
    movw %ax, (VBE_OUT_INFO + 8)

    movb (VBE_MODE_BUF + 0x19), %al
    movb %al, (VBE_OUT_INFO + 10)
    movb (VBE_MODE_BUF + 0x20), %al
    movb %al, (VBE_OUT_INFO + 11)
    movb (VBE_MODE_BUF + 0x22), %al
    movb %al, (VBE_OUT_INFO + 12)
    movb (VBE_MODE_BUF + 0x24), %al
    movb %al, (VBE_OUT_INFO + 13)
    movw best_mode, %ax
    movw %ax, (VBE_OUT_INFO + 14)
    movl (VBE_MODE_BUF + 0x28), %eax
    movl %eax, (VBE_OUT_INFO + 16)

    movl $VBE_MAGIC, (VBE_OUT_INFO)

.vbe_done:
    popa
    ret

msg_kerr:   .asciz " KERR"
best_mode:  .word 0
best_score: .byte 0
k_rem_secs: .word 0
k_dot_cnt:  .word 0
.align 4
k_cur_lba:  .long 0
k_cur_dst:  .long 0

.align 4
ota_dap:
    .byte 0x10, 0x00
    .word 1
    .word 0x8800
    .word 0x0000
    .long 2710
    .long 0

.align 4
k_dap:
    .byte 0x10, 0x00
k_dap_cnt:
    .word 0
k_dap_off:
    .word 0
k_dap_seg:
    .word 0
k_dap_lba:
    .long 0
    .long 0

.align 8
s2_gdt:
    .quad 0x0000000000000000  /* 0x00 Null */
    .quad 0x00CF9A000000FFFF  /* 0x08 32-bit Code RX flat 4GB */
    .quad 0x00CF92000000FFFF  /* 0x10 32-bit Data RW flat 4GB */
    .quad 0x00009A000000FFFF  /* 0x18 16-bit Code RX 64KB */
    .quad 0x000092000000FFFF  /* 0x20 16-bit Data RW 64KB */
s2_gdt_end:

s2_gdt_desc:
    .word s2_gdt_end - s2_gdt - 1
    .long s2_gdt
