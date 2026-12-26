/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The assembler of the Atari's own view against C, on a TT, the memory
 * round what each draws checked too: boxes of random pixels and random
 * sizes through viewc2p_030.S's loops, and columns of slopes through
 * wall_030.S's. Then each conversion's time for a view, onto ST-RAM.
 * tools/test/view030.sh builds it and runs it in Hatari; it writes
 * VIEWTEST.LOG.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <osbind.h>

typedef void c2p_fn(const uint8_t *src, long sp, uint8_t *dst, long dp,
                    long groups, long rows);
c2p_fn d030_halfc2p1, d030_halfc2p2, d030_halfc2p4, d030_fullc2p4;

static const struct { const char *name; c2p_fn *fn; int lines, half; } fns[] = {
	{"halfc2p1", d030_halfc2p1, 1, 1},
	{"halfc2p2", d030_halfc2p2, 2, 1},
	{"halfc2p4", d030_halfc2p4, 4, 1},
	{"fullc2p4", d030_fullc2p4, 4, 0},
};

void d030_halffill(const uint8_t *src, uint8_t *dst, uint8_t *dst2,
                   long groups);

#define SRC 32768
#define DST 16384
#define BOXES 100
#define COLUMNS 2000
static uint8_t src[SRC], want[DST], got[DST];
static uint32_t seed = 1;

static unsigned rnd(unsigned n)
{
	seed = seed * 1103515245UL + 12345;
	return (unsigned)((seed >> 16) % n);
}

/* the same box, a pixel at a time */
static void model(const uint8_t *s, long sp, uint8_t *d, long dp, long groups,
                  long rows, int lines, int half)
{
	long y, g;
	int l, x, p;

	for (y = 0; y < rows; y++, s += sp)
		for (l = 0; l < lines; l++, d += dp)
			for (g = 0; g < groups; g++)
				for (p = 0; p < 8; p++)
				{
					uint16_t w = 0;
					for (x = 0; x < 16; x++)
					{
						const long at = g * 16 + x;
						w = (uint16_t)((w << 1) | ((s[half ? at >> 1 : at] >> p) & 1));
					}
					d[g * 16 + p * 2] = (uint8_t)(w >> 8);
					d[g * 16 + p * 2 + 1] = (uint8_t)w;
				}
}

/* wall_030.S's sloped floors, and draw.c's C with floats, which hold every
   sum here */
struct d030_slope {
	int32_t x3, y3, mask;
	const uint8_t *tex;
	int32_t bpl, ushift, vshift;
};
void d030_slopevlin(uint8_t *dest, uint32_t recip, uint8_t **pal,
                    int32_t count, uint32_t u, uint32_t v, int32_t a,
                    int32_t step, const struct d030_slope *s);
int32_t reciptable[2048];

static void slope(uint8_t *dest, uint32_t recip, uint8_t **pal, int32_t count,
                  uint32_t u, uint32_t v, int32_t a, int32_t step,
                  const struct d030_slope *s)
{
	for (; count > 0; count -= 8, a += step)
	{
		union { float f; uint32_t i; } c;
		uint32_t du, dv, was = recip, n = count < 8 ? count : 8;

		c.f = (float)a;
		recip = (uint32_t)reciptable[(c.i >> 12) & 2047];
		recip >>= ((c.i >> 23) - 2) & 31;
		if (a < 0)
			recip = ~recip;
		du = (uint32_t)s->x3 * (recip - was);
		dv = (uint32_t)s->y3 * (recip - was);
		du = (du & 0xffffff00) | n;
		for (; n > 0; n--)
		{
			uint32_t iu = (u >> s->ushift) & s->mask, iv = v >> s->vshift;
			uint8_t col;

			u += du--;
			v += dv;
			iv = (iv & 0xffffff00) | s->tex[iu + iv];
			col = (*pal--)[iv];
			dv = (dv & 0xffffff00) | col;
			*dest = col;
			dest += s->bpl;
		}
	}
}

static uint32_t rnd32(void)
{
	return ((uint32_t)rnd(65536) << 16) | rnd(65536);
}

