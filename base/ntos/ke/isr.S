.section .text
.code32

.extern KiTrapHandler

.macro ISR_NOERR vec
.global isr_stub_\vec
isr_stub_\vec:
    pushl $0
    pushl $\vec
    jmp   isr_common_stub
.endm

.macro ISR_ERR vec
.global isr_stub_\vec
isr_stub_\vec:
    pushl $\vec
    jmp   isr_common_stub
.endm

/* CPU Exceptions 0..31 */
ISR_NOERR 0
ISR_NOERR 1
ISR_NOERR 2
ISR_NOERR 3
ISR_NOERR 4
ISR_NOERR 5
ISR_NOERR 6
ISR_NOERR 7
ISR_ERR   8
ISR_NOERR 9
ISR_ERR   10
ISR_ERR   11
ISR_ERR   12
ISR_ERR   13
ISR_ERR   14
ISR_NOERR 15
ISR_NOERR 16
ISR_ERR   17
ISR_NOERR 18
ISR_NOERR 19
ISR_NOERR 20
ISR_ERR   21
ISR_NOERR 22
ISR_NOERR 23
ISR_NOERR 24
ISR_NOERR 25
ISR_NOERR 26
ISR_NOERR 27
ISR_NOERR 28
ISR_ERR   29
ISR_ERR   30
ISR_NOERR 31

/* Hardware PIC IRQs 0..15 -> Vectors 32..47 (0x20..0x2F) */
ISR_NOERR 32
ISR_NOERR 33
ISR_NOERR 34
ISR_NOERR 35
ISR_NOERR 36
ISR_NOERR 37
ISR_NOERR 38
ISR_NOERR 39
ISR_NOERR 40
ISR_NOERR 41
ISR_NOERR 42
ISR_NOERR 43
ISR_NOERR 44
ISR_NOERR 45
/* Vector 46 (0x2E) is shared/dedicated as INT 2Eh System Call Gate in Phase 1 */
ISR_NOERR 46
ISR_NOERR 47

isr_common_stub:
    pushal
    pushl %ds
    pushl %es
    pushl %fs
    pushl %gs

    /* Switch to Ring 0 data and KPCR segments */
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw $0x30, %ax
    movw %ax, %fs

    pushl %esp              /* PKTRAP_FRAME argument */
    call  KiTrapHandler
    addl  $4, %esp

    popl %gs
    popl %fs
    popl %es
    popl %ds
    popal
    addl $8, %esp           /* Discard Vector + ErrCode */
    iretl
