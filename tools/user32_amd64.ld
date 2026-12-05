ENTRY(DllMain)

SECTIONS
{
    . = 0x0000000188001000;

    .text :
    {
        *(.text.entry)
        *(.text*)
        *(.rodata*)
    }

    . = ALIGN(0x1000);
    .data :
    {
        *(.data*)
    }

    .bss :
    {
        *(.bss*)
        *(COMMON)
    }

    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
