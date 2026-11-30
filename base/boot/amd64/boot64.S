/*
 * Project Monolith: Apex — Phase 6 amd64 Multiboot -> 64-bit Long Mode Bootstrap
 *   - Enters in 32-bit Protected Mode from GRUB Multiboot v1 at physical 0x00100000
 *   - Builds 4-level paging (PML4 -> PDPT -> PD with 2 MiB pages):
 *       0x00000000'00000000 .. +1 GiB  (temporary identity map)
 *       0xFFFF8000'00000000 .. +1 GiB  (direct physical RAM map)
 *       0xFFFFFFFF'80000000 .. +1 GiB  (higher-half kernel -mcmodel=kernel)
 *   - Enables PAE, EFER.LME | EFER.NXE | EFER.SCE, CR0.PG | CR0.WP
 *   - Transitions to 64-bit Long Mode and calls KiSystemStartup64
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
.global boot64_pml4
boot64_pml4:
    .skip 4096
boot64_pdpt_low:
    .skip 4096
boot64_pdpt_high:
    .skip 4096
boot64_pd_1g:
    .skip 4096

.section .boot.rodata, "a"
.align 16
boot64_gdt:
    .quad 0x0000000000000000    /* 0x00: Null */
    .quad 0x00AF9A000000FFFF    /* 0x08: 64-bit Ring 0 Code (L=1) */
    .quad 0x00CF92000000FFFF    /* 0x10: Ring 0 Data */
boot64_gdtr:
    .word (boot64_gdtr - boot64_gdt - 1)
    .long boot64_gdt

.section .boot.text, "ax"
.code32
.global _start
.type _start, @function
_start:
    cli
    movl %eax, %esi             /* Multiboot magic */
    movl %ebx, %edi             /* Multiboot info physical pointer */

    /* Populate boot64_pd_1g with 512 x 2 MiB identity entries (1 GiB) */
    movl $boot64_pd_1g, %edx
    xorl %ecx, %ecx
    movl $0x00000083, %eax      /* Present | RW | PS (2 MiB) */
1:
    movl %eax, (%edx, %ecx, 8)
    movl $0,  4(%edx, %ecx, 8)
    addl $0x00200000, %eax
    incl %ecx
    cmpl $512, %ecx
    jl 1b

    /* PDPT_low[0] = boot64_pd_1g (covers 0x0..1 GiB and 0xFFFF8000'00000000..+1 GiB) */
    movl $boot64_pd_1g, %eax
    orl  $0x00000003, %eax
    movl %eax, boot64_pdpt_low + (0 * 8)

    /* PDPT_high[510] = boot64_pd_1g (covers 0xFFFFFFFF'80000000..+1 GiB) */
    movl %eax, boot64_pdpt_high + (510 * 8)

    /* PML4[0] = PDPT_low (identity) */
    /* PML4[256] = PDPT_low (0xFFFF8000'00000000 direct physical map) */
    /* PML4[511] = PDPT_high (0xFFFFFFFF'80000000 kernel higher-half) */
    movl $boot64_pdpt_low, %eax
    orl  $0x00000003, %eax
    movl %eax, boot64_pml4 + (0 * 8)
    movl %eax, boot64_pml4 + (256 * 8)

    movl $boot64_pdpt_high, %eax
    orl  $0x00000003, %eax
    movl %eax, boot64_pml4 + (511 * 8)

    /* Enable PAE (CR4.PAE = bit 5) */
    movl %cr4, %eax
    orl  $0x20, %eax
    movl %eax, %cr4

    /* Load CR3 with physical PML4 */
    movl $boot64_pml4, %eax
    movl %eax, %cr3

    /* Enable Long Mode (LME=8), NX (NXE=11), and SYSCALL (SCE=0) in IA32_EFER (0xC0000080) */
    movl $0xC0000080, %ecx
    rdmsr
    orl  $0x00000901, %eax
    wrmsr

    /* Enable Paging (CR0.PG=31) and Write-Protect (CR0.WP=16) */
    movl %cr0, %eax
    orl  $0x80010000, %eax
    movl %eax, %cr0

    /* Load 64-bit GDT and far jump to Long Mode */
    lgdt boot64_gdtr
    ljmp $0x08, $long_mode_trampoline

.code64
long_mode_trampoline:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs

    /* Jump to higher-half kernel virtual space */
    movabsq $higher_half_entry64, %rax
    jmp *%rax

.section .bss
.align 16
.global bsp_stack64_bottom
.global bsp_stack64_top
bsp_stack64_bottom:
    .skip 16384
bsp_stack64_top:

.section .text
.code64
.extern KiSystemStartup64
higher_half_entry64:
    movabsq $bsp_stack64_top, %rsp
    xorq %rbp, %rbp

    /* System V / C args: RDI = multiboot_magic, RSI = multiboot_info_phys, RDX = kernel_stack_top */
    movl %esi, %eax
    movl %edi, %ecx
    movq %rax, %rdi
    movq %rcx, %rsi
    movq %rsp, %rdx
    call KiSystemStartup64

.hang64:
    cli
    hlt
    jmp .hang64
