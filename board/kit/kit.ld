/* The kit's place: 1000 up to at most C000; its stack comes down from FE00. */
ENTRY(_start)
SECTIONS
{
	. = 0x1000;
	.text : { *(.init) *(.text*) *(.rodata*) *(.srodata*) *(.data*) *(.sdata*) }
	. = ALIGN(4); _bss = .;
	.bss : { *(.sbss*) *(.bss*) *(COMMON) }
	. = ALIGN(4); _end = .;
	ASSERT(_end < 0xC000, "the kit is too big")
}
