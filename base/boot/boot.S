/*
 * Project Monolith: Apex — Stage-2 Protected-Mode Bootstrap Stub (Phase 2)
 *   - 32-bit Protected Mode, interrupts disabled (EFLAGS.IF = 0)
 *   - Higher-half kernel direct window: 0x80000000..0x80FFFFFF -> 0x00000000..0x00FFFFFF (16 MiB)
 *   - Temporary lower identity mapping: 0x00000000..0x003FFFFF (4 MiB)
 *   - CR0.PG = 1, CR0.WP = 1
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
.global boot_page_directory
boot_page_directory:
    .skip 4096
boot_page_tables:
    .skip 16384                     /* 4 page tables = 16 MiB direct map */

.section .boot.text, "ax"
.code32
.global _start
.type _start, @function
_start:
    cli

    /* Preserve Multiboot magic (EAX) and info physical pointer (EBX) */
    movl %eax, %esi
    movl %ebx, %edi

    /* Populate 4 page tables (4096 entries = 16 MiB physical RAM) */
    movl $boot_page_tables, %edx
    xorl %ecx, %ecx
    movl $0x00000003, %eax          /* Present | Read/Write */
1:
    movl %eax, (%edx, %ecx, 4)
    addl $0x1000, %eax
    incl %ecx
    cmpl $4096, %ecx
    jl 1b

    /* Clear boot_page_directory */
    movl $boot_page_directory, %edx
    xorl %ecx, %ecx
    xorl %eax, %eax
2:
    movl %eax, (%edx, %ecx, 4)
    incl %ecx
    cmpl $1024, %ecx
    jl 2b

    /* PDE[0] = temporary identity map 0x00000000..0x003FFFFF */
    movl $boot_page_tables, %eax
    orl  $0x00000003, %eax
    movl %eax, boot_page_directory + (0 * 4)

    /* PDE[512..515] = higher-half direct map 0x80000000..0x80FFFFFF */
    movl %eax, boot_page_directory + (512 * 4)
    addl $4096, %eax
    movl %eax, boot_page_directory + (513 * 4)
    addl $4096, %eax
    movl %eax, boot_page_directory + (514 * 4)
    addl $4096, %eax
    movl %eax, boot_page_directory + (515 * 4)

    /* Load CR3 with physical address of boot_page_directory */
    movl $boot_page_directory, %eax
    movl %eax, %cr3

    /* Enable Paging (CR0.PG) and Kernel Write-Protect (CR0.WP) */
    movl %cr0, %eax
    orl  $0x80010000, %eax
    movl %eax, %cr0

    /* Transfer control to higher-half virtual address space */
    leal higher_half_entry, %ecx
    jmp  *%ecx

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
