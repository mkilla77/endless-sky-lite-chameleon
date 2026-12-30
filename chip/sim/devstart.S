	.section .init
	.word	0x4F475345, start	# "ESGO", start address: the bench copies both to FF40
	.globl start
start:	lui	sp, 0x30
	j	run
