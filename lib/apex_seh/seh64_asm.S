/* Project Monolith: Apex — amd64 Freestanding SEH Context Save/Restore */
.section .text
.global ApexSehSetJmp
.global ApexSehLongJmp

/* int ApexSehSetJmp(APEX_SEH_JMPBUF *buf) — buf in %rdi */
ApexSehSetJmp:
    movq %rbx,  0(%rdi)
    movq %rbp,  8(%rdi)
    movq %r12, 16(%rdi)
    movq %r13, 24(%rdi)
    movq %r14, 32(%rdi)
    movq %r15, 40(%rdi)
    leaq 8(%rsp), %rcx       /* caller RSP after ret */
    movq %rcx, 48(%rdi)
    movq 0(%rsp), %rcx       /* return RIP */
    movq %rcx, 56(%rdi)
    xorl %eax, %eax          /* return 0 */
    ret

/* void ApexSehLongJmp(APEX_SEH_JMPBUF *buf, int val) — buf in %rdi, val in %esi */
ApexSehLongJmp:
    movl %esi, %eax
    testl %eax, %eax
    jnz 1f
    movl $1, %eax
1:
    movq  0(%rdi), %rbx
    movq  8(%rdi), %rbp
    movq 16(%rdi), %r12
    movq 24(%rdi), %r13
    movq 32(%rdi), %r14
    movq 40(%rdi), %r15
    movq 48(%rdi), %rsp
    jmpq *56(%rdi)

.section .note.GNU-stack,"",@progbits
