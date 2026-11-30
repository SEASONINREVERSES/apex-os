ENTRY(_start)

KERNEL_PHYS_BASE = 0x00100000;
KERNEL_VA_OFFSET = 0x80000000;

SECTIONS
{
    . = KERNEL_PHYS_BASE;
    __kernel_phys_start = .;

    /* Low-memory Multiboot & Paging Bootstrap (VMA == LMA) */
    .boot.text ALIGN(4K) :
    {
        KEEP(*(.multiboot))
        *(.boot.text)
    }

    .boot.bss ALIGN(4K) (NOLOAD) :
    {
        *(.boot.bss)
    }

    /* Transition to Higher-Half Kernel Virtual Space (0x80000000+) */
    . = ALIGN(4K) + KERNEL_VA_OFFSET;

    .text ALIGN(4K) : AT(ADDR(.text) - KERNEL_VA_OFFSET)
    {
        *(.text*)
    }

    .rodata ALIGN(4K) : AT(ADDR(.rodata) - KERNEL_VA_OFFSET)
    {
        *(.rodata*)
    }

    .data ALIGN(4K) : AT(ADDR(.data) - KERNEL_VA_OFFSET)
    {
        *(.data*)
    }

    .bss ALIGN(4K) : AT(ADDR(.bss) - KERNEL_VA_OFFSET)
    {
        *(COMMON)
        *(.bss*)
    }

    __kernel_phys_end = . - KERNEL_VA_OFFSET;

    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
