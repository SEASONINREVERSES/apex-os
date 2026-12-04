/*
 * Auberon-OS — Stage-2 Protected-Mode PAE + Hardware NX Bootstrap Stub (v0.2.30)
 *   - 32-bit Protected Mode, interrupts disabled (EFLAGS.IF = 0)
 *   - Verifies CPUID.01h:EDX[6] (PAE); halts with COM1 diagnostic if unsupported
 *   - Verifies CPUID.80000001h:EDX[20] (NX) before setting IA32_EFER.NXE = 1
 *   - 3-level PAE paging: boot_pdpt[4] -> boot_pds[4][512] -> boot_pts[8][512]
 *   - Higher-half kernel direct window: 0x80000000..0x80FFFFFF -> 0x00000000..0x00FFFFFF (16 MiB)
 *   - Temporary lower identity mapping: 0x00000000..0x003FFFFF (4 MiB, cleared by MmInitializeVirtualMemory)
 *   - CR4.PAE = 1, CR0.PG = 1, CR0.WP = 1
 *   - 16 KiB non-paged BSP kernel stack
 */

.set MULTIBOOT_MAGIC,    0x1BADB002
.set MULTIBOOT_FLAGS,    0x00000003
.set MULTIBOOT_CHECKSUM, -(MULTIBOOT_MAGIC + MULTIBOOT_FLAGS)

.section .multiboot, "a"
.align 4
    .long MULTIBOOT_MAGIC
    .long MULTIBOOT_FLAGS
    .long MULTIBOOT_CHECKSUM

.section .boot.bss, "aw", @nobits
.align 4096
.global boot_pdpt
boot_pdpt:
    .skip 4096                      /* 4 x 8-byte PDPTEs (4 KiB aligned) */
.align 4096
.global boot_pds
boot_pds:
    .skip 16384                     /* 4 Page Directories (512 x 8 bytes each) */
.align 4096
boot_pts:
    .skip 32768                     /* 8 Page Tables = 4096 x 8-byte PTEs (16 MiB) */
.align 4
.global boot_pae_enabled
boot_pae_enabled:
    .skip 4
.global boot_nx_enabled
boot_nx_enabled:
    .skip 4

.section .boot.text, "ax"
.code32
.global _start
.type _start, @function
_start:
    cli

    /* Preserve Multiboot magic (EAX -> ESI) and info physical pointer (EBX -> EDI) */
    movl %eax, %esi
    movl %ebx, %edi

    /* Verify CPUID.01h:EDX[6] (PAE) */
    movl $1, %eax
    cpuid
    testl $0x00000040, %edx
    jz .no_pae_halt

    /* Zero boot_pdpt (4 KiB) + boot_pds (16 KiB) + boot_pts (32 KiB) = 53248 bytes (13312 dwords) */
    movl $boot_pdpt, %edx
    xorl %ecx, %ecx
    xorl %eax, %eax
1:
    movl %eax, (%edx, %ecx, 4)
    incl %ecx
    cmpl $13312, %ecx
    jl 1b

    /* Populate 8 PAE page tables (4096 x 8-byte PTEs = 16 MiB physical RAM) */
    movl $boot_pts, %edx
    xorl %ecx, %ecx
    movl $0x00000003, %eax          /* Present | Writable, NX = 0 */
2:
    movl %eax, (%edx, %ecx, 8)
    movl $0, 4(%edx, %ecx, 8)
    addl $0x1000, %eax
    incl %ecx
    cmpl $4096, %ecx
    jl 2b

    /* Populate boot_pdpt[0..3] -> boot_pds[0..3] (i386 PAE PDPTE: ONLY P=1, reserved bits 0!) */
    movl $boot_pdpt, %edx
    movl $boot_pds, %eax
    orl  $0x00000001, %eax
    xorl %ecx, %ecx
3:
    movl %eax, (%edx, %ecx, 8)
    movl $0, 4(%edx, %ecx, 8)
    addl $4096, %eax
    incl %ecx
    cmpl $4, %ecx
    jl 3b

    /* Temporary 4 MiB identity map: boot_pds[0][0..1] -> boot_pts[0..1] */
    movl $boot_pts, %eax
    orl  $0x00000003, %eax
    movl %eax, boot_pds + (0 * 8)
    movl $0,   boot_pds + (0 * 8) + 4
    addl $4096, %eax
    movl %eax, boot_pds + (1 * 8)
    movl $0,   boot_pds + (1 * 8) + 4

    /* Higher-half 16 MiB direct map: boot_pds[2][0..7] -> boot_pts[0..7] (0x80000000..0x80FFFFFF) */
    movl $boot_pds + (2 * 4096), %edx
    movl $boot_pts, %eax
    orl  $0x00000003, %eax
    xorl %ecx, %ecx
4:
    movl %eax, (%edx, %ecx, 8)
    movl $0, 4(%edx, %ecx, 8)
    addl $4096, %eax
    incl %ecx
    cmpl $8, %ecx
    jl 4b

    /* Detect hardware NX support: CPUID.80000000h >= 0x80000001 && CPUID.80000001h:EDX[20] */
    movl $0, boot_nx_enabled
    movl $0x80000000, %eax
    cpuid
    cmpl $0x80000001, %eax
    jb .skip_nx
    movl $0x80000001, %eax
    cpuid
    testl $0x00100000, %edx
    jz .skip_nx

    /* Enable IA32_EFER.NXE (MSR 0xC0000080, bit 11) */
    movl $0xC0000080, %ecx
    rdmsr
    orl  $0x00000800, %eax
    wrmsr
    movl $1, boot_nx_enabled

.skip_nx:
    /* Enable CR4.PAE (bit 5) */
    movl %cr4, %eax
    orl  $0x00000020, %eax
    movl %eax, %cr4
    movl $1, boot_pae_enabled

    /* Load CR3 with physical address of boot_pdpt */
    movl $boot_pdpt, %eax
    movl %eax, %cr3

    /* Enable Paging (CR0.PG) and Kernel Write-Protect (CR0.WP) */
    movl %cr0, %eax
    orl  $0x80010000, %eax
    movl %eax, %cr0

    /* Transfer control to higher-half virtual address space */
    leal higher_half_entry, %ecx
    jmp  *%ecx

.no_pae_halt:
    movl $.no_pae_msg, %esi
.no_pae_putc:
    lodsb
    testb %al, %al
    jz .no_pae_spin
    movw $0x3F8, %dx
    outb %al, %dx
    jmp .no_pae_putc
.no_pae_spin:
    cli
    hlt
    jmp .no_pae_spin

.no_pae_msg:
    .asciz "[BOOT32] FATAL: CPU lacks PAE (CPUID.01h:EDX[6]=0); halting.\n"

.section .bss
.align 16
.global bsp_kernel_stack_bottom
.global bsp_kernel_stack_top
bsp_kernel_stack_bottom:
    .skip 16384                     /* 16 KiB initial BSP kernel stack */
bsp_kernel_stack_top:

.section .text
.code32
.extern BootPrepareLoaderBlock
higher_half_entry:
    movl $bsp_kernel_stack_top, %esp
    xorl %ebp, %ebp

    pushl $bsp_kernel_stack_top
    pushl %edi
    pushl %esi
    call  BootPrepareLoaderBlock

.halt_loop:
    cli
    hlt
    jmp .halt_loop
