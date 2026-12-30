# Start of the test kit (kit.c), the change into the game and back, and the game's traps. Loaded at 1000, stack from FE00 down.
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

	.text
# enter(gp, sp, a0, a1, pc): starts the game; comes back through leaveHere when it ends
	.globl enter
enter:	addi	sp, sp, -64
	sw	ra, 0(sp)
	sw	s0, 4(sp)
	sw	s1, 8(sp)
	sw	s2, 12(sp)
	sw	s3, 16(sp)
	sw	s4, 20(sp)
	sw	s5, 24(sp)
	sw	s6, 28(sp)
	sw	s7, 32(sp)
	sw	s8, 36(sp)
	sw	s9, 40(sp)
	sw	s10, 44(sp)
	sw	s11, 48(sp)
	sw	gp, 52(sp)
	sw	tp, 56(sp)
	la	t0, leaveSp
	sw	sp, 0(t0)
	mv	gp, a0
	mv	sp, a1
	mv	a0, a2
	mv	a1, a3
	jr	a4
	.globl leaveHere
leaveHere:
	lw	ra, 0(sp)
	lw	s0, 4(sp)
	lw	s1, 8(sp)
	lw	s2, 12(sp)
	lw	s3, 16(sp)
	lw	s4, 20(sp)
	lw	s5, 24(sp)
	lw	s6, 28(sp)
	lw	s7, 32(sp)
	lw	s8, 36(sp)
	lw	s9, 40(sp)
	lw	s10, 44(sp)
	lw	s11, 48(sp)
	lw	gp, 52(sp)
	lw	tp, 56(sp)
	addi	sp, sp, 64
	ret

# A trap out of the game: a system call or a mark (ebreak). The kit's C code uses no floating point, so only whole-number registers are saved.
	.balign	64
	.globl trapEntry
trapEntry:
	csrw	mscratch, sp
	la	sp, leaveSp
	lw	sp, 0(sp)
	addi	sp, sp, -80
	sw	a0, 0(sp)
	sw	a1, 4(sp)
	sw	a2, 8(sp)
	sw	a3, 12(sp)
	sw	a4, 16(sp)
	sw	a5, 20(sp)
	sw	a6, 24(sp)
	sw	a7, 28(sp)
	sw	t0, 32(sp)
	sw	t1, 36(sp)
	sw	t2, 40(sp)
	sw	t3, 44(sp)
	sw	t4, 48(sp)
	sw	t5, 52(sp)
	sw	t6, 56(sp)
	sw	ra, 60(sp)
	csrr	t0, mscratch
	sw	t0, 64(sp)
	mv	a0, sp
	csrr	a1, mcause
	csrr	a2, mepc
	call	trap
	csrr	t0, mepc
	addi	t0, t0, 4
	csrw	mepc, t0
	lw	a0, 0(sp)
	lw	a1, 4(sp)
	lw	a2, 8(sp)
	lw	a3, 12(sp)
	lw	a4, 16(sp)
	lw	a5, 20(sp)
	lw	a6, 24(sp)
	lw	a7, 28(sp)
	lw	t0, 32(sp)
	lw	t1, 36(sp)
	lw	t2, 40(sp)
	lw	t3, 44(sp)
	lw	t4, 48(sp)
	lw	t5, 52(sp)
	lw	t6, 56(sp)
	lw	ra, 60(sp)
	lw	sp, 64(sp)
	mret

# window(n, later, from, end, rounds, res): see kit.c. The first pass stays in the middle position (its steps go to a register that does not
# exist) and brings all of the code into the code cache; the second pass moves the clock and runs from there. No loads or stores but the test's.
	.balign	32
	.globl window
window:	addi	sp, sp, -48
	sw	s0, 0(sp)
	sw	s1, 4(sp)
	sw	s2, 8(sp)
	sw	s3, 12(sp)
	sw	s4, 16(sp)
	sw	s5, 20(sp)
	sw	s6, 24(sp)
	sw	s7, 28(sp)
	sw	s8, 32(sp)
	sw	s9, 36(sp)
	sw	s10, 40(sp)
	sw	s11, 44(sp)
	li	s0, 0xF0000050		# the clock's register
	addi	s1, s0, 12		# where the steps go in the first pass
	li	s2, 1			# steps, rounds and pass
	li	s3, 1
	li	s4, 0
	slli	s5, a1, 1		# one step there
	ori	s5, s5, 1
	xori	s6, s5, 2		# one step back
	li	s7, 0x9E3779B1
	.balign	32
wpass:	li	s8, 0			# errors, wrong bits, address
	li	s9, 0
	li	s10, 0
	mv	t0, s2
1:	beqz	t0, 2f
	sw	s5, 0(s1)
3:	lw	t1, 0(s0)
	andi	t1, t1, 256
	bnez	t1, 3b
	addi	t0, t0, -1
	j	1b
2:	li	s11, 0
wround:	mv	t0, a2			# noise
4:	add	t1, t0, s11
	mul	t1, t1, s7
	srli	t2, t1, 13
	xor	t1, t1, t2
	sw	t1, 0(t0)
	addi	t0, t0, 4
	bltu	t0, a3, 4b
	.word	0x0000500F
	mv	t0, a2
5:	add	t1, t0, s11
	mul	t1, t1, s7
	srli	t2, t1, 13
	xor	t1, t1, t2
	lw	t3, 0(t0)
	xor	t3, t3, t1
	beqz	t3, 6f
	addi	s8, s8, 1
	or	s9, s9, t3
	mv	s10, t0
6:	addi	t0, t0, 4
	bltu	t0, a3, 5b
	mv	t0, a2			# all lines change with every word
7:	slli	t1, t0, 29
	srai	t1, t1, 31
	sw	t1, 0(t0)
	addi	t0, t0, 4
	bltu	t0, a3, 7b
	.word	0x0000500F
	mv	t0, a2
8:	slli	t1, t0, 29
	srai	t1, t1, 31
	lw	t3, 0(t0)
	xor	t3, t3, t1
	beqz	t3, 9f
	addi	s8, s8, 1
	or	s9, s9, t3
	mv	s10, t0
9:	addi	t0, t0, 4
	bltu	t0, a3, 8b
	addi	s11, s11, 1
	bltu	s11, s3, wround
	mv	t0, s2
1:	beqz	t0, 2f
	sw	s6, 0(s1)
3:	lw	t1, 0(s0)
	andi	t1, t1, 256
	bnez	t1, 3b
	addi	t0, t0, -1
	j	1b
2:	bnez	s4, 4f
	li	s4, 1
	mv	s1, s0
	mv	s2, a0
	mv	s3, a4
	j	wpass
4:	sw	s8, 0(a5)		# back in the middle: the memory works again
	sw	s9, 4(a5)
	sw	s10, 8(a5)
	lw	s0, 0(sp)
	lw	s1, 4(sp)
	lw	s2, 8(sp)
	lw	s3, 12(sp)
	lw	s4, 16(sp)
	lw	s5, 20(sp)
	lw	s6, 24(sp)
	lw	s7, 28(sp)
	lw	s8, 32(sp)
	lw	s9, 36(sp)
	lw	s10, 40(sp)
	lw	s11, 44(sp)
	addi	sp, sp, 48
	ret

	.section .sbss
	.balign 4
	.globl leaveSp
leaveSp: .word 0
