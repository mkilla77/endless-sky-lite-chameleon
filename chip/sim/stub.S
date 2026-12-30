# Boot stub and trap handler of the simulation (chip/sim/tb.cpp). Loaded at address 0; the test
# bench fills in the parameter words. System calls (ecall) go to the bench through 0xF0080000 (chip/rtl/io.sv: simulation only).
	.option norvc
	.section .text
	.globl _start
_start:
	j 1f
params:				# 0x04: gp, sp, a0, a1, entry
	.word 0, 0, 0, 0, 0
1:	la t0, trap
	csrw mtvec, t0
	li t0, 0x6000		# FPU on
	csrs mstatus, t0
	csrw fcsr, x0
	la t0, params
	lw gp, 0(t0)
	lw sp, 4(t0)
	lw a0, 8(t0)
	lw a1, 12(t0)
	lw t0, 16(t0)
	jr t0
	.balign 64
trap:
	csrw mscratch, t0
	lui t0, 0xF0080
	sw a0, 0(t0)
	sw a1, 4(t0)
	sw a2, 8(t0)
	sw a3, 12(t0)
	sw a4, 16(t0)
	sw a5, 20(t0)
	sw a7, 28(t0)		# the bench runs the call here
	lw a0, 32(t0)		# result
	lw t0, 36(t0)		# 1 if the call wrote to memory: drop the data cache
	beqz t0, 2f
	.word 0x0000500F
2:	csrr t0, mepc
	addi t0, t0, 4
	csrw mepc, t0
	csrr t0, mscratch
	mret
