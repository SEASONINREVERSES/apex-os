/*
 * Project Monolith: Apex — amd64 GDT/TSS, ISR Stubs (with IRQ0/IRQ1/IRQ12), SYSCALL & Ring 3
 */
.section .text
.code64

.extern KiTrapHandler64
.extern KiDispatchSyscall64Ex

.global KiFlushGdt64
.type KiFlushGdt64, @function
KiFlushGdt64:
    lgdt (%rdi)
    ltr  %si
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    pushq $0x08
    leaq  .reload64(%rip), %rax
    pushq %rax
    lretq
.reload64:
    ret

.macro ISR64_NOERR vec
.global isr64_stub_\vec
isr64_stub_\vec:
    pushq $0
    pushq $\vec
    jmp   isr64_common
.endm

.macro ISR64_ERR vec
.global isr64_stub_\vec
isr64_stub_\vec:
    pushq $\vec
    jmp   isr64_common
.endm

ISR64_NOERR 0
ISR64_NOERR 1
ISR64_NOERR 2
ISR64_NOERR 3
ISR64_NOERR 4
ISR64_NOERR 5
ISR64_NOERR 6
ISR64_NOERR 7
ISR64_ERR   8
ISR64_NOERR 9
ISR64_ERR   10
ISR64_ERR   11
ISR64_ERR   12
ISR64_ERR   13
ISR64_ERR   14
ISR64_NOERR 15
ISR64_NOERR 16
ISR64_ERR   17
ISR64_NOERR 18
ISR64_NOERR 19
ISR64_NOERR 32   /* IRQ0: PIT Clock */
ISR64_NOERR 33   /* IRQ1: PS/2 Keyboard */
ISR64_NOERR 34   /* IRQ2: Cascade */
ISR64_NOERR 35   /* IRQ3: COM2 */
ISR64_NOERR 36   /* IRQ4: COM1 */
ISR64_NOERR 37   /* IRQ5: LPT2 / PCI */
ISR64_NOERR 38   /* IRQ6: Floppy */
ISR64_NOERR 39   /* IRQ7: LPT1 */
ISR64_NOERR 40   /* IRQ8: RTC */
ISR64_NOERR 41   /* IRQ9: ACPI / PCI */
ISR64_NOERR 42   /* IRQ10: PCI */
ISR64_NOERR 43   /* IRQ11: PCI */
ISR64_NOERR 44   /* IRQ12: PS/2 Mouse */
ISR64_NOERR 45   /* IRQ13: FPU */
ISR64_NOERR 46   /* IRQ14: Primary ATA */
ISR64_NOERR 47   /* IRQ15: Secondary ATA */

isr64_common:
    pushq %rax
    pushq %rcx
    pushq %rdx
    pushq %rbx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    movq %rsp, %rdi
    call KiTrapHandler64

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
    addq $16, %rsp
    iretq

.global KiSystemCall64Entry
.type KiSystemCall64Entry, @function
KiSystemCall64Entry:
    swapgs
    movq %rsp, %gs:0x28
    movq %gs:0x20, %rsp

    /* Push full 176-byte KTRAP_FRAME64 matching isr64_common for kernel blocking/restart */
    pushq $0x1B             /* Ss */
    pushq %gs:0x28          /* Rsp (user RSP) */
    pushq %r11              /* Rflags (user RFLAGS saved by SYSCALL) */
    pushq $0x23             /* Cs */
    pushq %rcx              /* Rip (user next RIP saved by SYSCALL) */
    pushq $0                /* ErrCode */
    pushq $0x80             /* Vector (synthetic syscall marker) */
    pushq %rax              /* Rax (original syscall ordinal) */
    pushq %rcx              /* Rcx */
    pushq %rdx              /* Rdx (a1) */
    pushq %rbx              /* Rbx */
    pushq %rbp              /* Rbp */
    pushq %rsi              /* Rsi */
    pushq %rdi              /* Rdi */
    pushq %r8               /* R8  (a2) */
    pushq %r9               /* R9  (a3) */
    pushq %r10              /* R10 (a0) */
    pushq %r11              /* R11 */
    pushq %r12              /* R12 */
    pushq %r13              /* R13 */
    pushq %r14              /* R14 */
    pushq %r15              /* R15 */

    movq %rsp, %rbx         /* Callee-saved pointer to KTRAP_FRAME64 */
    andq $-16, %rsp         /* Enforce SysV ABI 16-byte stack alignment */

    sti

    movq %rax, %rdi         /* arg1: ordinal */
    movq %r10, %rsi         /* arg2: a0 */
    /* %rdx already holds arg3: a1 */
    movq %r8,  %rcx         /* arg4: a2 */
    movq %r9,  %r8          /* arg5: a3 */
    movq %rbx, %r9          /* arg6: PKTRAP_FRAME64 frame */
    call KiDispatchSyscall64Ex

    cli

    movq %rbx, %rsp
    movq %rax, 112(%rsp)    /* frame->Rax = return value (offsetof == 112) */

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
    addq $16, %rsp          /* Vector, ErrCode */
    popq %rcx               /* Rip for sysretq */
    addq $8, %rsp           /* Cs */
    popq %r11               /* Rflags for sysretq */
    popq %gs:0x28           /* user Rsp */
    movq %gs:0x28, %rsp
    swapgs
    sysretq

.global KiEnterUserMode64
.type KiEnterUserMode64, @function
KiEnterUserMode64:
    movq %rbx,  0(%rdx)
    movq %rbp,  8(%rdx)
    movq %r12, 16(%rdx)
    movq %r13, 24(%rdx)
    movq %r14, 32(%rdx)
    movq %r15, 40(%rdx)
    movq %rsp, 48(%rdx)
    movq 0(%rsp), %rax
    movq %rax, 56(%rdx)

    movq %rsp, %gs:0x20
    subq $128, %gs:0x20

    swapgs

    pushq $0x1B
    pushq %rsi
    pushq $0x202
    pushq $0x23
    pushq %rdi
    iretq

.global KiReturnFromUserMode64
.type KiReturnFromUserMode64, @function
KiReturnFromUserMode64:
    movl %esi, %eax
    movq  0(%rdi), %rbx
    movq  8(%rdi), %rbp
    movq 16(%rdi), %r12
    movq 24(%rdi), %r13
    movq 32(%rdi), %r14
    movq 40(%rdi), %r15
    movq 48(%rdi), %rsp
    movq 56(%rdi), %rcx
    movq %rcx, 0(%rsp)
    ret

/*
 * void KiResumeUserTrapFrame64(const KTRAP_FRAME64 *frame, const void *fxsave)
 *   RDI = pointer to KTRAP_FRAME64 (R15..Rax, Vector, ErrCode, Rip, Cs, Rflags, Rsp, Ss)
 *   RSI = pointer to 16-byte aligned 512-byte FXSAVE area
 * Called in Ring 0 with interrupts disabled (CLI), IA32_GS_BASE=KPCR, IA32_KERNEL_GS_BASE=next TEB.
 */
.global KiResumeUserTrapFrame64
.type KiResumeUserTrapFrame64, @function
KiResumeUserTrapFrame64:
    fxrstor64 (%rsi)
    swapgs
    movq %rdi, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rbx
    popq %rdx
    popq %rcx
    popq %rax
    addq $16, %rsp
    iretq
