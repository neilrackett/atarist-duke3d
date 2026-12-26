| Copyright (C) 2026 Neil Rackett
| SPDX-License-Identifier: GPL-2.0-or-later
|
| The Build engine's walls and slopes for the 68030 (Atari TT and Falcon):
| the set-up of each column with its pixels' loop, both of them in the
| 68030's 256-byte instruction cache together, where engine.c's and
| draw.c's C fetched its set-up again for every column. The same pixels
| as the C. draw_030.S has the loops alone, which a 68000 runs too.

#define SYM_CAT2(a, b) a ## b
#define SYM_CAT(a, b) SYM_CAT2(a, b)
#define SYM(x) SYM_CAT(__USER_LABEL_PREFIX__, x)

	.text

| void d030_wallcols(struct d030_wall *w)
|
| wallscan and maskwallscan: cols columns, side by side, w as draw.h has
| it. A column's rows are from the lower of its two tops to the higher of
| its two bottoms; its shade, texels' column, place and step are the C's.
	.set	W_UWAL, 0
	.set	W_DWAL, 4
	.set	W_UM, 8
	.set	W_DM, 12
	.set	W_SWAL, 16
	.set	W_LWAL, 20
	.set	W_COLS, 24
	.set	W_Y0, 28
	.set	W_XPAN, 32
	.set	W_WIDTH, 36
	.set	W_ROWS, 40
	.set	W_XNICE, 44
	.set	W_YNICE, 48
	.set	W_TEX, 52
	.set	W_YSCALE, 56
	.set	W_ZD, 60
	.set	W_HORIZ, 64
	.set	W_VIS, 68
	.set	W_SHADE, 72
	.set	W_SHADEMAX, 76
	.set	W_PAL, 80
	.set	W_DEST, 84
	.set	W_BPL, 88
	.set	W_SHIFT, 92
	.set	W_MASKED, 96
	.even
	.globl	SYM(d030_wallcols)
SYM(d030_wallcols):
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	movem.l	(%a6),%a2-%a5
	move.l	W_SHIFT(%a6),%d2
	moveq	#0,%d7			| the column * 4
.Lwcol:
	move.w	W_Y0+2(%a6),%d4
	move.w	(%a4)+,%d3
	sub.w	%d4,%d3
	move.w	(%a5)+,%d5
	sub.w	%d4,%d5
	move.w	(%a2)+,%d0
	cmp.w	%d3,%d0
	bge.s	1f
	move.w	%d3,%d0
1:	move.w	(%a3)+,%d1
	cmp.w	%d1,%d5
	ble.s	2f
	move.w	%d1,%d5
2:	sub.w	%d0,%d5			| rows
	ble.w	.Lwnext
	ext.l	%d0
	move.l	W_SWAL(%a6),%a0
	move.l	(%a0,%d7.l),%d1
	move.l	%d1,%d6
	muls.l	W_VIS(%a6),%d3:%d6
	move.w	%d3,%d6
	swap	%d6			| mulscale16
	asr.l	#8,%d6
	add.l	W_SHADE(%a6),%d6
	bpl.s	3f
	moveq	#0,%d6
3:	cmp.l	W_SHADEMAX(%a6),%d6
	ble.s	4f
	move.l	W_SHADEMAX(%a6),%d6
4:	lsl.l	#8,%d6
	move.l	W_PAL(%a6),%a1
	add.l	%d6,%a1
	move.l	W_LWAL(%a6),%a0
	move.l	(%a0,%d7.l),%d3
	add.l	W_XPAN(%a6),%d3
	move.l	W_WIDTH(%a6),%d6
	cmp.l	%d6,%d3
	blt.s	6f
	tst.l	W_XNICE(%a6)
	beq.s	5f
	and.l	%d6,%d3
	bra.s	6f
5:	divsl.l	%d6,%d4:%d3
	move.l	%d4,%d3
6:	move.l	W_ROWS(%a6),%d6
	tst.l	W_YNICE(%a6)
	beq.s	7f
	lsl.l	%d6,%d3
	bra.s	8f
7:	muls.l	%d6,%d3
8:	move.l	W_TEX(%a6),%a0
	add.l	%d3,%a0
	muls.l	W_YSCALE(%a6),%d1	| the step
	move.l	%d0,%d3
	sub.l	W_HORIZ(%a6),%d3
	muls.l	%d1,%d3
	add.l	W_ZD(%a6),%d3		| the place
	move.l	W_BPL(%a6),%d6
	muls.w	%d6,%d0
	add.l	W_DEST(%a6),%d0
	move.l	%a5,W_DM(%a6)
	move.l	%d0,%a5
	move.l	%d3,%d0
	moveq	#0,%d4
	subq.w	#1,%d5
	tst.l	W_MASKED(%a6)
	bne.s	.Lwmpix
