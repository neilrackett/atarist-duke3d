| Copyright (C) 2026 Neil Rackett
| SPDX-License-Identifier: GPL-2.0-or-later
|
| The Atari's own view onto its screen's planes (halfview.c): boxes of
| 8-bit pixels into the eight interleaved planes of a TT's or a Falcon's
| 256 colours, for the 68030.
|
| void d030_halfc2p1(const uint8 *src, long sp, uint8 *dst, long dp,
|                    long groups, long rows)
| and d030_halfc2p2, d030_halfc2p4: the view at half the width. A group,
| 16 of the screen's pixels, is 8 of src's, each two across. Each of the
| rows, sp bytes apart, goes to 1, 2 or 4 of the screen's lines, dp bytes
| apart; groups and rows are at least 1. The 4 lines are a TT's alone,
| with dp 320.
|
| void d030_fullc2p4(...): the view at its whole width, 16 of src's
| pixels a group, each row to a TT's 4 lines: what STDL's conversion does
| for 1 line and 2.
|
| A group of 8 pixels is two longs. Five merges, each an exchange of
| fields between the two, bring them to where one long's odd bits are
| planes 0 and 1 and its even bits planes 2 and 3, and the other's planes
| 4 to 7; then each bit is doubled by merging a long with a copy of
| itself. The order of the merges is the shortest there is, found by
| trying all of them. The full width's is STDL's (its c2p_asm.h).
|
| The loop is STDL's too: a group's planes are parked in a3-a6 and stored
| among the next group's arithmetic, as the 68030 works on while it waits
| for a write. So a row's last group is stored during the next row's
| first, and the first stores of all, of nothing, go to the stack. All of
| it from label 1 to label 9 stays in the 256-byte instruction cache.

#define SYM_CAT2(a, b) a ## b
#define SYM_CAT(a, b) SYM_CAT2(a, b)
#define SYM(x) SYM_CAT(__USER_LABEL_PREFIX__, x)

	.text

| fields of the mask's width exchanged: ra's low ones with rb's high ones
	.macro	MERGE sh, ra, rb, mask
	move.l	\rb,%d7
	lsr.l	#\sh,%d7
	eor.l	\ra,%d7
	and.l	\mask,%d7
	eor.l	%d7,\ra
	.if	\sh == 1
	add.l	%d7,%d7
	.else
	lsl.l	#\sh,%d7
	.endif
	eor.l	%d7,\rb
	.endm

| ra = (A, B), rb = (C, D) by words: ra = (C, A), rb = (D, B)
	.macro	WORDS ra, rb
	swap	\rb
	move.w	\rb,%d7
	move.w	\ra,\rb
	move.w	%d7,\ra
	swap	\ra
	.endm

| b = z's odd bits, each twice; z = its even bits, each twice
	.macro	DOUBLE z, b
	move.l	\z,%d7
	lsr.l	#1,%d7
	eor.l	\z,%d7
	and.l	%d4,%d7
	move.l	\z,\b
	eor.l	%d7,\b
	add.l	%d7,%d7
	eor.l	%d7,\z
	.endm

| a long of the last group's planes to its lines, in two parts
	.macro	PUTA lines, r
	.if	\lines == 4
	move.l	\r,640(%a1)
	move.l	\r,640(%a2)
	.elseif	\lines == 2
	move.l	\r,(%a1)+
	.endif
	.endm
	.macro	PUTB lines, r
	.if	\lines == 4
	move.l	\r,(%a1)+
	move.l	\r,(%a2)+
	.elseif	\lines == 2
	move.l	\r,(%a2)+
	.else
	move.l	\r,(%a1)+
	.endif
	.endm

	.macro	HALFGROUP lines
	move.l	(%a0)+,%d0
	move.l	(%a0)+,%d1
	PUTA	\lines,%a3
	MERGE	8,%d0,%d1,#0x00FF00FF
	PUTB	\lines,%a3
	MERGE	2,%d0,%d1,%d5
	PUTA	\lines,%a4
	MERGE	1,%d1,%d0,%d4
	PUTB	\lines,%a4
	WORDS	%d1,%d0
	PUTA	\lines,%a5
	MERGE	4,%d1,%d0,#0x0F0F0F0F
	PUTB	\lines,%a5
	DOUBLE	%d0,%d2
	PUTA	\lines,%a6
	DOUBLE	%d1,%d3
	PUTB	\lines,%a6
	move.l	%d2,%a3
	move.l	%d0,%a4
	move.l	%d3,%a5
	move.l	%d1,%a6
	.endm

	.macro	FULLGROUP lines
	move.l	(%a0)+,%d0
	move.l	(%a0)+,%d1
	move.l	(%a0)+,%d2
	move.l	(%a0)+,%d3
	MERGE	4,%d0,%d1,#0x0F0F0F0F
	PUTA	\lines,%a3
	MERGE	4,%d2,%d3,#0x0F0F0F0F
	PUTB	\lines,%a3
	MERGE	8,%d0,%d2,#0x00FF00FF
	PUTA	\lines,%a4
	MERGE	8,%d1,%d3,#0x00FF00FF
	PUTB	\lines,%a4
	MERGE	1,%d0,%d2,%d4
	PUTA	\lines,%a5
	MERGE	1,%d1,%d3,%d4
	PUTB	\lines,%a5
	WORDS	%d0,%d2
	PUTA	\lines,%a6
	WORDS	%d1,%d3
	PUTB	\lines,%a6
	MERGE	2,%d0,%d2,%d5
	MERGE	2,%d1,%d3,%d5
	move.l	%d3,%a3
	move.l	%d1,%a4
	move.l	%d2,%a5
	move.l	%d0,%a6
	.endm

