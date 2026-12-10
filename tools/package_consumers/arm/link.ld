/* SPDX-License-Identifier: MIT */
/* Layout copied from protocol/examples/baremetal/microbit.ld,
 * originally derived from core/examples/baremetal/microbit.ld. */
ENTRY(reset_handler)
MEMORY
{
    FLASH (rx) : ORIGIN = 0x00000000, LENGTH = 256K
    RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 16K
}
SECTIONS
{
    .vectors : { KEEP(*(.vectors)) } > FLASH
    .text : { *(.text*) *(.rodata*) } > FLASH
    .data : ALIGN(4)
    {
        __data_start__ = .;
        *(.data*)
        . = ALIGN(4);
        __data_end__ = .;
    } > RAM AT > FLASH
    __data_load__ = LOADADDR(.data);
    .bss (NOLOAD) : ALIGN(4)
    {
        __bss_start__ = .;
        *(.bss*) *(COMMON)
        . = ALIGN(4);
        __bss_end__ = .;
    } > RAM
    ASSERT(__bss_end__ <= ORIGIN(RAM) + LENGTH(RAM) - 2048, "reserve at least 2 KiB stack")
}
