ENTRY(NtProcessStartup)

SECTIONS
{
    /* Mapped at ImageBase (0x00400000) + .text RVA (0x1000) */
    . = 0x00401000;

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
