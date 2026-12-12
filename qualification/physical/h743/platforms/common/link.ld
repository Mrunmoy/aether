/* SPDX-License-Identifier: MIT
 * Memory map from Hephaestus eb587d3 H743IIT6 (MIT, Mrunmoy 2026).
 */
ENTRY(Reset_Handler)
MEMORY { FLASH (rx) : ORIGIN = 0x08000000,LENGTH = 2048K
         RAM (rwx) : ORIGIN = 0x24000000,LENGTH = 512K
         DTCM (rw) : ORIGIN = 0x20000000,LENGTH = 128K }
_estack = ORIGIN(RAM)+LENGTH(RAM);
_stack_bottom = _estack - 16384;
PROVIDE(SVC_Handler = Default_Handler);
PROVIDE(PendSV_Handler = Default_Handler);
PROVIDE(SysTick_Handler = Default_Handler);
SECTIONS {
 .isr_vector : { KEEP(*(.isr_vector)) } > FLASH
 .text : { *(.text*) *(.rodata*) KEEP(*(.init)) KEEP(*(.fini)) } > FLASH
 .ARM.extab : { *(.ARM.extab*) } > FLASH
 .ARM.exidx : { __exidx_start = .; *(.ARM.exidx*) __exidx_end = .; } > FLASH
 .preinit_array : { __preinit_array_start = .; KEEP(*(.preinit_array*)) __preinit_array_end = .; } > FLASH
 .init_array : { __init_array_start = .; KEEP(*(SORT(.init_array.*))) KEEP(*(.init_array*)) __init_array_end = .; } > FLASH
 .fini_array : { __fini_array_start = .; KEEP(*(.fini_array*)) __fini_array_end = .; } > FLASH
 .data : { . = ALIGN(8); _sdata = .; *(.data*) . = ALIGN(8); _edata = .; } > RAM AT> FLASH
 _sidata = LOADADDR(.data);
 .dtcm (NOLOAD) : { . = ALIGN(8); _sdtcm = .; *(.dtcm*) . = ALIGN(8); _edtcm = .; } > DTCM
 .bss (NOLOAD) : { . = ALIGN(8); _sbss = .; *(.bss*) *(COMMON) . = ALIGN(8); _ebss = .; end = .; } > RAM
 ASSERT(_ebss < _estack-16384,"RAM must reserve 16KiB main/exception stack")
}