static int check_slopes(FILE *f)
{
	static uint8_t *pal[200];
	int n, i, wrong = 0;

	for (i = 0; i < 2048; i++)
		reciptable[i] = (int32_t)((2048LL << 30) / (i + 2048));
	for (n = 0; n < COLUMNS; n++)
	{
		struct d030_slope s;
		const int xl = 5 + rnd(3), yl = 5 + rnd(3), count = 1 + rnd(120);
		/* some small, to cross 0 and meet it */
		const int32_t a = (int32_t)(rnd32() >> 8) - (1 << 23);
		const int32_t step = (int32_t)(rnd32() >> 14) - (1 << 17);
		const int small = rnd(4) == 0;
		const uint32_t recip = rnd32(), u = rnd32(), v = rnd32();
		uint8_t *at = want + 1024 + rnd(64);

		s.x3 = (int32_t)rnd32() >> rnd(24);
		s.y3 = (int32_t)rnd32() >> rnd(24);
		s.mask = ((1 << xl) - 1) << yl;
		s.tex = src + rnd(100);
		s.bpl = -(int32_t)(1 + rnd(4));
		s.vshift = 32 - yl;
		s.ushift = 32 - yl - xl;
		if (rnd(2))
			s.bpl = -s.bpl;
		for (i = 0; i < 200; i++)
			pal[i] = src + 256 * rnd(32);
		memset(want, 0xA5, 2048);
		memset(got, 0xA5, 2048);
		slope(at, recip, pal + 199, count, u, v, small ? a >> 20 : a,
		      small ? step >> 16 : step, &s);
		d030_slopevlin(got + (at - want), recip, pal + 199, count, u, v,
		               small ? a >> 20 : a, small ? step >> 16 : step, &s);
		if (memcmp(want, got, 2048) && !wrong++)
			fprintf(f, "slopevlin: column %d wrong\n", n);
	}
	return wrong;
}

static int check_fill(FILE *f)
{
	int n, wrong = 0;

	for (n = 0; n < BOXES; n++)
	{
		const long groups = 1 + rnd(20), next = rnd(2) ? 320 : 0;
		const uint8_t *s = src + rnd(1000);
		long i;

		memset(want, 0xA5, 2048);
		memset(got, 0xA5, 2048);
		for (i = 0; i < groups * 16; i++)
			want[512 + i] = want[512 + next + i] = s[i >> 1];
		d030_halffill(s, got + 512, got + 512 + next, groups);
		if (memcmp(want, got, 2048) && !wrong++)
			fprintf(f, "halffill: %ld groups wrong\n", groups);
	}
	return wrong;
}

static long clock200(void)
{
	return *(volatile long *)0x4BA;
}

int main(void)
{
	FILE *f = fopen("VIEWTEST.LOG", "w");
	int k, n, i, wrong = 0, boxes = 0;
	uint8_t *st = (uint8_t *)Mxalloc(131072L + 1024, 0);

	for (i = 0; i < SRC; i++)
		src[i] = (uint8_t)rnd(256);
	for (k = 0; k < 4; k++)
		for (n = 0; n < BOXES; n++)
		{
			const long groups = 1 + rnd(20), rows = 1 + rnd(8);
			const int lines = fns[k].lines;
			/* 4 lines are a TT's alone, of 320 bytes */
			const long dp = lines == 4 ? 320 : 320 + 16 * rnd(5);
			const long w = groups * (fns[k].half ? 8 : 16);
			const long sp = w + rnd(64);
			const uint8_t *s = src + rnd(1000);
			const long at = 16 * rnd(8);

			memset(want, 0xA5, sizeof(want));
			memset(got, 0xA5, sizeof(got));
			model(s, sp, want + 1024 + at, dp, groups, rows, lines, fns[k].half);
			fns[k].fn(s, sp, got + 1024 + at, dp, groups, rows);
			boxes++;
			if (memcmp(want, got, sizeof(want)))
			{
				if (!wrong++)
					fprintf(f, "%s: %ld groups, %ld rows wrong\n",
					        fns[k].name, groups, rows);
			}
		}
	wrong += check_fill(f);
	wrong += check_slopes(f);
	boxes += BOXES + COLUMNS;
	if (st != NULL)
	{
		long sp = Super(0L);
		long t[4];
		for (k = 0; k < 4; k++)
		{
			const long rows = fns[k].lines == 4 ? 83 : 166;
			const long w = fns[k].half ? 160 : 320;
			long t0 = clock200();
			while (clock200() == t0)
				;
			t0 = clock200();
			for (n = 0; n < 10; n++)
				fns[k].fn(src, w, st, 320, 20, rows);
			t[k] = clock200() - t0;
		}
		Super(sp);
		for (k = 0; k < 4; k++)
			fprintf(f, "%s: %ld.%02ld ms a view\n", fns[k].name,
			        t[k] * 5 / 10, t[k] * 500 / 10 % 100);
	}
	fprintf(f, "%d boxes, rows and columns checked, %d wrong\n", boxes, wrong);
	fclose(f);
	return 0;
}
