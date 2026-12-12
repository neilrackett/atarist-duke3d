| Copyright (C) 2026 Neil Rackett
| SPDX-License-Identifier: GPL-2.0-or-later
|
| Duke Nukem 3D with a SidecarT (sc_duke.c): commands to the cartridge,
| and the copy of the view it drew. 68000 code, so that an ST's build has
| them too; the CACR calls are a 68020's or later only.
|
| The commands are ataritt-quake's (src/sc_cart_tt.S, after atarist-rott,
| stdoom and md-js), in gcc 4.6's a.out syntax: each word is a read of
| ROM3 ($FB0000 + the word), which the RP2040 decodes, answering by
| writing the command's token in ROM4. The token is the RP2040's seed
| plus a count of attempts (sc_token_salt), so a late answer to an
| attempt that timed out never passes for the answer to the next.
|
| int sc_write(long cmd, const void *buf, long bytes, long d3, long d4,
|              long d5)
|     a command of three longs and a buffer of up to 2048 bytes; 0, or -1
|     with no token back in sc_timeout passes
|
| void sc_copy_double(const void *src, void *dst, long rows, long words,
|                     long srcskip, long dstskip, const unsigned short *dbl)
|     the view, from the cartridge's window to the screen: each word read
|     is two pixels of the half view, the odd one in its high byte (the TT
|     reads the RP2040's bytes swapped in each word), and goes to the
|     screen as four, each pixel twice (dbl[p] = p * 0x101)
|
| void sc_copy_double030(...): the same, for a 68020 or later
|
| void sc_copy_planes(const void *src, void *dst, long rows, long bytes,
|                     long lines)
|     a planes view, from the cartridge's window to the screen: each row
|     of bytes (a multiple of 16, the screen's 8-plane groups) read once
|     and written to lines lines LINE bytes apart, the next row lines
|     lines on (4 on a TT, whose rows are two lines, for the RP2040's
|     row two of the screen's; 2 on a Falcon; and half that for an odd
|     last row). After ataritt-quake's sc_copy_rows.
|
| void sc_copy_planes4(const void *src, void *dst, long rows, long bytes,
|                      long lines)
|     the same for an ST's four planes: rows of bytes (a multiple of 8,
|     its groups) each to lines lines LINE4 bytes apart (2, or 1 for an
|     odd last row), the next row lines lines on
|
| void sc_draw_tile(...), sc_merge4(...), void sc_replay4(...): an ST's
|     small drawing over the view (below)
|
| long sc_walls_changed(const void *walls, const unsigned long *sh, long n,
|                       unsigned long *h)
|     the first of n walls (32 bytes each) whose hash is not its sh's: its
|     number from walls, and its hash in *h; n if none. The hash is
|     sc_duke.c's hash_words on a 68000 (from 0x9E3779B9, each long
|     rotated left 5, then added); here each wall in one movem.l, and no
|     call a wall
|
| unsigned long sc_cacr_swap(unsigned long keep, unsigned long set)
|     CACR = (CACR & keep) | set, and the old CACR
| void sc_cacr_put(unsigned long value)
|
| C's names through SYM, as draw_030.S's.

#define SYM_CAT2(a, b) a ## b
#define SYM_CAT(a, b) SYM_CAT2(a, b)
#define SYM(x) SYM_CAT(__USER_LABEL_PREFIX__, x)

#define ROM4_BASE	0xFA0000
#define ROM3_BASE	0xFB0000
#define TOKEN_ADDR	(ROM4_BASE + 0xF000)
#define SEED_ADDR	(ROM4_BASE + 0xF004)
#define CMD_MAGIC	0xABCD

	.text

| arguments past eleven registers and the return address
#define ARG(n)	(48 + 4 * (n))(%sp)

	.even
	.globl	SYM(sc_write)
