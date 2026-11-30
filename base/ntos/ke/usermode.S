/*
 * Project Monolith: Apex — Ring 3 Transition & SYSENTER Fast Syscall Gate
 * Implements Contract Section 13.1
 */
.section .text
.code32

.extern KiDispatchSystemService

/*
 * NTSTATUS KiEnterUserMode(uint32_t entry_eip, uint32_t user_esp, uint32_t *return_ctx)
 *   return_ctx[0] = saved EBX
 *   return_ctx[1] = saved ESI
 *   return_ctx[2] = saved EDI
 *   return_ctx[3] = saved EBP
 *   return_ctx[4] = saved ESP
 *   return_ctx[5] = saved return EIP
 */
.global KiEnterUserMode
.type KiEnterUserMode, @function
KiEnterUserMode:
    movl 12(%esp), %eax         /* return_ctx */
    movl %ebx, 0(%eax)
    movl %esi, 4(%eax)
    movl %edi, 8(%eax)
    movl %ebp, 12(%eax)
    movl %esp, 16(%eax)
    movl 0(%esp), %ecx          /* caller return EIP */
    movl %ecx, 20(%eax)

    movl 4(%esp), %ebx          /* entry_eip */
    movl 8(%esp), %edx          /* user_esp */

    /* Load Ring 3 data & TEB selectors (0x23 = R3_DATA|3, 0x3B = R3_TEB|3) */
    movw $0x23, %ax
    movw %ax, %ds
    movw %ax, %es
    movw $0x3B, %ax
    movw %ax, %fs
    xorw %ax, %ax
    movw %ax, %gs

    /* Build Ring 3 IRET frame */
    pushl $0x23                 /* SS  (R3 Data | RPL 3) */
    pushl %edx                  /* ESP (User stack top) */
    pushl $0x00000202           /* EFLAGS (IF = 1) */
    pushl $0x1B                 /* CS  (R3 Code | RPL 3) */
    pushl %ebx                  /* EIP (PE EntryPoint) */
    iretl

/*
 * void KiReturnFromUserMode(const uint32_t *return_ctx, NTSTATUS exit_status)
 */
.global KiReturnFromUserMode
.type KiReturnFromUserMode, @function
KiReturnFromUserMode:
    movl 4(%esp), %ecx          /* return_ctx */
    movl 8(%esp), %eax          /* exit_status -> return value in EAX */

    /* Restore Ring 0 segments and KPCR FS */
    movw $0x10, %dx
    movw %dx, %ds
    movw %dx, %es
    movw $0x30, %dx
    movw %dx, %fs
    xorw %dx, %dx
    movw %dx, %gs

    movl 0(%ecx), %ebx
    movl 4(%ecx), %esi
    movl 8(%ecx), %edi
    movl 12(%ecx), %ebp
    movl 16(%ecx), %esp
    movl 20(%ecx), %edx         /* saved caller return EIP */
    movl %edx, 0(%esp)
    ret

/*
 * KiFastCallEntry — IA32_SYSENTER_EIP handler (Contract Section 13.1)
 * User convention: EAX = Service Ordinal, EDX = User ESP (pointing to return EIP + args)
 */
.global KiFastCallEntry
.type KiFastCallEntry, @function
KiFastCallEntry:
    movw $0x10, %cx
    movw %cx, %ds
    movw %cx, %es
    movw $0x30, %cx
    movw %cx, %fs
    sti

    pushl %edx                  /* Save user ESP */
    movl  (%edx), %ecx          /* User return EIP */
    pushl %ecx                  /* Save user return EIP */

    /* Args begin at user_esp + 8 (past return addr + stub return addr) */
    leal  8(%edx), %ecx
    pushl $1                    /* PreviousMode = UserMode (1) */
    pushl %ecx                  /* args pointer */
    pushl %eax                  /* ordinal */
    call  KiDispatchSystemService
    addl  $12, %esp

    popl %edx                   /* SYSEXIT target EIP */
    popl %ecx                   /* SYSEXIT target ESP */

    cli
    movw $0x23, %si
    movw %si, %ds
    movw %si, %es
    movw $0x3B, %si
    movw %si, %fs
    sti
    sysexit
