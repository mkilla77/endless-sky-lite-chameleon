# Continues a saved moment of the emulator (board/emu/state.h) on the simulated chip. Loaded at address 0; the bench puts the table behind it, at 0x400:
# x0-x31, f0-f31, pc, mstatus, mie, mtvec, mscratch, fcsr, draw buffer, shown buffer, interrupt enable, control register, card register
	.option norvc
	.section .text
	.globl _start
_start:
	li	x31, 0x400
	li	t0, 0x6000
	csrs	mstatus, t0
	.irp	r, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31
	flw	f\r, 128 + \r * 4(x31)
	.endr
	lw	t0, 256(x31)
	csrw	mepc, t0
	lw	t0, 264(x31)
	csrw	mie, t0
	lw	t0, 268(x31)
	csrw	mtvec, t0
	lw	t0, 272(x31)
	csrw	mscratch, t0
	lw	t0, 276(x31)
	csrw	fcsr, t0
	li	t1, 0xF0000000
1:	lw	t0, 0x14(t1)		# after the reset the blitter fills its tables for a moment, and would miss a start
	sltiu	t0, t0, 600
	bnez	t0, 1b
	lw	t0, 280(x31)
	sw	t0, 0x08(t1)
	lw	t0, 284(x31)
	sw	t0, 0x0C(t1)
	lw	t0, 292(x31)
	sw	t0, 0x20(t1)
	li	t0, 15
	sw	t0, 0x3C(t1)
	lw	t0, 296(x31)
	sw	t0, 0x48(t1)
	lw	t0, 288(x31)
	sw	t0, 0x1C(t1)
	li	t0, 0x7880		# back with interrupts on, FPU on
	csrw	mstatus, t0
	.irp	r, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30
	lw	x\r, \r * 4(x31)
	.endr
	lw	x31, 124(x31)
	mret
