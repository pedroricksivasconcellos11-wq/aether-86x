/*
 * Aether-x86 OS v3.0 - Real-Mode VESA VBE 2.0/3.0 Graphics Mode Detector
 * Loaded at 0x0000:0x8000 (LBA 1900..1903) by boot.s before Protected Mode.
 * Queries BIOS VESA modes dynamically (supports Presario C700 Intel GMA X3100 + QEMU).
 * Stores verified LFB info block at physical 0x00000900.
 */
.code16
.section .text
.global _vbe_start

.set VBE_OUT_INFO,  0x0900
.set VBE_CTRL_BUF,  0x0700
.set VBE_MODE_BUF,  0x0A00
.set VBE_MAGIC,     0x56424531  /* "VBE1" */

_vbe_start:
    pusha
    xorw %ax, %ax
    movw %ax, %ds
    movw %ax, %es

    /* Clear output magic initially */
    movl $0, (VBE_OUT_INFO)

    /* Load persistent OTA config sector (LBA 1910 -> 0x0000:0x8800) */
    movw $ota_dap, %si
    movb (0x04F8), %dl
    movb $0x42, %ah
    int  $0x13

    /* Prepare "VBE2" signature for VBE 2.0/3.0 info */
    movw $VBE_CTRL_BUF, %di
    movl $0x32454256, (%di)     /* 'V','B','E','2' */
    movw $0x4F00, %ax
    int  $0x10
    cmpw $0x004F, %ax
    jne  .vbe_done

    cmpl $0x41534556, (VBE_CTRL_BUF) /* "VESA" */
    jne  .vbe_done

    movw (VBE_CTRL_BUF + 0x0E), %si  /* VideoModePtr offset */
    movw (VBE_CTRL_BUF + 0x10), %ax  /* VideoModePtr segment */
    movw %ax, %fs

    movw $0, best_mode
    movb $0, best_score
    movw $128, %cx                   /* Safety guard */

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

    /* Check ModeAttributes: bit0(supported) | bit4(graphics) | bit7(LFB) */
    movw (VBE_MODE_BUF + 0x00), %ax
    andw $0x0091, %ax
    cmpw $0x0091, %ax
    jne  .next_mode

    /* Must be Direct Color RGB (MemoryModel == 6) */
    cmpb $6, (VBE_MODE_BUF + 0x1B)
    jne  .next_mode

    /* PhysBasePtr != 0 */
    cmpl $0, (VBE_MODE_BUF + 0x28)
    je   .next_mode

    /* BPP must be 32 or 24 */
    movb (VBE_MODE_BUF + 0x19), %dl
    cmpb $32, %dl
    je   .bpp_ok
    cmpb $24, %dl
    jne  .next_mode
.bpp_ok:
    movw (VBE_MODE_BUF + 0x12), %ax  /* XResolution */
    movw (VBE_MODE_BUF + 0x14), %bx  /* YResolution */

    /* Skip modes smaller than 640x480 or larger than 1280x900 */
    cmpw $640, %ax
    jb   .next_mode
    cmpw $1280, %ax
    ja   .next_mode
    cmpw $480, %bx
    jb   .next_mode
    cmpw $900, %bx
    ja   .next_mode

    xorw %di, %di                    /* score in %di */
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
    movw $30, %di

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

    /* Query winning mode info again into VBE_MODE_BUF */
    movw $0x4F01, %ax
    movw $VBE_MODE_BUF, %di
    int  $0x10
    cmpw $0x004F, %ax
    jne  .vbe_done

    /* Switch to Linear Framebuffer VBE mode (bit 14 = 0x4000) */
    movw $0x4F02, %ax
    movw %cx, %bx
    orw  $0x4000, %bx
    int  $0x10
    cmpw $0x004F, %ax
    jne  .vbe_done

    /* Populate boot_vbe_t at VBE_OUT_INFO (0x0900) */
    movw (VBE_MODE_BUF + 0x12), %ax
    movw %ax, (VBE_OUT_INFO + 4)     /* width */
    movw (VBE_MODE_BUF + 0x14), %ax
    movw %ax, (VBE_OUT_INFO + 6)     /* height */

    movw (VBE_MODE_BUF + 0x32), %ax  /* VBE3 LinBytesPerScanLine */
    testw %ax, %ax
    jnz  .pitch_ok
    movw (VBE_MODE_BUF + 0x10), %ax  /* VBE2 BytesPerScanLine */
.pitch_ok:
    movw %ax, (VBE_OUT_INFO + 8)     /* pitch */

    movb (VBE_MODE_BUF + 0x19), %al
    movb %al, (VBE_OUT_INFO + 10)    /* bpp */
    movb (VBE_MODE_BUF + 0x20), %al
    movb %al, (VBE_OUT_INFO + 11)    /* r_pos */
    movb (VBE_MODE_BUF + 0x22), %al
    movb %al, (VBE_OUT_INFO + 12)    /* g_pos */
    movb (VBE_MODE_BUF + 0x24), %al
    movb %al, (VBE_OUT_INFO + 13)    /* b_pos */
    movw best_mode, %ax
    movw %ax, (VBE_OUT_INFO + 14)    /* mode */
    movl (VBE_MODE_BUF + 0x28), %eax
    movl %eax, (VBE_OUT_INFO + 16)   /* fb_phys */

    /* Write magic last */
    movl $VBE_MAGIC, (VBE_OUT_INFO)

.vbe_done:
    popa
    ret

best_mode:  .word 0
best_score: .byte 0
.align 4
ota_dap:
    .byte 0x10, 0x00
    .word 1
    .word 0x8800
    .word 0x0000
    .long 1910
    .long 0
