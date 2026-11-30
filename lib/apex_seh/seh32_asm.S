/* Project Monolith: Apex — i386 Freestanding SEH Context Save/Restore */
.section .text
.global ApexSehSetJmp
.global ApexSehLongJmp

/* int ApexSehSetJmp(APEX_SEH_JMPBUF *buf) */
ApexSehSetJmp:
    movl 4(%esp), %eax       /* buf */
    movl %ebx,  0(%eax)
    movl %esi,  4(%eax)
    movl %edi,  8(%eax)
    movl %ebp, 12(%eax)
    leal 4(%esp), %ecx       /* caller ESP after return */
    movl %ecx, 16(%eax)
    movl 0(%esp), %ecx       /* return EIP */
    movl %ecx, 20(%eax)
    xorl %eax, %eax          /* return 0 */
    ret

/* void ApexSehLongJmp(APEX_SEH_JMPBUF *buf, int val) */
ApexSehLongJmp:
    movl 4(%esp), %edx       /* buf */
    movl 8(%esp), %eax       /* val */
    testl %eax, %eax
    jnz 1f
    movl $1, %eax
1:
    movl  0(%edx), %ebx
    movl  4(%edx), %esi
    movl  8(%edx), %edi
    movl 12(%edx), %ebp
    movl 16(%edx), %esp
    jmpl *20(%edx)

.section .note.GNU-stack,"",@progbits
