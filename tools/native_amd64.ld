ENTRY(NtProcessStartup64)

SECTIONS
{
    /* Mapped at PE32+ ImageBase (0x0000000140000000) + .text RVA (0x1000) */
    . = 0x0000000140001000;

    .text :
    {
        KEEP(*(.text.entry))
        *(.text*)
    }

    .rodata ALIGN(16) :
    {
        *(.rodata*)
    }

    .data ALIGN(16) :
    {
        *(.data*)
    }

    .bss ALIGN(16) :
    {
        *(COMMON)
        *(.bss*)
    }

    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