SYM(sc_write):
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	ARG(0),%d0
	move.l	ARG(1),%a4
	move.l	ARG(2),%d1		| bytes
	move.l	ARG(3),%d3
	move.l	ARG(4),%d4
	move.l	ARG(5),%d5
	| d2: this attempt's token, the seed plus an odd step of the salt
	move.l	SYM(sc_token_salt),%d2
	add.l	#0x9E3779B9,%d2
	move.l	%d2,SYM(sc_token_salt)
	add.l	SEED_ADDR,%d2
	lea	TOKEN_ADDR,%a1
	move.l	#(ROM3_BASE + 0x8000),%a0
	move.l	%d1,%a5			| the buffer's bytes, kept
	addq.l	#1,%d1
	and.w	#0xFFFE,%d1		| rounded up to words
	move.l	%d1,%a6
	add.w	#16,%d1			| the token, d3, d4 and d5
	move.w	#CMD_MAGIC,%d7
	tst.b	(%a0,%d7.w)
	moveq	#0,%d7
	add.w	%d0,%d7
	tst.b	(%a0,%d0.w)
	add.w	%d1,%d7
	tst.b	(%a0,%d1.w)
	add.w	%d2,%d7
	tst.b	(%a0,%d2.w)
	swap	%d2
	add.w	%d2,%d7
	tst.b	(%a0,%d2.w)
	swap	%d2
	add.w	%d3,%d7
	tst.b	(%a0,%d3.w)
	swap	%d3
	add.w	%d3,%d7
	tst.b	(%a0,%d3.w)
	add.w	%d4,%d7
	tst.b	(%a0,%d4.w)
	swap	%d4
	add.w	%d4,%d7
	tst.b	(%a0,%d4.w)
	add.w	%d5,%d7
	tst.b	(%a0,%d5.w)
	swap	%d5
	add.w	%d5,%d7
	tst.b	(%a0,%d5.w)
	move.l	%a6,%d5			| the buffer's words
	lsr.l	#1,%d5
	beq.s	3f
	move.l	%a5,%d1
	btst	#0,%d1
	beq.s	2f
	subq.l	#1,%d5			| odd: the last word has its first byte
	beq.s	4f
2:	subq.l	#1,%d5
1:	move.w	(%a4)+,%d0
	add.w	%d0,%d7
	tst.b	(%a0,%d0.w)
	dbf	%d5,1b
	move.l	%a5,%d1
	btst	#0,%d1
	beq.s	3f
4:	move.b	(%a4)+,%d0
	lsl.w	#8,%d0
	add.w	%d0,%d7
	tst.b	(%a0,%d0.w)
3:	tst.b	(%a0,%d7.w)		| the checksum
	| the token back in ROM4, and the seed moved on
	move.l	SYM(sc_timeout),%d6
	moveq	#0,%d0
5:	cmp.l	(%a1),%d2
	bne.s	6f
	cmp.l	SEED_ADDR,%d2
	bne.s	7f
6:	subq.l	#1,%d6
	bne.s	5b
	moveq	#-1,%d0
7:	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| arguments past eight registers and the return address
#define CARG(n)	(36 + 4 * (n))(%sp)

	.even
	.globl	SYM(sc_copy_double)
SYM(sc_copy_double):
	movem.l	%d2-%d7/%a2-%a3,-(%sp)
	move.l	CARG(0),%a0		| src
	move.l	CARG(1),%a1		| dst
	move.l	CARG(2),%d7		| rows
	ble.s	9f
	move.l	CARG(3),%d6		| words a row
	ble.s	9f
	subq.l	#1,%d6
	move.l	CARG(4),%d3		| from a row's end to the next, src
	move.l	CARG(5),%d4		| and dst
	move.l	CARG(6),%a2		| dbl
	moveq	#0,%d1
8:	move.l	%d6,%d5
1:	move.w	(%a0)+,%d0		| odd pixel high, even low
	move.b	%d0,%d1
	lsr.w	#8,%d0
	add.w	%d1,%d1
	add.w	%d0,%d0
	move.w	(%a2,%d1.w),(%a1)+
	move.w	(%a2,%d0.w),(%a1)+
	moveq	#0,%d1
	dbf	%d5,1b
	add.l	%d3,%a0
	add.l	%d4,%a1
	subq.l	#1,%d7
	bne.s	8b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a3
	rts

| void sc_copy_double030(...)
|     the same for a 68020 or later: the table indexed by a scaled word
	.even
	.globl	SYM(sc_copy_double030)
SYM(sc_copy_double030):
	movem.l	%d2-%d7/%a2-%a3,-(%sp)
	move.l	CARG(0),%a0
	move.l	CARG(1),%a1
	move.l	CARG(2),%d7
	ble.s	9f
	move.l	CARG(3),%d6
	ble.s	9f
	subq.l	#1,%d6
	move.l	CARG(4),%d3
	move.l	CARG(5),%d4
	move.l	CARG(6),%a2
	moveq	#0,%d1