| The frame, from sp: the scratch the first stores go to (16 bytes, and
| 640 past them with 4 lines), then SKIPS, from a row's end in src to the
| next row; DSKIP, the same in dst; CORR, a1's move once a row's first
| group is worked out (from the scratch for the first row, DSKIP after);
| GM2, groups - 2 with the high word set, or 0 for a box a group wide.
| d6 runs from 0 for a row's first group, then from GM2 for the others:
| its high word says which has ended.
	.macro	C2P name, group, bytes, lines
	.if	\lines == 4
	.set	F, 656
	.else
	.set	F, 16
	.endif
	.set	ARG, F + 16 + 44 + 4
	.even
	.globl	\name
\name:
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	lea	-(F + 16)(%sp),%sp
	move.l	ARG+16(%sp),%d7		| groups
	.if	\bytes == 8
	lsl.l	#3,%d7
	.else
	lsl.l	#4,%d7
	.endif
	move.l	ARG+4(%sp),%d0		| sp
	sub.l	%d7,%d0
	move.l	%d0,F(%sp)
	move.l	ARG+16(%sp),%d7
	lsl.l	#4,%d7
	move.l	ARG+12(%sp),%d0		| dp
	.if	\lines >= 2
	add.l	%d0,%d0
	.endif
	.if	\lines == 4
	add.l	%d0,%d0
	.endif
	sub.l	%d7,%d0
	move.l	%d0,F+4(%sp)
	lea	16(%sp),%a1
	move.l	ARG+8(%sp),%d0		| dst
	sub.l	%a1,%d0
	move.l	%d0,F+8(%sp)
	move.l	ARG+16(%sp),%d0
	subq.l	#2,%d0
	bpl.s	5f
	moveq	#0,%d0
	bra.s	6f
5:	or.l	#0xFFFF0000,%d0
6:	move.l	%d0,F+12(%sp)
	move.l	ARG(%sp),%a0		| src
	move.l	%sp,%a1
	move.l	%sp,%a2
	move.l	#0x55555555,%d4
	move.l	#0x33333333,%d5
	moveq	#0,%d6
1:	\group	\lines
	dbra	%d6,1b
	tst.l	%d6
	bmi.s	4f
	adda.l	F+8(%sp),%a1
	.if	\lines >= 2
	move.l	%a1,%a2
	adda.l	ARG+12(%sp),%a2
	.endif
	move.l	F+12(%sp),%d6
	bne.w	1b
4:	subq.l	#1,ARG+20(%sp)		| rows
	beq.s	9f
	adda.l	F(%sp),%a0
	move.l	F+4(%sp),F+8(%sp)
	moveq	#0,%d6
	bra.w	1b
9:	PUTA	\lines,%a3
	PUTB	\lines,%a3
	PUTA	\lines,%a4
	PUTB	\lines,%a4
	PUTA	\lines,%a5
	PUTB	\lines,%a5
	PUTA	\lines,%a6
	PUTB	\lines,%a6
	lea	F+16(%sp),%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
	.endm

	C2P	SYM(d030_halfc2p1), HALFGROUP, 8, 1
	C2P	SYM(d030_halfc2p2), HALFGROUP, 8, 2
	C2P	SYM(d030_halfc2p4), HALFGROUP, 8, 4
	C2P	SYM(d030_fullc2p4), FULLGROUP, 16, 4

| void d030_halffill(const uint8 *src, uint8 *dst, uint8 *dst2, long groups)
|
| Groups (at least one) of the view at half the width, 8 of src's pixels
| each, doubled out into a row of the game's pixels, and another: dst2,
| which may be dst again.
	.even
	.globl	SYM(d030_halffill)
SYM(d030_halffill):
	move.l	4(%sp),%a0
	move.l	8(%sp),%a1
	movem.l	%d2-%d4/%a2,-(%sp)
	move.l	16+12(%sp),%a2
	move.l	16+16(%sp),%d4
	add.l	%d4,%d4
	subq.l	#1,%d4
	move.l	#0xFF00FF00,%d3
1:	move.l	(%a0)+,%d0		| abcd
	move.l	%d0,%d1
	and.l	%d3,%d0
	eor.l	%d0,%d1
	move.l	%d0,%d2
	lsr.l	#8,%d2
	or.l	%d2,%d0			| aacc
	move.l	%d1,%d2
	lsl.l	#8,%d2
	or.l	%d2,%d1			| bbdd
	move.l	%d0,%d2
	swap	%d0
	move.w	%d1,%d0			| ccdd
	swap	%d1
	move.w	%d1,%d2			| aabb
	move.l	%d2,(%a1)+
	move.l	%d2,(%a2)+
	move.l	%d0,(%a1)+
	move.l	%d0,(%a2)+
	dbra	%d4,1b
	movem.l	(%sp)+,%d2-%d4/%a2
	rts
