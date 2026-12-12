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
| 32 bits: by a divisor under 65536 two divu.w; by a larger, two 16-bit
| digits as Knuth's algorithm D has them, each guessed by a divu.w by the
| divisor's top 16 bits once it is shifted up to bit 31, and put right
| (at most twice, his theorem B); one digit when the quotient fits 16
| bits, as scale()'s in the collision mostly do. Otherwise (and d 0)
| libgcc's __divdi3, as the C was.
| m68k_div64's digit: the 48 bits of d0 and d1's low word by d2 (bit 31
| set), d0 under d2, d4's low word d2's top half. The quotient into d3's
| low word, the remainder into d0; d5 used.
	.macro	DIGIT n
	move.l	%d0,%d5
	swap	%d5
	cmp.w	%d4,%d5
	bcc.s	.Lover\n		| the guess past 16 bits: 65536, too many
	divu.w	%d4,%d0			| the guess, under its remainder
	move.w	%d0,%d3
	move.w	%d1,%d0			| the remainder, then the next word
	move.w	%d3,%d5
	mulu.w	%d2,%d5			| less the guess by d's low half
	sub.l	%d5,%d0
	bcc.s	.Ldone\n
.Lfix\n:
	subq.w	#1,%d3			| under 0: one fewer
	add.l	%d2,%d0
	bcc.s	.Lfix\n
	bra.s	.Ldone\n
.Lover\n:
	clr.w	%d3			| 65536 of d off (d0's high word is d's)
	swap	%d0
	move.w	%d1,%d0
	move.w	%d2,%d5
	swap	%d5
	clr.w	%d5
	sub.l	%d5,%d0
	bra.s	.Lfix\n
.Ldone\n:
	.endm

	.even
	.globl	SYM(m68k_div64)
SYM(m68k_div64):
	movem.l	%d2-%d5,-(%sp)
	move.l	20(%sp),%d0		| n, high
	move.l	24(%sp),%d1		| n, low
	move.l	28(%sp),%d2		| d
	beq	.Ldslow
	lea	.Ldslow(%pc),%a1	| a quotient past 32 bits: libgcc's
	move.l	%d0,%d3
	eor.l	%d2,%d3
	move.l	%d3,%a0			| the quotient's sign, bit 31
	tst.l	%d0
	bpl.s	1f
	neg.l	%d1
	negx.l	%d0
1:	tst.l	%d2
	bpl.s	.Ludiv
	neg.l	%d2
| the magnitudes' division, m68k_div64's and m68k_scale's: n in d0 (high)
| and d1, d in d2 (not 0), the sign in a0's bit 31; a quotient past 32
| bits to (a1)
.Ludiv:	cmp.l	%d2,%d0
	bcc.s	.Lpast			| the quotient over 32 bits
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
	bra	.Lsign
.Lpast:	jmp	(%a1)
.Lbig:	| d up to bit 31 and n with it, 8, 4, 2 and 1 at a time: still
	| n's high long under d, and n under 2^64
	cmp.l	#0x00FFFFFF,%d2
	bhi.s	3f
	lsl.l	#8,%d2
	lsl.l	#8,%d0
	rol.l	#8,%d1
	move.b	%d1,%d0
	clr.b	%d1
3:	cmp.l	#0x0FFFFFFF,%d2
	bhi.s	3f
	lsl.l	#4,%d2
	lsl.l	#4,%d0
	rol.l	#4,%d1
	moveq	#15,%d3
	and.b	%d1,%d3
	or.b	%d3,%d0
	eor.b	%d3,%d1
3:	cmp.l	#0x3FFFFFFF,%d2
	bhi.s	3f
	lsl.l	#2,%d2
	lsl.l	#2,%d0
	rol.l	#2,%d1
	moveq	#3,%d3
	and.b	%d1,%d3
	or.b	%d3,%d0
	eor.b	%d3,%d1
3:	tst.l	%d2
	bmi.s	3f
	add.l	%d2,%d2
	add.l	%d1,%d1
	addx.l	%d0,%d0
3:	move.l	%d2,%d4
	swap	%d4			| d's top 16 bits, 0x8000 or more
	swap	%d1
	| n's top 48 bits (d0, then d1's high word) under d: the quotient's
	| high digit 0, and those 48 bits the remainder, in a long
	move.l	%d0,%d5
	swap	%d5
	tst.w	%d5
	bne.s	.Ltwo
	move.w	%d1,%d5
	cmp.l	%d2,%d5
	bcc.s	.Ltwo
	move.l	%d5,%d0
	moveq	#0,%d3
	swap	%d1
	DIGIT	3
	move.l	%d3,%d0
	bra.s	.Lsign
	| the high digit: n's top 48 bits by d
.Ltwo:	DIGIT	1
	| the low digit: the remainder and d1's low word by d
	swap	%d3			| the high digit up
	swap	%d1
	DIGIT	2
	move.l	%d3,%d0
.Lsign:	move.l	%a0,%d3
	bpl.s	6f
	neg.l	%d0
6:	movem.l	(%sp)+,%d2-%d5
	rts