8:	move.l	%d6,%d5
1:	move.w	(%a0)+,%d0		| odd pixel high, even low
	move.b	%d0,%d1			| d1's upper bytes stay clear
	lsr.w	#8,%d0
	move.w	(%a2,%d1.w*2),(%a1)+
	move.w	(%a2,%d0.w*2),(%a1)+
	dbf	%d5,1b
	add.l	%d3,%a0
	add.l	%d4,%a1
	subq.l	#1,%d7
	bne.s	8b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a3
	rts

| a line of the screen, a TT's or a Falcon's: 320 bytes of 8 planes
#define LINE	320

| PLANES lines: each row's 32-byte pieces and 16-byte tail to lines
| lines, LINE bytes apart; then on to the next row
	.macro	PLANES lines
1:	move.l	%a6,%d6
	bra.s	3f
2:	movem.l	(%a0)+,%d0-%d5/%a3-%a4
	movem.l	%d0-%d5/%a3-%a4,(%a1)
	.if	\lines >= 2
	movem.l	%d0-%d5/%a3-%a4,LINE(%a1)
	.endif
	.if	\lines == 4
	movem.l	%d0-%d5/%a3-%a4,2*LINE(%a1)
	movem.l	%d0-%d5/%a3-%a4,3*LINE(%a1)
	.endif
	lea	32(%a1),%a1
3:	dbf	%d6,2b
	cmp.w	#0,%a2
	beq.s	4f
	movem.l	(%a0)+,%d0-%d3
	movem.l	%d0-%d3,(%a1)
	.if	\lines >= 2
	movem.l	%d0-%d3,LINE(%a1)
	.endif
	.if	\lines == 4
	movem.l	%d0-%d3,2*LINE(%a1)
	movem.l	%d0-%d3,3*LINE(%a1)
	.endif
	lea	16(%a1),%a1
4:	add.l	%a5,%a1
	subq.l	#1,%d7
	bne.s	1b
	.endm

	.even
	.globl	SYM(sc_copy_planes)
SYM(sc_copy_planes):
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	ARG(0),%a0		| src
	move.l	ARG(1),%a1		| dst
	move.l	ARG(2),%d7		| rows
	ble	9f
	move.l	ARG(3),%d6		| bytes a row
	ble	9f
	move.l	ARG(4),%d0		| lines
	mulu.w	#LINE,%d0
	sub.l	%d6,%d0
	move.l	%d0,%a5			| from a row's end to the next, dst
	moveq	#16,%d0
	and.l	%d6,%d0
	move.l	%d0,%a2			| 16: a tail
	lsr.l	#5,%d6			| 32-byte pieces
	move.l	%d6,%a6
	cmp.l	#4,ARG(4)
	beq.s	5f
	cmp.l	#2,ARG(4)
	beq	6f
	PLANES	1
	bra	9f
5:	PLANES	4
	bra	9f
6:	PLANES	2
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| a line of an ST's screen: 160 bytes of 4 planes
#define LINE4	160

| PLANES4 lines: each row's 32-byte pieces and 8-byte tail to lines
| lines, LINE4 bytes apart; then on to the next row
	.macro	PLANES4 lines
1:	move.l	%a6,%d6
	bra.s	3f
2:	movem.l	(%a0)+,%d0-%d5/%a2-%a3
	movem.l	%d0-%d5/%a2-%a3,(%a1)
	.if	\lines == 2
	movem.l	%d0-%d5/%a2-%a3,LINE4(%a1)
	.endif
	lea	32(%a1),%a1
3:	dbf	%d6,2b
	move.l	%a4,%d6
	bra.s	5f
4:	move.l	(%a0)+,%d0
	move.l	(%a0)+,%d1
	.if	\lines == 2
	move.l	%d0,LINE4(%a1)
	move.l	%d1,LINE4+4(%a1)
	.endif
	move.l	%d0,(%a1)+
	move.l	%d1,(%a1)+
5:	dbf	%d6,4b
	add.l	%a5,%a1
	subq.l	#1,%d7
	bne.s	1b
	.endm

	.even
	.globl	SYM(sc_copy_planes4)
