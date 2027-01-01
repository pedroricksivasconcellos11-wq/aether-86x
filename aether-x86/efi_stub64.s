/*
 * UEFI x86_64 (64-bit Long Mode -> 32-bit Legacy Protected Mode) Trampoline
 * Copied to fixed physical address 0x00007C00; parameters at 0x00007B00.
 */
.set TRAMP_BASE,   0x00007C00
.set PARAMS_BASE,  0x00007B00
.set KERNEL_ADDR,  0x00A00000
.set APKG_ADDR,    0x00880000

#define PADDR(sym) (TRAMP_BASE + ((sym) - efi_tramp_start))

.section .text
.code64
.global efi_tramp_start
.global efi_tramp_end

efi_tramp_start:
    cli
    movl $PADDR(gdt32_desc), %eax
    lgdt (%rax)

    /* Far return to 32-bit compatibility segment 0x08 */
    pushq $0x08
    movl $PADDR(.compat32), %eax
    pushq %rax
    lretq

.code32
.compat32:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %fs
    movw %ax, %gs
    movw %ax, %ss
    movl $0x003E0000, %esp

    /* Disable Paging (CR0.PG = 0) while in Compatibility Mode */
    movl %cr0, %eax
    andl $0x7FFFFFFF, %eax
    movl %eax, %cr0

    /* Disable Long Mode (IA32_EFER.LME = 0) */
    movl $0xC0000080, %ecx
    rdmsr
    andl $0xFFFFFEFF, %eax
    wrmsr

    /* Disable PAE (CR4.PAE = 0) & reset CR3 = 0 */
    movl %cr4, %eax
    andl $0xFFFFFFDF, %eax
    movl %eax, %cr4
    xorl %eax, %eax
    movl %eax, %cr3

    /* Clear APKG magic at destination, then overlap-safe copy APKG -> 0x00880000 */
    movl $0, (APKG_ADDR)
    movl (PARAMS_BASE + 8), %esi     /* apkg_src */
    movl (PARAMS_BASE + 12), %ecx    /* apkg_len */
    testl %esi, %esi
    jz .skip_apkg
    testl %ecx, %ecx
    jz .skip_apkg
    movl $APKG_ADDR, %edi
    cmpl %esi, %edi
    jbe .apkg_fwd
    movl %esi, %eax
    addl %ecx, %eax
    cmpl %eax, %edi
    jae .apkg_fwd
    addl %ecx, %esi
    decl %esi
    addl %ecx, %edi
    decl %edi
    std
    rep movsb
    cld
    jmp .skip_apkg
.apkg_fwd:
    cld
    rep movsb

.skip_apkg:
    /* Overlap-safe copy KERNEL -> 0x00010000 */
    movl (PARAMS_BASE + 0), %esi     /* kernel_src */
    movl (PARAMS_BASE + 4), %ecx     /* kernel_len */
    movl $KERNEL_ADDR, %edi
    cmpl %esi, %edi
    jbe .kern_fwd
    movl %esi, %eax
    addl %ecx, %eax
    cmpl %eax, %edi
    jae .kern_fwd
    addl %ecx, %esi
    decl %esi
    addl %ecx, %edi
    decl %edi
    std
    rep movsb
    cld
    jmp .jump_kernel
.kern_fwd:
    cld
    rep movsb

.jump_kernel:
    movl $0x003E0000, %esp
    ljmp $0x08, $KERNEL_ADDR

.align 8
gdt32:
    .quad 0x0000000000000000         /* 0x00 Null */
    .quad 0x00CF9A000000FFFF         /* 0x08 32-bit Code RX */
    .quad 0x00CF92000000FFFF         /* 0x10 32-bit Data RW */
gdt32_end:

gdt32_desc:
    .word gdt32_end - gdt32 - 1
    .quad PADDR(gdt32)

efi_tramp_end:

.section .note.GNU-stack,"",@progbits
