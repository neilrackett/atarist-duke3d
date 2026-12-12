/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * File: m68000_math_test.c
 * Description: Engine/src/m68000_math.S against libgcc's C, on a 68000:
 * edge cases, then 200,000 random multiplies and divides. tools/test/m68000_math.sh
 * builds it and runs it in Hatari; it writes MATHTEST.LOG.
 */

#include <stdint.h>
#include <stdio.h>

int64_t m68k_smul64(int32_t a, int32_t b);
int32_t m68k_div64(int64_t n, int32_t d);

static uint32_t seed = 12345;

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
	0x7FFF, -0x8000, 0x7FFFFFFF, -0x7FFFFFFF, (int32_t)0x80000000UL,
	0x12345678, -0x12345678, 16384, -16384, 1000000, -1000000
};
#define EDGES (int)(sizeof(edge) / sizeof(edge[0]))

int main(void)
{
	FILE *log = fopen("MATHTEST.LOG", "w");
	unsigned long bad = 0, n = 0;
	int i, j, k;

	if (log == NULL)
		return 1;
	for (i = 0; i < EDGES; i++)
		for (j = 0; j < EDGES; j++)
		{
			int64_t p = (int64_t)edge[i] * edge[j];
			if (m68k_smul64(edge[i], edge[j]) != p)
			{
				if (bad++ < 20)
					fprintf(log, "mul %ld %ld\n", (long)edge[i], (long)edge[j]);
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
		if (m68k_smul64(a, b) != p)
		{
			if (bad++ < 20)
				fprintf(log, "mul %ld %ld\n", (long)a, (long)b);
		}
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
	fprintf(log, "m68000_math: %lu checked, %lu wrong\n", n, bad);
	fclose(log);
	return 0;
}
