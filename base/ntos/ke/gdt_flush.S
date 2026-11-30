.section .text
.code32

/* void KiFlushGdt(const void *gdtr_ptr, uint16_t pcr_sel, uint16_t tss_sel) */
.global KiFlushGdt
.type KiFlushGdt, @function
KiFlushGdt:
    movl 4(%esp), %eax      /* gdtr_ptr */
    lgdt (%eax)

    /* Reload Ring 0 data segments */
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss

    /* Load KPCR selector into FS, zero GS (Contract Section 12.1) */
    movw 8(%esp), %ax
    movw %ax, %fs
    xorw %ax, %ax
    movw %ax, %gs

    /* Load Task Register (TSS) */
    movw 12(%esp), %ax
    ltr  %ax

    /* Far jump to reload CS = 0x08 (Ring 0 flat code) */
    ljmp $0x08, $.reload_cs
.reload_cs:
    ret

/*
 * Phase 15B: Enable x87/SSE/SSE2 for Ring 3 Win32 apps (i386)
 * Clears CR0.EM/CR0.TS, sets CR0.MP, sets CR4.OSFXSR | CR4.OSXMMEXCPT,
 * initializes x87 FPU and masks all SIMD exceptions (MXCSR = 0x1F80).
 */
.global KiEnableSse32
.type KiEnableSse32, @function
KiEnableSse32:
    movl %cr0, %eax
    andl $~0x0C, %eax
    orl  $0x02, %eax
    movl %eax, %cr0

    movl %cr4, %eax
    orl  $0x0600, %eax
    movl %eax, %cr4

    fninit
    subl $4, %esp
    movl $0x00001F80, (%esp)
    ldmxcsr (%esp)
    addl $4, %esp
    ret

/* void KiSaveFxState32(void *fxsave_512b_aligned16) */
.global KiSaveFxState32
.type KiSaveFxState32, @function
KiSaveFxState32:
    movl 4(%esp), %eax
    fxsave (%eax)
    ret

/* void KiRestoreFxState32(const void *fxsave_512b_aligned16) */
.global KiRestoreFxState32
.type KiRestoreFxState32, @function
KiRestoreFxState32:
    movl 4(%esp), %eax
    fxrstor (%eax)
    ret
