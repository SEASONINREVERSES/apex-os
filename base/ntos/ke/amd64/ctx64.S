/*
 * Project Monolith: Apex — Phase 6B/15B amd64 Preemptive Context Switch & SSE/FXSAVE
 *
 * void KiEnableSse64(void)
 *   Enables x87/SSE/SSE2 for Ring 3 apps (CR0.EM=0, CR0.MP=1, CR0.TS=0,
 *   CR4.OSFXSR=1, CR4.OSXMMEXCPT=1, MXCSR=0x1F80).
 *
 * void KiSwapContext64(uint64_t *old_rsp_slot,
 *                      uint64_t new_rsp,
 *                      uint64_t new_cr3,
 *                      void *old_fxsave,
 *                      const void *new_fxsave)
 *   RDI = &old_thread->SavedRsp
 *   RSI = new_thread->SavedRsp
 *   RDX = new_thread->Cr3Phys (0 = keep current CR3)
 *   RCX = old_thread->FxSaveArea (16-byte aligned, 512 bytes, optional)
 *   R8  = new_thread->FxSaveArea (16-byte aligned, 512 bytes, optional)
 */
.section .text
.code64

.global KiEnableSse64
.type KiEnableSse64, @function
KiEnableSse64:
    movq %cr0, %rax
    andq $~0x0C, %rax       /* Clear CR0.EM (bit 2) and CR0.TS (bit 3) */
    orq  $0x02, %rax        /* Set CR0.MP (bit 1) */
    movq %rax, %cr0

    movq %cr4, %rax
    orq  $0x0600, %rax      /* Set CR4.OSFXSR (bit 9) | CR4.OSXMMEXCPT (bit 10) */
    movq %rax, %cr4

    fninit
    subq $8, %rsp
    movl $0x00001F80, (%rsp) /* Default Windows x64 ABI MXCSR (all SIMD exceptions masked) */
    ldmxcsr (%rsp)
    addq $8, %rsp
    ret

.global KiSwapContext64
.type KiSwapContext64, @function
KiSwapContext64:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    testq %rcx, %rcx
    jz .skip_fxsave
    fxsave64 (%rcx)
.skip_fxsave:

    movq %rsp, (%rdi)

    testq %rdx, %rdx
    jz .same_cr3
    movq %cr3, %rax
    cmpq %rdx, %rax
    je .same_cr3
    movq %rdx, %cr3
.same_cr3:
    movq %rsi, %rsp

    testq %r8, %r8
    jz .skip_fxrstor
    fxrstor64 (%r8)
.skip_fxrstor:

    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
