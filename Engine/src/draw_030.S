| Copyright (C) 2026 Neil Rackett
| SPDX-License-Identifier: GPL-2.0-or-later
|
| The Build engine's texture loops for the 68030 (Atari TT and Falcon),
| in place of draw.c's C, which is Ken Silverman's a.asm put back into C.
| Each draws the same pixels as the C: the texel index is the C's
| (vplc >> shift), not an approximation. The C wrappers in draw.c pass
| draw.c's own settings (the shift, the bytes a line) as arguments.
|
| Each loop is short enough to stay in the 68030's 256-byte instruction
| cache, and keeps everything it uses in registers. A texel is read into
| a register whose upper bytes are kept clear, so it indexes the palette
| as a word.
|
| C's names through SYM: a.out's with a leading underscore (gcc 4.6),
| ELF's without (gcc 13).

#define SYM_CAT2(a, b) a ## b
#define SYM_CAT(a, b) SYM_CAT2(a, b)
#define SYM(x) SYM_CAT(__USER_LABEL_PREFIX__, x)

	.text

| void d030_vline4(int32 rows, uint8 *dest, int32 bpl, int32 shift)
|
| vlineasm4: four columns side by side from dest, rows each (at least
| one), column i from bufplce[i] through palookupoffse[i], its place
| vplce[i] stepping by vince[i] and written back after.
	.even
	.globl	SYM(d030_vline4)
SYM(d030_vline4):
	movem.l	%d2-%d7/%a2-%a5,-(%sp)
	move.l	44(%sp),%a4		| rows
	move.l	48(%sp),%a5		| dest
	move.l	52(%sp),%d6		| bytes a line
	move.l	56(%sp),%d2		| shift
	moveq	#0,%d7			| column * 4
	moveq	#0,%d4			| texel, upper bytes clear
.Lv4col:
	lea	SYM(vplce),%a3
	move.l	(%a3,%d7.l),%d0
	lea	SYM(vince),%a3
	move.l	(%a3,%d7.l),%d1
	lea	SYM(bufplce),%a3
	move.l	(%a3,%d7.l),%a0
	lea	SYM(palookupoffse),%a3
	move.l	(%a3,%d7.l),%a1
	move.l	%d7,%d3
	lsr.l	#2,%d3
	lea	(%a5,%d3.l),%a2		| dest + column
	move.l	%a4,%d5
	subq.l	#1,%d5
.Lv4pix:
	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	move.b	(%a1,%d4.w),(%a2)
	add.l	%d6,%a2
	dbra	%d5,.Lv4pix
	lea	SYM(vplce),%a3
	move.l	%d0,(%a3,%d7.l)
	addq.l	#4,%d7
	cmp.l	#16,%d7
	bne.s	.Lv4col
	movem.l	(%sp)+,%d2-%d7/%a2-%a5
	rts

| void d030_mvline4(int32 rows, uint8 *dest, int32 bpl, int32 shift)
|
| mvlineasm4: vlineasm4 with texel 255 left undrawn (masked walls).
	.even
	.globl	SYM(d030_mvline4)
SYM(d030_mvline4):
	movem.l	%d2-%d7/%a2-%a5,-(%sp)
	move.l	44(%sp),%a4
	move.l	48(%sp),%a5
	move.l	52(%sp),%d6
	move.l	56(%sp),%d2
	moveq	#0,%d7
	moveq	#0,%d4
.Lm4col:
	lea	SYM(vplce),%a3
	move.l	(%a3,%d7.l),%d0
	lea	SYM(vince),%a3
	move.l	(%a3,%d7.l),%d1
	lea	SYM(bufplce),%a3
	move.l	(%a3,%d7.l),%a0
	lea	SYM(palookupoffse),%a3
	move.l	(%a3,%d7.l),%a1
	subq.l	#1,%a1			| the texel comes plus one
	move.l	%d7,%d3
	lsr.l	#2,%d3
	lea	(%a5,%d3.l),%a2
	move.l	%a4,%d5
	subq.l	#1,%d5
