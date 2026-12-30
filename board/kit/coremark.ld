/* CoreMark for the kit's command 10: loaded and called at 100000; its zeroed variables are part of the file */
ENTRY(coremark)
SECTIONS
{
	. = 0x100000;
	.text : { *(.init) *(.text*) *(.rodata*) *(.srodata*) *(.data*) *(.sdata*) *(.sbss*) *(.bss*) *(COMMON) . = ALIGN(4); LONG(0) }
	_end = .;
}
