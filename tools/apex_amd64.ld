ENTRY(_start)

KERNEL_PHYS_BASE = 0x00100000;
KERNEL_VA_OFFSET = 0xFFFFFFFF80000000;

SECTIONS
{
    . = KERNEL_PHYS_BASE;
    __kernel64_phys_start = .;

    .boot.text ALIGN(4K) :
    {
        KEEP(*(.multiboot))
        *(.boot.text)
    }

    .boot.rodata ALIGN(4K) :
    {
        *(.boot.rodata)
    }

    .boot.bss ALIGN(4K) (NOLOAD) :
    {
        *(.boot.bss)
    }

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

    __kernel64_phys_end = . - KERNEL_VA_OFFSET;

    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
