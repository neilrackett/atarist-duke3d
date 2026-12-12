/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * File: m68000_math_test.c
 * Description: Engine/src/m68000_math.S against libgcc's C, on a 68000:
 * edge cases, 200,000 random multiplies and divides, then 100,000 divides
 * by divisors past 16 bits, and its __mulsi3 (which this program's own
 * 32-bit multiplies call) against 16-bit multiplies; and fixedPoint_math.h's
 * mulscale and dmulscale, with their inline 16-bit muls.w, by every shift;
 * and m68k_scale, scale()'s multiply and divide, and MUL32.
 * tools/test/m68000_math.sh builds it and runs it in Hatari; it writes
 * MATHTEST.LOG.
 */

#include <stdint.h>
#include <stdio.h>
#include "fixedPoint_math.h"

int64_t m68k_smul64(int32_t a, int32_t b);
int32_t m68k_div64(int64_t n, int32_t d);

static uint32_t seed = 12345;

/* a * b's low 32 bits from 16-bit multiplies, which gcc does inline: the
   check of m68000_math.S's __mulsi3 */
static uint32_t mul16s(uint32_t a, uint32_t b)
{
	const uint16_t ah = (uint16_t)(a >> 16), al = (uint16_t)a;
	const uint16_t bh = (uint16_t)(b >> 16), bl = (uint16_t)b;
	const uint32_t mid = (uint32_t)ah * bl + (uint32_t)al * bh;

	return (uint32_t)al * bl + (mid << 16);
}

/* through a pointer, so gcc calls __mulsi3 and folds nothing */
static int32_t (*volatile mulsi)(int32_t, int32_t);
static int32_t mul32(int32_t a, int32_t b)
{
	return a * b;
}

static uint32_t rnd(void)
{
	seed = seed * 1103515245UL + 12345;
	return seed;
}

/* a random value of a random size, so all the paths are taken */
static int32_t value(void)
{
	uint32_t v = (rnd() >> 8) << 16 | (rnd() >> 8 & 0xFFFF);
	int bits = (int)(rnd() >> 16) % 33;

	v = bits == 32 ? v : v & ((1UL << bits) - 1);
	return (rnd() & 0x100) ? -(int32_t)v : (int32_t)v;
}

static const int32_t edge[] = {
	0, 1, -1, 2, -2, 255, 320, -320, 65535, -65535, 65536, -65536, 65537,
	0x7FFF, -0x8000, 0x8000, -0x8001, 0x7FFFFFFF, -0x7FFFFFFF, (int32_t)0x80000000UL,
	0x12345678, -0x12345678, 16384, -16384, 1000000, -1000000
};
#define EDGES (int)(sizeof(edge) / sizeof(edge[0]))

/* mulscale1 to 32 and dmulscale1 to 32, each its shift folded in */
#define DEFFUN(N) mulscale##N,
static int32_t (*const msf[32])(int32_t, int32_t) = { DEFFUNCS };
#undef DEFFUN
#define DEFFUN(N) dmulscale##N,
static int32_t (*const dmsf[32])(int32_t, int32_t, int32_t, int32_t) = { DEFFUNCS };
#undef DEFFUN
/* a shift not known when compiled */
static volatile int32_t vshift;

/* mulscale and dmulscale against 64-bit C for a, b, c, d and every shift;
   the count wrong */
static unsigned long scales(FILE *log, unsigned long bad, unsigned long *n,
                            int32_t a, int32_t b, int32_t c, int32_t d)
{
	const int64_t p = (int64_t)a * b, q = (int64_t)c * d;
	int s;

	for (s = 1; s <= 32; s++)
	{
		if (msf[s - 1](a, b) != (int32_t)(p >> s) ||
		    dmsf[s - 1](a, b, c, d) != (int32_t)((p + q) >> s))
		{
			if (bad++ < 20)
				fprintf(log, "scale %d: %ld %ld %ld %ld\n", s, (long)a,
				        (long)b, (long)c, (long)d);
		}
		*n += 2;
	}
	vshift = (int32_t)(rnd() % 33);
	if (mulscale(a, b, vshift) != (int32_t)(p >> vshift))
	{
		if (bad++ < 20)
			fprintf(log, "scale by %ld: %ld %ld\n", (long)vshift, (long)a,
			        (long)b);
	}
	(*n)++;
	return bad;
}

/* m68k_scale(a, b, c) against the C, c not 0 */
static unsigned long scale_check(FILE *log, unsigned long bad,
                                 unsigned long *n, int32_t a, int32_t b,
                                 int32_t c)
{
	if (c == 0)
		return bad;
	if (m68k_scale(a, b, c) != (int32_t)((int64_t)a * b / c))
	{
		if (bad++ < 20)
			fprintf(log, "scale %ld %ld %ld\n", (long)a, (long)b, (long)c);
	}
	(*n)++;
	return bad;
}