.Lwpix:
	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	move.b	(%a1,%d4.w),(%a5)
	add.l	%d6,%a5
	dbra	%d5,.Lwpix
.Lwdone:
	move.l	W_DM(%a6),%a5
.Lwnext:
	addq.l	#4,%d7
	addq.l	#1,W_DEST(%a6)
	subq.l	#1,W_COLS(%a6)
	bne.w	.Lwcol
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
.Lwmpix:
	subq.l	#1,%a1
1:	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	addq.b	#1,%d4
	beq.s	2f
	move.b	(%a1,%d4.w),(%a5)
2:	add.l	%d6,%a5
	dbra	%d5,1b
	bra.s	.Lwdone

| void d030_slopevlin(uint8 *dest, uint32 recip, intptr *pal, int32 count,
|                     uint32 u, uint32 v, int32 a, int32 step,
|                     const struct d030_slope *s)
|
| draw.c's slopevlin: a column of a sloped floor or ceiling, count pixels (at least
| one) from dest up, eight at a time between perspective divides, each
| pixel through a shade's palette of its own, pal[0], pal[-1] and on. a is
| the divisor and step its step a group: whole numbers whose sums all
| stay under 2^24, where a float holds them exactly (draw.c). recip is
| 1/a as krecipasm has it.
|
| The C's arithmetic to the bit, a.asm's: u and v step by registers whose
| low bytes hold something else, the pixels left in the group and the
| last pixel's colour. s is what doesn't change along a floor:
|  0 globalx3   4 globaly3   8 the u bits' mask  12 the texture
| 16 bytes a pixel down     20 u's shift         24 v's shift
	.even
	.globl	SYM(d030_slopevlin)
SYM(d030_slopevlin):
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	subq.l	#8,%sp
| from sp: the mask, the pixels left
	.set	SA, 8 + 44 + 4
	move.l	SA(%sp),%a5		| dest
	move.l	SA+8(%sp),%a1
	addq.l	#4,%a1			| the palettes, last first
	move.l	SA+12(%sp),4(%sp)
	move.l	SA+16(%sp),%d5		| u
	move.l	SA+20(%sp),%d4		| v
	move.l	SA+24(%sp),%a3		| a
	move.l	SA+28(%sp),%a4		| step
	move.l	SA+32(%sp),%a2
	move.l	8(%a2),(%sp)
	move.l	12(%a2),%a0
	move.l	16(%a2),%a6
	move.l	20(%a2),%d6
	move.l	24(%a2),%d7
.Lsgroup:
	move.l	%a3,%d2			| 1/a: its leading 11 bits looked up
	smi	%d3
	bpl.s	1f
	neg.l	%d2
1:	extb.l	%d3
	bfffo	%d2{#0:#0},%d0
	lsl.l	%d0,%d2
	bne.s	2f
	moveq	#-2,%d0			| 0's exponent as a float
2:	bfextu	%d2{#1:#11},%d2
	moveq	#28,%d1
	sub.l	%d0,%d1
	moveq	#31,%d0
	and.l	%d0,%d1
	lea	SYM(reciptable),%a2
	move.l	(%a2,%d2.l*4),%d0
	lsr.l	%d1,%d0
	eor.l	%d3,%d0
	add.l	%a4,%a3
	move.l	%d0,%d2
	sub.l	SA+4(%sp),%d0
	move.l	%d2,SA+4(%sp)
	move.l	SA+32(%sp),%a2
	move.l	%d0,%d1
	muls.l	(%a2)+,%d1
	muls.l	(%a2),%d0
	move.l	4(%sp),%d2
	moveq	#8,%d3
	sub.l	%d3,4(%sp)
	cmp.l	%d3,%d2
	bls.s	2f
	move.l	%d3,%d2
2:	move.b	%d2,%d1
.Lspix:
	move.l	%d5,%d3
	lsr.l	%d6,%d3
	move.l	%d4,%d2
	and.l	(%sp),%d3
	lsr.l	%d7,%d2
	add.l	%d1,%d5
	add.l	%d2,%d3
	add.l	%d0,%d4
	move.b	(%a0,%d3.l),%d2
	move.l	-(%a1),%a2
	move.b	(%a2,%d2.l),%d0
	move.b	%d0,(%a5)
	add.l	%a6,%a5
	subq.b	#1,%d1
	bne.s	.Lspix
	tst.l	4(%sp)
	bgt.w	.Lsgroup
	addq.l	#8,%sp
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
