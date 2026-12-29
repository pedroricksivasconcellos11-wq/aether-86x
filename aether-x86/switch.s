/*
 * Aether-x86 OS - Low-level x86 Context Switch Stub (Stage 1)
 *
 * void ctx_switch(uint32_t *old_esp, uint32_t new_esp);
 */
.code32
.section .text
.global ctx_switch

ctx_switch:
    movl 4(%esp), %eax      /* &prev->esp */
    movl 8(%esp), %edx      /* next->esp  */

    pushl %ebp
    pushl %ebx
    pushl %esi
    pushl %edi
    pushfl

    movl %esp, (%eax)
    movl %edx, %esp

    popfl
    popl %edi
    popl %esi
    popl %ebx
    popl %ebp
    ret

.section .note.GNU-stack,"",@progbits