.Ldslow:
	move.l	28(%sp),%d2
	move.l	%d2,%d3
	add.l	%d3,%d3
	subx.l	%d3,%d3			| d's sign, a long
	move.l	%d2,-(%sp)
	move.l	%d3,-(%sp)
	move.l	32(%sp),-(%sp)		| n, low
	move.l	32(%sp),-(%sp)		| n, high
	jsr	SYM(__divdi3)
	lea	16(%sp),%sp
	move.l	%d1,%d0			| the low long
	movem.l	(%sp)+,%d2-%d5
	rts

| int32_t m68k_scale(int32_t a, int32_t b, int32_t c)
|
| scale()'s (int32_t)((int64_t)a * b / c), as m68k_div64(m68k_smul64(a,
| b), c) gives it, in one call: the magnitudes' product in one mulu.w when
| both fit 16 bits, two when one does, four when neither, then
| m68k_div64's division. A quotient past 32 bits, or c 0, takes the two
| calls.
	.even
	.globl	SYM(m68k_scale)
SYM(m68k_scale):
	movem.l	%d2-%d5,-(%sp)
	move.l	20(%sp),%d0		| a
	move.l	24(%sp),%d1		| b
	move.l	28(%sp),%d2		| c
	beq	.Lsslow
	lea	.Lsslow(%pc),%a1
	move.l	%d0,%d3
	eor.l	%d1,%d3
	eor.l	%d2,%d3
	move.l	%d3,%a0			| the quotient's sign, bit 31
	tst.l	%d0
	bpl.s	1f
	neg.l	%d0
1:	tst.l	%d1
	bpl.s	2f
	neg.l	%d1
2:	tst.l	%d2
	bpl.s	3f
	neg.l	%d2
3:	cmp.l	%d1,%d0
	bls.s	4f
	exg	%d0,%d1			| d0 the smaller
4:	move.l	%d0,%d3
	swap	%d3
	tst.w	%d3
	bne.s	.Lfour			| both past 16 bits
	move.l	%d1,%d3
	swap	%d3			| bh
	tst.w	%d3
	bne.s	5f
	mulu.w	%d0,%d1			| both under 65536
	moveq	#0,%d0
	bra	.Ludiv
5:	mulu.w	%d0,%d3			| a bh
	mulu.w	%d0,%d1			| a bl, the low long
	move.l	%d3,%d0
	clr.w	%d0
	swap	%d0			| a bh's high half, the high long
	swap	%d3
	clr.w	%d3			| its low half, up 16
	add.l	%d3,%d1
	moveq	#0,%d3
	addx.l	%d3,%d0
	bra	.Ludiv
.Lfour:	move.l	%d0,%d5
	swap	%d5			| ah
	move.l	%d1,%d3
	swap	%d3			| bh
	move.w	%d5,%d4
	mulu.w	%d3,%d4			| ah bh, the high long
	mulu.w	%d1,%d5			| ah bl
	mulu.w	%d0,%d3			| al bh
	mulu.w	%d1,%d0			| al bl, the low long
	moveq	#0,%d1
	add.l	%d3,%d5			| the middle, 33 bits
	addx.w	%d1,%d1
	swap	%d1
	add.l	%d1,%d4			| its 33rd bit, bit 48
	move.l	%d5,%d1
	clr.w	%d1
	swap	%d1			| the middle's high half
	swap	%d5
	clr.w	%d5			| its low half, up 16
	add.l	%d5,%d0
	addx.l	%d1,%d4
	move.l	%d0,%d1
	move.l	%d4,%d0
	bra	.Ludiv
.Lsslow:
	move.l	24(%sp),-(%sp)		| b
	move.l	24(%sp),-(%sp)		| a
	jsr	SYM(m68k_smul64)
	addq.l	#8,%sp
	move.l	28(%sp),-(%sp)		| c
	move.l	%d1,-(%sp)		| n, low
	move.l	%d0,-(%sp)		| n, high
	jsr	SYM(m68k_div64)
	lea	12(%sp),%sp
	movem.l	(%sp)+,%d2-%d5
	rts

| int32_t __mulsi3(int32_t a, int32_t b)
|
| libgcc's, which gcc calls for each 32-bit multiply on a 68000, takes
| three 16-bit multiplies, about 250 cycles. The game's are mostly of
| coordinates' differences, which fit 16 bits: then one muls.w, about 140.
| Otherwise libgcc's three: a's high word by b's low, a's low by b's
| high, their sum's low word up, and the low words' product.
	.even
	.globl	SYM(__mulsi3)
SYM(__mulsi3):
	move.l	4(%sp),%d0		| a
	move.l	8(%sp),%d1		| b
	movea.w	%d0,%a0
	cmpa.l	%d0,%a0
	bne.s	1f
	movea.w	%d1,%a0
	cmpa.l	%d1,%a0
	bne.s	1f
	muls.w	%d1,%d0
	rts
1:	move.w	4(%sp),%d0		| a's high word
	mulu.w	10(%sp),%d0		| by b's low
	move.w	6(%sp),%d1		| a's low word
	mulu.w	8(%sp),%d1		| by b's high
	add.w	%d1,%d0
	swap	%d0
	clr.w	%d0
	move.w	6(%sp),%d1
	mulu.w	10(%sp),%d1		| the low words
	add.l	%d1,%d0
	rts
