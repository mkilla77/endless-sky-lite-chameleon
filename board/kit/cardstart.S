# In front of the kit in ESLITE.BIN: the boot program loads both to 10000 (the kit's own place at 1000 is hidden by the boot ROM while it loads);
# this moves the kit there and starts it. a0 = "CARD" goes on to the kit.
	.option norvc
	.globl _start
_start:	auipc	t0, 0
	addi	t0, t0, 64			# the kit follows
	li	t1, 0x1000
	li	t2, 0xC000
1:	lw	t3, 0(t0)
	sw	t3, 0(t1)
	addi	t0, t0, 4
	addi	t1, t1, 4
	bltu	t1, t2, 1b
	fence.i
	.word	0x0000500F
	li	t1, 0x1000
	jr	t1
	.balign	64
