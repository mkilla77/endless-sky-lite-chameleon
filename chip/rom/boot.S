# Boot program (2 KB ROM): shows a test picture, checks that it stands in the SDRAM, loads and starts ESLITE.BIN from an SD card (card.c) or, when
# that does not work, waits for a program from the PC (USB).
# What can be seen without a PC: green LED blinks = CPU and clocks; colour bars = SDRAM, scan-out, VGA; red LED = the SDRAM gave back
# something else than was written, or there is a card but the program could not be loaded from it (the LED blinks); drive LED = it reads the card.
#
# Boot page, for the PC tool (board/es.py):
#   FF00 "ESL1"   FF04 "BOOT"   FF08 build number   FF0C counter, goes up while waiting   FF10 wrong words in the test picture
#   FF14 the first wrong address   FF18 what was read there   FF1C what was written
#   FF20 what the card said: 0 not asked, 1 no card, 2-10 see card.c (5 reading failed, 6 no FAT32, 7 no ESLITE.BIN, 8 not a program, 9 file too short, 10 wrong checksum)
#   FF4C "STAY": the PC wants the board, the card is not read this time. The left button held down does the same.
#   FF40 start word "ESGO": the PC writes it last, this program clears it first   FF44 start address   FF48 value for a0
# The memory from 10000 on is left alone, except for the first screen.
# Only the code comes from the ROM: loads go to the SDRAM, so there is no constant data in here.
	.equ SCREEN, 0x1D90000
	.section .text
	.globl _start
_start:	lui	s0, 0xF0000		# registers
	li	s2, 0xFF00		# boot page
	sw	x0, 0x40(s2)		# an old start word must not start a crashed program again
	sw	x0, 0x04(s2)
	li	s3, SCREEN
	li	s7, 0			# wrong words
	li	s8, 0			# 0: write the picture, 1: compare it
	sw	x0, 0x10(s2)
	sw	x0, 0x14(s2)
	li	t0, 1600000		# a picture that was being drawn when the CPU was stopped gets 0.2 s to end, else it would paint over this one
blit:	lw	t1, 0x04(s0)
	andi	t1, t1, 1
	beqz	t1, pic
	addi	t0, t0, -1
	bnez	t0, blit

	# The picture, 400 words of two pixels per line: a white frame (one line, one word at the sides); 8 colour bars of 100 pixels
	# (lines 1-399); ramps of 32 steps of 24 pixels for red, green, blue and grey (50 lines each).
pic:	mv	a0, s3
	li	s4, 0			# line
	li	t6, 400
line:	li	s5, 400			# words left in the line
	li	a6, -1			# number of the bar or step; -1: the frame
	li	a7, 50			# its width in words
	blt	s4, t6, part
	li	a7, 12
part:	li	a4, 0x7FFF		# white
	li	a5, 1
	bltz	a6, 5f
	beq	s5, a5, 5f
	addi	a5, s5, -1		# the last word is frame
	bltu	a5, a7, 1f
	mv	a5, a7
1:	beqz	s4, 5f
	li	t1, 599
	beq	s4, t1, 5f
	li	t1, 31
	bgt	a6, t1, 5f		# right of the ramps
	bge	s4, t6, 2f
	xori	t1, a6, 7		# bars: white, yellow, cyan, green, magenta, red, blue, black
	andi	t0, t1, 2
	snez	t0, t0			# red = bit 1
	slli	t2, t0, 10
	andi	t0, t1, 4
	snez	t0, t0			# green = bit 2
	slli	t0, t0, 5
	or	t2, t2, t0
	andi	t0, t1, 1		# blue = bit 0
	or	t2, t2, t0
	slli	a4, t2, 5		# times 31
	sub	a4, a4, t2
	j	5f
