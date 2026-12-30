	.option norvc
	.section .init
	.globl _start
_start:	li	sp, 0xFE00
	la	t0, _bss
	la	t1, _end
1:	bgeu	t0, t1, 2f
	sw	x0, 0(t0)
	addi	t0, t0, 4
	j	1b
2:	.word	0x0000500F
	j	main
