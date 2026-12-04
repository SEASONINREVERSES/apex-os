ENTRY(DllMain)

SECTIONS
{
    . = 0x0000000180001000;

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

    /DISCARD/ :
    {
        *(.comment)
        *(.eh_frame)
        *(.note*)
    }
}