.Lm4pix:
	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	addq.b	#1,%d4			| 255 becomes 0: not drawn
	beq.s	.Lm4skip
	move.b	(%a1,%d4.w),(%a2)
.Lm4skip:
	add.l	%d6,%a2
	dbra	%d5,.Lm4pix
	lea	SYM(vplce),%a3
	move.l	%d0,(%a3,%d7.l)
	addq.l	#4,%d7
	cmp.l	#16,%d7
	bne.s	.Lm4col
	movem.l	(%sp)+,%d2-%d7/%a2-%a5
	rts

| int32 d030_vline1(int32 vince, const uint8 *pal, int32 count,
|                   int32 vplce, const uint8 *tex, uint8 *dest,
|                   int32 bpl, int32 shift)
|
| vlineasm1: one column of count pixels (none if count <= 0); returns
| the place after them.
	.even
	.globl	SYM(d030_vline1)
SYM(d030_vline1):
	movem.l	%d2-%d6/%a2,-(%sp)
	move.l	28(%sp),%d1		| vince
	move.l	32(%sp),%a1		| palette
	move.l	36(%sp),%d5		| count
	move.l	40(%sp),%d0		| vplce
	move.l	44(%sp),%a0		| texture
	move.l	48(%sp),%a2		| dest
	move.l	52(%sp),%d6		| bytes a line
	move.l	56(%sp),%d2		| shift
	subq.l	#1,%d5
	bmi.s	.Lv1end
	moveq	#0,%d4
.Lv1pix:
	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	move.b	(%a1,%d4.w),(%a2)
	add.l	%d6,%a2
	dbra	%d5,.Lv1pix
.Lv1end:
	movem.l	(%sp)+,%d2-%d6/%a2
	rts

| int32 d030_mvline1(int32 vince, const uint8 *pal, int32 count,
|                    int32 vplce, const uint8 *tex, uint8 *dest,
|                    int32 bpl, int32 shift)
|
| mvlineasm1: vlineasm1 with texel 255 left undrawn.
	.even
	.globl	SYM(d030_mvline1)
SYM(d030_mvline1):
	movem.l	%d2-%d6/%a2,-(%sp)
	move.l	28(%sp),%d1
	move.l	32(%sp),%a1
	subq.l	#1,%a1
	move.l	36(%sp),%d5
	move.l	40(%sp),%d0
	move.l	44(%sp),%a0
	move.l	48(%sp),%a2
	move.l	52(%sp),%d6
	move.l	56(%sp),%d2
	subq.l	#1,%d5
	bmi.s	.Lm1end
	moveq	#0,%d4
.Lm1pix:
	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	addq.b	#1,%d4
	beq.s	.Lm1skip
	move.b	(%a1,%d4.w),(%a2)
.Lm1skip:
	add.l	%d6,%a2
	dbra	%d5,.Lm1pix
.Lm1end:
	movem.l	(%sp)+,%d2-%d6/%a2
	rts