SYM(sc_copy_planes4):
	movem.l	%d2-%d7/%a2-%a6,-(%sp)
	move.l	ARG(0),%a0		| src
	move.l	ARG(1),%a1		| dst
	move.l	ARG(2),%d7		| rows
	ble	9f
	move.l	ARG(3),%d6		| bytes a row
	ble	9f
	move.l	ARG(4),%d0		| lines
	mulu.w	#LINE4,%d0
	sub.l	%d6,%d0
	move.l	%d0,%a5			| from a row's end to the next, dst
	moveq	#24,%d0
	and.l	%d6,%d0
	lsr.l	#3,%d0
	move.l	%d0,%a4			| 8-byte pieces after them
	lsr.l	#5,%d6			| 32-byte pieces
	move.l	%d6,%a6
	cmp.l	#2,ARG(4)
	beq.s	6f
	PLANES4	1
	bra.s	9f
6:	PLANES4	2
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a6
	rts

| void sc_draw_tile(const void *src, long h, void *dst, long pitch,
|                   long cols, long rows, const unsigned char *pal)
|     draw_small's (sc_duke.c) on a 68000: cols columns of rows texels,
|     each from src down dst's column pitch bytes a line through pal,
|     255 left as it is; the next column h on in src and one on in dst
	.even
	.globl	SYM(sc_draw_tile)
SYM(sc_draw_tile):
	movem.l	%d2-%d7/%a2-%a4,-(%sp)
	move.l	40(%sp),%a0		| src
	move.l	44(%sp),%d4		| h
	move.l	48(%sp),%a1		| dst
	move.l	52(%sp),%d5		| pitch
	move.l	56(%sp),%d6		| cols
	move.l	60(%sp),%d7		| rows
	move.l	64(%sp),%a2		| pal
	subq.l	#1,%d6
	bmi.s	9f
	subq.l	#1,%d7
	bmi.s	9f
	moveq	#0,%d0			| a texel, its upper bytes clear
	moveq	#-1,%d2
1:	move.l	%a0,%a3
	move.l	%a1,%a4
	move.w	%d7,%d1
2:	move.b	(%a3)+,%d0
	cmp.b	%d2,%d0
	beq.s	3f
	move.b	(%a2,%d0.w),(%a4)
3:	add.l	%d5,%a4
	dbf	%d1,2b
	add.l	%d4,%a0
	addq.l	#1,%a1
	dbf	%d6,1b
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a4
	rts

| unsigned short *sc_merge4(const void *src, void *dst,
|                           unsigned long groups,
|                           const unsigned long *spread,
|                           unsigned short *keep, const void *base)
|     merge4's row (sc_duke.c): for each bit g of groups, the 16 pixels at
|     src + 16 g (255 none) onto the four plane words at dst + 8 g, where
|     spread[c] is colour c's pen with plane p's bit at bit 8 p. Each
|     pixel's bits go into a long, a byte a plane, shifted up one a pixel:
|     after 8 a byte is a plane's 8 pixels. Each group with pixels kept
|     at keep, if not NULL, for sc_replay4: its words' offset from base,
|     its mask, then its planes 2 and 0, 3 and 1. keep after them back.

	.macro	PIX4 acc
	move.b	(%a0)+,%d0
	move.w	%d0,%d1
	addq.b	#1,%d0			| X: the pixel is 255, none
	addx.w	%d4,%d4
	add.w	%d1,%d1
	add.w	%d1,%d1
	add.l	\acc,\acc
	or.l	(%a2,%d1.w),\acc
	.endm

	.macro	MERGE4 plane
	move.w	(%a1),%d1
	eor.w	\plane,%d1
	and.w	%d4,%d1
	eor.w	%d1,(%a1)+
	.endm

	.even
	.globl	SYM(sc_merge4)
SYM(sc_merge4):
	movem.l	%d2-%d6/%a2-%a4,-(%sp)
	move.l	36(%sp),%a0		| src
	move.l	40(%sp),%a1		| dst
	move.l	44(%sp),%d6		| groups
	move.l	48(%sp),%a2		| spread
	move.l	52(%sp),%a3		| keep
	move.l	56(%sp),%a4		| base
	moveq	#0,%d0			| a pixel, its upper bytes clear
1:	lsr.l	#1,%d6
	bcs.s	2f
	beq	9f
	lea	16(%a0),%a0
	addq.l	#8,%a1
	bra.s	1b
