| Copyright (C) 2026 Neil Rackett
| SPDX-License-Identifier: GPL-2.0-or-later
|
| File: m68000_math.S
| Description: Build's 64-bit fixed point (fixedPoint_math.h's mulscale,
| scale, divscale) for the 68000, which multiplies 16 bits by 16 and
| divides 32 by 16. gcc calls libgcc's 64 by 64 __muldi3 and __divdi3 for
| them, some 770 and 4,700 cycles each; these take 150 to 350, and give
| what the C gives.
|
| C's names through SYM: a.out's with a leading underscore (gcc 4.6),
| ELF's without (gcc 13).

#define SYM_CAT2(a, b) a ## b
#define SYM_CAT(a, b) SYM_CAT2(a, b)
#define SYM(x) SYM_CAT(__USER_LABEL_PREFIX__, x)

	.text

| int64_t m68k_smul64(int32_t a, int32_t b)
|
| a * b, all 64 bits (in d0 the high long, in d1 the low, as gcc returns
| them): the magnitudes' product in 16-bit halves, one multiply when both
| fit 16 bits, four when not, then the sign.
	.even
	.globl	SYM(m68k_smul64)
SYM(m68k_smul64):
	movem.l	%d2-%d4,-(%sp)
	move.l	16(%sp),%d0		| a
	move.l	20(%sp),%d1		| b
	move.l	%d0,%d2
	eor.l	%d1,%d2
	move.l	%d2,%a0			| the product's sign, bit 31
	tst.l	%d0
	bpl.s	1f
	neg.l	%d0
1:	tst.l	%d1
	bpl.s	2f
	neg.l	%d1
2:	move.l	%d0,%d2
	or.l	%d1,%d2
	swap	%d2
	tst.w	%d2
	bne.s	3f
	mulu.w	%d0,%d1			| both under 65536: al bl
	moveq	#0,%d0
	bra.s	8f
3:	move.l	%d0,%d2
	swap	%d2			| ah
	move.l	%d1,%d3
	swap	%d3			| bh
	move.w	%d2,%d4
	mulu.w	%d3,%d4			| ah bh, the high long
	mulu.w	%d1,%d2			| ah bl
	mulu.w	%d0,%d3			| al bh
	mulu.w	%d1,%d0			| al bl, the low long
	moveq	#0,%d1
	add.l	%d3,%d2			| the middle, 33 bits
	addx.w	%d1,%d1
	swap	%d1
	add.l	%d1,%d4			| its 33rd bit, bit 48
	move.l	%d2,%d1
	clr.w	%d1
	swap	%d1			| the middle's high half
	swap	%d2
	clr.w	%d2			| its low half, up 16
	add.l	%d2,%d0
	addx.l	%d1,%d4
	move.l	%d0,%d1
	move.l	%d4,%d0
8:	move.l	%a0,%d2
	bpl.s	9f
	neg.l	%d1
	negx.l	%d0
9:	movem.l	(%sp)+,%d2-%d4
	rts

| int32_t m68k_div64(int64_t n, int32_t d)
|
| (int32_t)(n / d), truncated toward 0 as C's. When the quotient fits
| 32 bits: by a divisor under 65536 two divu.w; by a larger, a bit at a
| time. Otherwise (and d 0) libgcc's __divdi3, as the C was.
	.even
	.globl	SYM(m68k_div64)
SYM(m68k_div64):
	movem.l	%d2-%d3,-(%sp)
	move.l	12(%sp),%d0		| n, high
	move.l	16(%sp),%d1		| n, low
	move.l	20(%sp),%d2		| d
	beq.s	.Lslow
	move.l	%d0,%d3
	eor.l	%d2,%d3
	move.l	%d3,%a0			| the quotient's sign, bit 31
	tst.l	%d0
	bpl.s	1f
	neg.l	%d1
	negx.l	%d0
1:	tst.l	%d2
	bpl.s	2f
	neg.l	%d2
2:	cmp.l	%d2,%d0
	bcc.s	.Lslow			| the quotient over 32 bits
	cmp.l	#0xFFFF,%d2
	bhi.s	.Lbig
	swap	%d0			| the high long's low half (its high is 0)
	swap	%d1
	move.w	%d1,%d0
	divu.w	%d2,%d0			| the quotient's high half
	move.w	%d0,%d3
	swap	%d1
	move.w	%d1,%d0			| after the remainder
	divu.w	%d2,%d0			| its low half
	swap	%d3
	move.w	%d0,%d3
	move.l	%d3,%d0
	bra.s	.Lsign
.Lbig:	moveq	#31,%d3
3:	add.l	%d1,%d1
	addx.l	%d0,%d0
	bcs.s	4f
	cmp.l	%d2,%d0
	bcs.s	5f
4:	sub.l	%d2,%d0
	addq.w	#1,%d1
5:	dbra	%d3,3b
	move.l	%d1,%d0
.Lsign:	move.l	%a0,%d3
	bpl.s	6f
	neg.l	%d0
6:	movem.l	(%sp)+,%d2-%d3
	rts
.Lslow:	move.l	20(%sp),%d2
	move.l	%d2,%d3
	add.l	%d3,%d3
	subx.l	%d3,%d3			| d's sign, a long
	move.l	%d2,-(%sp)
	move.l	%d3,-(%sp)
	move.l	24(%sp),-(%sp)		| n, low
	move.l	24(%sp),-(%sp)		| n, high
	jsr	SYM(__divdi3)
	lea	16(%sp),%sp
	move.l	%d1,%d0			| the low long
	movem.l	(%sp)+,%d2-%d3
	rts