| void d030_hline(int32 count, const uint8 *pal, uint32 i4, uint32 i5,
|                 uint8 *dest, const uint8 *tex, int32 shifter,
|                 int32 bits, int32 step5, int32 step4)
|
| hlineasm4: a floor or ceiling span of count pixels (at least one),
| drawn right to left from dest. The texel is tex[((i5 >> shifter) <<
| bits) | (i4 >> (32 - bits))], through pal (the shade's palette);
| i5 steps down by step5 (asm1) and i4 by step4 (asm2).
	.even
	.globl	SYM(d030_hline)
SYM(d030_hline):
	movem.l	%d2-%d7/%a2-%a4,-(%sp)
	move.l	40(%sp),%d7		| count
	move.l	44(%sp),%a1		| palette
	move.l	48(%sp),%d1		| i4
	move.l	52(%sp),%d0		| i5
	move.l	56(%sp),%a2		| dest
	move.l	60(%sp),%a0		| texture
	move.l	64(%sp),%d2		| shifter
	move.l	68(%sp),%d3		| bits
	move.l	72(%sp),%a3		| step5
	move.l	76(%sp),%a4		| step4
	moveq	#32,%d4
	sub.l	%d3,%d4			| 32 - bits
	subq.l	#1,%d7
	moveq	#0,%d6
.Lhpix:
	move.l	%d0,%d5
	lsr.l	%d2,%d5
	lsl.l	%d3,%d5
	move.l	%d1,%d6
	lsr.l	%d4,%d6
	or.l	%d6,%d5
	moveq	#0,%d6
	move.b	(%a0,%d5.l),%d6
	move.b	(%a1,%d6.w),-(%a2)
	sub.l	%a3,%d0
	sub.l	%a4,%d1
	dbra	%d7,.Lhpix
	movem.l	(%sp)+,%d2-%d7/%a2-%a4
	rts

| void d030_spritecols(struct d030_cols *c)
|
| rotatesprite's sprites that are not turned: cols columns, side by side,
| each vlineasm1's or, with opaque 0, mvlineasm1's loop: grouping them in
| fours as vlineasm4 did was a Pentium's gain. In all of them the sprite's
| rows are top to bottom - 1, less what *um and *dm leave out (draw.h).
| 68000 code, as an ST with the accelerator draws its text this way.
	.set	C_UM, 0
	.set	C_DM, 4
	.set	C_CLIP, 8
	.set	C_TOP, 12
	.set	C_BOTTOM, 16
	.set	C_BX, 20
	.set	C_XV, 24
	.set	C_V, 28
	.set	C_YV, 32
	.set	C_TEXROWS, 36
	.set	C_TEX, 40
	.set	C_PAL, 44
	.set	C_DEST, 48
	.set	C_BPL, 52
	.set	C_COLS, 56
	.set	C_OPAQUE, 60
	.even
	.globl	SYM(d030_spritecols)
SYM(d030_spritecols):
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	48(%sp),%a6
	move.l	C_UM(%a6),%a3
	move.l	C_DM(%a6),%a4
	move.l	C_DEST(%a6),%a5
	moveq	#24,%d2
	moveq	#0,%d4
	move.l	C_BPL(%a6),%d6
	move.l	C_BX(%a6),%d7
	move.l	C_YV(%a6),%d1
.Lsccol:
	add.l	C_XV(%a6),%d7
	move.l	C_V(%a6),%d0
	move.l	%a5,%a2
	addq.l	#1,%a5
	move.w	C_BOTTOM+2(%a6),%d5
	move.w	(%a4),%d3
	cmp.w	%d3,%d5
	ble.s	1f
	move.w	%d3,%d5
1:	move.w	C_TOP+2(%a6),%d3
	sub.w	%d3,%d5
	sub.w	(%a3),%d3
	bge.s	3f
| rows off the top: a step of v and a line each
	add.w	%d3,%d5
	neg.w	%d3
	subq.w	#1,%d3
2:	add.l	%d1,%d0
	add.l	%d6,%a2
	dbra	%d3,2b
3:	add.l	C_CLIP(%a6),%a3
	add.l	C_CLIP(%a6),%a4
	subq.w	#1,%d5
	bmi.s	9f
	move.l	%d7,%d3
	swap	%d3
	muls.w	C_TEXROWS+2(%a6),%d3
	move.l	C_TEX(%a6),%a0
	add.l	%d3,%a0
	move.l	C_PAL(%a6),%a1
	tst.l	C_OPAQUE(%a6)
	bne.s	6f
	subq.l	#1,%a1
4:	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	addq.b	#1,%d4
	beq.s	5f
	move.b	(%a1,%d4.w),(%a2)
5:	add.l	%d6,%a2
	dbra	%d5,4b
	bra.s	9f
6:	move.l	%d0,%d3
	lsr.l	%d2,%d3
	move.b	(%a0,%d3.l),%d4
	add.l	%d1,%d0
	move.b	(%a1,%d4.w),(%a2)
	add.l	%d6,%a2
	dbra	%d5,6b
9:	subq.l	#1,C_COLS(%a6)
	bne.w	.Lsccol
	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts
