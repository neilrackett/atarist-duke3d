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
