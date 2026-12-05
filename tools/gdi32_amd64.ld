ENTRY(DllMain)

SECTIONS
{
    . = 0x000000018A001000;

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