2:	moveq	#0,%d2
	moveq	#0,%d3
	moveq	#0,%d4
	.rept	8
	PIX4	%d2			| pixels 0 to 7: A3 A2 A1 A0, A0 plane 0
	.endr
	.rept	8
	PIX4	%d3			| 8 to 15: B3 B2 B1 B0
	.endr
	not.w	%d4			| the pixels drawn
	beq.s	8f
	move.l	%d2,%d5
	and.l	#0x00FF00FF,%d5
	lsl.l	#8,%d5
	move.l	%d3,%d1
	and.l	#0x00FF00FF,%d1
	or.l	%d1,%d5			| A2 B2 A0 B0: planes 2 and 0
	and.l	#0xFF00FF00,%d2
	lsr.l	#8,%d3
	and.l	#0x00FF00FF,%d3
	or.l	%d3,%d2			| A3 B3 A1 B1: planes 3 and 1
	move.l	%a3,%d1
	beq.s	7f
	move.l	%a1,%d1
	sub.l	%a4,%d1
	move.w	%d1,(%a3)+		| kept: where, the mask, the planes
	move.w	%d4,(%a3)+
	move.l	%d5,(%a3)+
	move.l	%d2,(%a3)+
7:	MERGE4	%d5
	MERGE4	%d2
	swap	%d5
	swap	%d2
	MERGE4	%d5
	MERGE4	%d2
	bra	1b
8:	addq.l	#8,%a1
	bra	1b
9:	move.l	%a3,%d0
	movem.l	(%sp)+,%d2-%d6/%a2-%a4
	rts

| void sc_replay4(const unsigned short *keep, long n, void *base)
|     n groups sc_merge4 kept onto the planes at base again (n under
|     65536)
	.even
	.globl	SYM(sc_replay4)
SYM(sc_replay4):
	movem.l	%d2-%d5/%a2,-(%sp)
	move.l	24(%sp),%a0		| keep
	move.l	28(%sp),%d3		| n
	move.l	32(%sp),%a2		| base
	subq.l	#1,%d3
	bmi.s	9f
	moveq	#0,%d0
1:	move.w	(%a0)+,%d0
	lea	(%a2,%d0.l),%a1
	move.w	(%a0)+,%d4
	move.l	(%a0)+,%d5
	move.l	(%a0)+,%d2
	MERGE4	%d5
	MERGE4	%d2
	swap	%d5
	swap	%d2
	MERGE4	%d5
	MERGE4	%d2
	dbf	%d3,1b
9:	movem.l	(%sp)+,%d2-%d5/%a2
	rts

	.even
	.globl	SYM(sc_walls_changed)
SYM(sc_walls_changed):
	movem.l	%d2-%d7/%a2-%a3,-(%sp)
	move.l	36(%sp),%a0		| walls
	move.l	40(%sp),%a1		| sh
	move.l	44(%sp),%d7		| n
	ble.s	2f
	subq.l	#1,%d7
1:	movem.l	(%a0)+,%d1-%d6/%a2-%a3
	move.l	#0xC6EF3733,%d0		| 0x9E3779B9 rotated left 5
	add.l	%d1,%d0
	rol.l	#5,%d0
	add.l	%d2,%d0
	rol.l	#5,%d0
	add.l	%d3,%d0
	rol.l	#5,%d0
	add.l	%d4,%d0
	rol.l	#5,%d0
	add.l	%d5,%d0
	rol.l	#5,%d0
	add.l	%d6,%d0
	rol.l	#5,%d0
	add.l	%a2,%d0
	rol.l	#5,%d0
	add.l	%a3,%d0
	cmp.l	(%a1)+,%d0
	dbne	%d7,1b
	bne.s	3f
2:	move.l	44(%sp),%d0		| none: n
	bra.s	9f
3:	move.l	48(%sp),%a0
	move.l	%d0,(%a0)		| its hash
	move.l	%a1,%d0
	sub.l	40(%sp),%d0
	lsr.l	#2,%d0
	subq.l	#1,%d0			| its number
9:	movem.l	(%sp)+,%d2-%d7/%a2-%a3
	rts

	.even
	.globl	SYM(sc_cacr_swap)
SYM(sc_cacr_swap):
	.long	0x4e7a0002		| movec cacr,d0
	move.l	%d0,%d1
	and.l	4(%sp),%d1
	or.l	8(%sp),%d1
	.long	0x4e7b1002		| movec d1,cacr
	rts

	.even
	.globl	SYM(sc_cacr_put)
SYM(sc_cacr_put):
	move.l	4(%sp),%d0
	.long	0x4e7b0002		| movec d0,cacr
	rts