2:	li	t1, 450
	slli	a4, a6, 10		# red
	blt	s4, t1, 5f
	li	t1, 500
	slli	a4, a6, 5		# green
	blt	s4, t1, 5f
	li	t1, 550
	mv	a4, a6			# blue
	blt	s4, t1, 5f
	slli	t1, a6, 5		# grey
	or	a4, a4, t1
	slli	t1, a6, 10
	or	a4, a4, t1
5:	slli	t1, a4, 16
	or	a4, a4, t1
	sub	s5, s5, a5
	addi	a6, a6, 1
	bnez	s8, 7f
6:	sw	a4, 0(a0)
	addi	a0, a0, 4
	addi	a5, a5, -1
	bnez	a5, 6b
	j	9f
7:	lw	t0, 0(a0)
	addi	a0, a0, 4
	bne	t0, a4, 8f
10:	addi	a5, a5, -1
	bnez	a5, 7b
	j	9f
8:	addi	s7, s7, 1
	li	t1, 1
	bne	s7, t1, 10b		# only the first one is kept
	addi	t1, a0, -4
	sw	t1, 0x14(s2)
	sw	t0, 0x18(s2)
	sw	a4, 0x1C(s2)
	j	10b
9:	bnez	s5, part
	addi	s4, s4, 1
	li	t0, 600
	blt	s4, t0, line
	bnez	s8, done
	sw	s3, 0x0C(s0)		# show it
	.word	0x0000500F		# throw the data cache away, so that the comparison reads the SDRAM
	li	s8, 1
	j	pic

done:	sw	s7, 0x10(s2)
	snez	s6, s7
	slli	s6, s6, 2		# red LED
	lw	t0, 0x58(s0)		# build number
	sw	t0, 0x08(s2)
	li	t0, 0x314C5345		# "ESL1"
	sw	t0, 0x00(s2)
	li	t0, 0x544F4F42		# "BOOT"
	sw	t0, 0x04(s2)
	li	t1, 0x59415453		# "STAY"
	.word	0x0000500F
	lw	t2, 0x4C(s2)
	sw	x0, 0x4C(s2)
	li	s10, 0
	beq	t2, t1, 11f
	lw	t2, 0x30(s0)		# buttons, 0 = pressed
	andi	t2, t2, 1
	beqz	t2, 11f
	li	sp, 0xFE00
	ori	t0, s6, 8
	sw	t0, 0x20(s0)
	call	card			# uses no s registers but saves them, so ours stay
	mv	t2, a0
	mv	a0, a1
	li	t0, 16
	bgeu	t2, t0, go
	mv	s10, t2
11:	sw	s10, 0x20(s2)
	sltiu	s10, s10, 2		# 1 = no card: nothing to complain about
	xori	s10, s10, 1
	slli	s10, s10, 1
	li	s1, 0x4F475345		# "ESGO"
	li	s9, 0
wait:	addi	s9, s9, 1
	sw	s9, 0x0C(s2)
	lw	t0, 0x14(s0)		# microseconds
	srli	t0, t0, 18
	andi	t0, t0, 2
	or	t0, t0, s6
	xori	t1, t0, 2		# the red LED blinks against the green one
	and	t1, t1, s10
	slli	t1, t1, 1
	or	t0, t0, t1
	sw	t0, 0x20(s0)		# green LED blinks
	.word	0x0000500F		# the PC writes past the data cache
	lw	t1, 0x40(s2)
	bne	t1, s1, wait
	lw	t2, 0x44(s2)
	lw	a0, 0x48(s2)
	sw	x0, 0x40(s2)
go:	sw	x0, 0x04(s2)		# no longer in the boot program
	addi	t0, s6, 1		# boot ROM off, green LED off
	fence.i
	.option norvc
	.balign	32			# one line of the code cache: still there when the ROM is off
	sw	t0, 0x20(s0)
	lw	t0, 0x20(s0)		# the jump waits for this answer: the ROM hides 0-1FFF until the write has arrived
	and	t0, t0, x0
	add	t2, t2, t0
	jr	t2