int main(void)
{
	FILE *log = fopen("MATHTEST.LOG", "w");
	unsigned long bad = 0, n = 0;
	int i, j, k;

	if (log == NULL)
		return 1;
	mulsi = mul32;
	for (i = 0; i < EDGES; i++)
		for (j = 0; j < EDGES; j++)
		{
			int64_t p = (int64_t)edge[i] * edge[j];
			bad = scales(log, bad, &n, edge[i], edge[j], edge[j], edge[i]);
			bad = scales(log, bad, &n, edge[i], edge[j], edge[i], edge[j]);
			if (m68k_smul64(edge[i], edge[j]) != p)
			{
				if (bad++ < 20)
					fprintf(log, "mul %ld %ld\n", (long)edge[i], (long)edge[j]);
			}
			n++;
			if ((uint32_t)mulsi(edge[i], edge[j]) !=
			    mul16s((uint32_t)edge[i], (uint32_t)edge[j]))
			{
				if (bad++ < 20)
					fprintf(log, "mulsi3 %ld %ld\n", (long)edge[i],
					        (long)edge[j]);
			}
			n++;
			for (k = 0; k < EDGES; k++)
			{
				int64_t num = p + edge[k];
				if (edge[j] == 0)
					continue;
				if (m68k_div64(num, edge[j]) != (int32_t)(num / edge[j]))
				{
					if (bad++ < 20)
						fprintf(log, "div %ld %ld + %ld\n", (long)edge[i],
						        (long)edge[j], (long)edge[k]);
				}
				n++;
			}
		}
	for (i = 0; i < 200000; i++)
	{
		int32_t a = value(), b = value(), c = value();
		int64_t p = (int64_t)a * b, num;
		if (i < 4000)
		{
			bad = scales(log, bad, &n, a, b, c, value());
			bad = scales(log, bad, &n, (int16_t)(rnd() >> 8),
			             (int16_t)(rnd() >> 8), (int16_t)(rnd() >> 8),
			             (int16_t)(rnd() >> 8));
		}
		if (m68k_smul64(a, b) != p)
		{
			if (bad++ < 20)
				fprintf(log, "mul %ld %ld\n", (long)a, (long)b);
		}
		if ((uint32_t)mulsi(a, b) != mul16s((uint32_t)a, (uint32_t)b))
		{
			if (bad++ < 20)
				fprintf(log, "mulsi3 %ld %ld\n", (long)a, (long)b);
		}
		n++;
		/* a quotient that fits, as scale() and divscale() ask: n's high
		   long under d's */
		num = (rnd() & 1) ? p : (int64_t)a << (rnd() % 32);
		if (c != 0 && m68k_div64(num, c) != (int32_t)(num / c))
		{
			if (bad++ < 20)
				fprintf(log, "div %08lx%08lx %ld\n", (unsigned long)(num >> 32),
				        (unsigned long)num, (long)c);
		}
		n += 2;
	}
	/* divisors past 16 bits with quotients of all 32: n a quotient times
	   d and a remainder, or n's high long d - 1 (its digits guessed past
	   16 bits, put right most), signs either way */
	for (i = 0; i < 100000; i++)
	{
		const int bits = 17 + (int)(rnd() >> 16) % 15;
		uint32_t d = (rnd() | 0x10000UL) & ((1UL << bits) - 1);
		uint64_t u;
		int64_t num;
		int32_t c;
		if (d < 0x10000UL)
			d |= 0x10000UL;
		if (i & 1)
			u = (uint64_t)(rnd() ^ rnd() << 7) * d + rnd() % d;
		else
			u = (uint64_t)(d - 1 - (rnd() & 3) % d) << 32 |
			    (rnd() ^ rnd() << 11);
		num = (rnd() & 0x200) ? -(int64_t)u : (int64_t)u;
		c = (rnd() & 0x400) ? -(int32_t)d : (int32_t)d;
		if (m68k_div64(num, c) != (int32_t)(num / c))
		{
			if (bad++ < 20)
				fprintf(log, "div %08lx%08lx %ld\n", (unsigned long)(num >> 32),
				        (unsigned long)num, (long)c);
		}
		n++;
	}
	/* m68k_scale against the C, and MUL32 against 16-bit multiplies: the
	   edges by each other, values of all sizes, then scale() as clipmove's
	   ray asks it, a small factor by a larger one under the divisor */
	for (i = 0; i < EDGES; i++)
		for (j = 0; j < EDGES; j++)
		{
			if ((uint32_t)MUL32(edge[i], edge[j]) !=
			    mul16s((uint32_t)edge[i], (uint32_t)edge[j]))
			{
				if (bad++ < 20)
					fprintf(log, "MUL32 %ld %ld\n", (long)edge[i], (long)edge[j]);
			}
			n++;
			for (k = 0; k < EDGES; k++)
				bad = scale_check(log, bad, &n, edge[i], edge[j], edge[k]);
		}
	for (i = 0; i < 100000; i++)
	{
		int32_t a = value(), b = value(), c = value();
		if ((uint32_t)MUL32(a, b) != mul16s((uint32_t)a, (uint32_t)b))
		{
			if (bad++ < 20)
				fprintf(log, "MUL32 %ld %ld\n", (long)a, (long)b);
		}
		n++;
		bad = scale_check(log, bad, &n, a, b, c);
		a = (int16_t)(rnd() >> 8);
		b = value();
		do
			c = value();
		while (c == 0);
		if (b == (int32_t)0x80000000UL)
			b = 0x7FFFFFFF;
		b %= c;
		bad = scale_check(log, bad, &n, a, b, (rnd() & 0x800) ? c : -c);
		bad = scale_check(log, bad, &n, b, a, c);
	}
	fprintf(log, "m68000_math: %lu checked, %lu wrong\n", n, bad);
	fclose(log);
	return 0;
}
