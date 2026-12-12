/*
 * "Build Engine & Tools" Copyright (c) 1993-1997 Ken Silverman
 * Ken Silverman's official web site: "http://www.advsys.net/ken"
 * See the included license file "BUILDLIC.TXT" for license info.
 * This file has been modified from Ken Silverman's original release
 */

#ifndef __PRAGMAS_H__
#define __PRAGMAS_H__

#include "platform.h" 

static inline void swapchar(uint8_t  *p1, uint8_t  *p2)
{ uint8_t  tmp = *p1; *p1 = *p2; *p2 = tmp; }
static inline void swapshort(short *p1, short *p2)
{ short tmp = *p1; *p1 = *p2; *p2 = tmp; }
static inline void swaplong(int32_t *p1, int32_t *p2)
{ int32_t tmp = *p1; *p1 = *p2; *p2 = tmp; }
static inline void swapchar2(uint8_t  *p1, uint8_t  *p2, int xsiz)
{
    swapchar(p1, p2);
    swapchar(p1 + 1, p2 + xsiz);
}

static inline int32_t msqrtasm(uint32_t input)
{
	uint32_t a,b;

	a = 0x40000000l;		// mov eax, 0x40000000
	b = 0x20000000l;		// mov ebx, 0x20000000
    
	do {				// begit:
		if (input >= a) {		// cmp ecx, eax	 /  jl skip
			input -= a;		// sub ecx, eax
			a += b*4;	// lea eax, [eax+ebx*4]
		}			// skip:
		a -= b;			// sub eax, ebx
		a >>= 1;		// shr eax, 1
		b >>= 2;		// shr ebx, 2
	}
    while (b);			// jnz begit
    
	if (input >= a)			// cmp ecx, eax
		a++;			// sbb eax, -1
    
	a >>= 1;			// shr eax, 1
    
	return a;
}

void vlin16first (int32_t i1, int32_t i2);

static inline int32_t sqr (int32_t input1) { return input1*input1; }

#if !defined(BUILD_C_DIV) && defined(__m68k__) && !defined(M68K_020)
/* The 68000 multiplies 16 bits by 16 and divides 32 by 16: libgcc's
   64-bit __muldi3 and __divdi3 cost some 770 and 4,700 cycles, these
   (m68000_math.S) 150 to 350 for the same results. */
int64_t m68k_smul64(int32_t a, int32_t b);
int32_t m68k_div64(int64_t n, int32_t d);
/* scale()'s product and quotient in one call */
int32_t m68k_scale(int32_t a, int32_t b, int32_t c);

/* Both factors in 16 bits (signed): their product in one muls.w, inline,
   where m68k_smul64's call costs some 300 cycles, most of them the call.
   gcc 4.6 calls __mulsi3 for a 16 by 16 multiply. */
#define M68K_FITS16(v)	((int32_t)(int16_t)(v) == (v))
static inline int32_t m68k_muls16(int32_t a, int32_t b)
{
	__asm__ ("muls.w %1,%0" : "+d" (a) : "d" (b) : "cc");
	return a;
}

/* a * b, C's 32 bits: inline when both fit 16 bits, where __mulsi3's call
   (m68000_math.S) costs some 200 cycles with the caller's part, this 90;
   for the collision's loops, whose products are mostly of coordinates'
   differences */
static inline int32_t m68k_mul32(int32_t a, int32_t b)
{
	if (M68K_FITS16(a) && M68K_FITS16(b))
		return m68k_muls16(a, b);
	return a * b;
}
#define MUL32(a, b)	m68k_mul32((a), (b))
#else
#define MUL32(a, b)	((a) * (b))
#endif

/* internal use:32x32 = 64bit */
static inline int64_t mul32_64(int32_t i1,int32_t i2)
{
#if !defined(BUILD_C_DIV) && defined(__m68k__) && !defined(M68K_020)
	return m68k_smul64(i1, i2);
#else
	return (int64_t)i1*i2;
#endif
}
#if !defined(BUILD_C_DIV) && defined(__m68k__) && !defined(M68K_020)
#define BUILD_DIV64(n, d) m68k_div64((n), (d))
#elif !defined(BUILD_C_DIV) && defined(__m68k__) && (defined(__mc68020__) || defined(__mc68030__) || defined(__mc68040__) || defined(__mc68060__))
/* The 68020 and later divide 64 bits by 32 in one instruction, where gcc
   calls libgcc's 64/64 __divdi3 (some 1,600 cycles on a TT). divs.l sets
   V and changes nothing when the quotient overflows 32 bits; the C then
   gives what the C always gave, the quotient's low 32 bits. Ken's x86
   pragmas faulted there instead, so the game seldom asks. */
static inline int32_t m68k_div64(int64_t n, int32_t d)
{
	int32_t lo = (int32_t)n, hi = (int32_t)(n >> 32);
	uint8_t ov;
	__asm__ ("divs.l %3,%1:%0\n\tsvs %2"
	         : "+d" (lo), "+d" (hi), "=d" (ov)
	         : "d" (d)
	         : "cc");
	if (__builtin_expect(ov, 0))
		return (int32_t)(n / d);
	return lo;
}
#define BUILD_DIV64(n, d) m68k_div64((n), (d))
#else
#define BUILD_DIV64(n, d) ((int32_t)((int64_t)(n) / (int64_t)(d)))
#endif

static inline int scale (int32_t input1, int32_t input2, int32_t input3)
{
#if !defined(BUILD_C_DIV) && defined(__m68k__) && !defined(M68K_020)
	return m68k_scale(input1, input2, input3);
#else
	return (int)BUILD_DIV64(mul32_64(input1,input2), input3);
#endif
}
static inline int scaleup(int32_t input1, int32_t input2, int32_t input3)
{
	// tanguyf: 2020-05-03: when patchstatusbar() is called, it can sometimes not clear the entire area,
	// leaving ghost pixels from the previous frame at certain resolutions (e.g. ammo counter leaving the bottom part of the previous
	// digits).
	//
	// This does not append when the Y resolution is a multiple of 200 (from 320x200) and therefore the division has no remainder.
	// Although not all non-multiple-of-200 resolutions seem to exhibit the problem.
	// 
	// I believe this is caused by division round-down vs round-up, and other inconsistencies in the engine
	// (keep in mind that 4K resolution did not exist when this engine was created). But verifying it in a consistent manner
	// would take quite a while.
	//
	// This is my attempt at fixing the problem, by making patchstatusbar() use round-up division here to always clear
	// the boundary pixels in case the division has a remainder.
	return (int)BUILD_DIV64(mul32_64(input1, input2) + input3 - 1, input3);
}
static inline int mulscale (int32_t input1, int32_t input2, int32_t input3)
{
#ifdef M68K_FITS16
	/* the product in 31 bits: a long's shift gives the 64 bits' */
	if (M68K_FITS16(input1) && M68K_FITS16(input2))
	{
		int32_t p = m68k_muls16(input1, input2);
		return input3 < 32 ? p >> input3 : p >> 31;
	}
#endif
	return (int)(mul32_64(input1,input2)>>input3);
}
static inline int dmulscale  (int32_t input1, int32_t input2, int32_t input3,int32_t input4,int32_t input5)
{
#ifdef M68K_FITS16
	/* the sum in a long but for 2^31, -32768 squared twice, which the
	   long can't hold and the 64 bits take */
	if (M68K_FITS16(input1) && M68K_FITS16(input2) &&
	    M68K_FITS16(input3) && M68K_FITS16(input4))
	{
		uint32_t s = (uint32_t)m68k_muls16(input1, input2) +
		             (uint32_t)m68k_muls16(input3, input4);
		if (s != 0x80000000UL)
			return input5 < 32 ? (int32_t)s >> input5 : (int32_t)s >> 31;
	}
#endif
	return (int)((mul32_64(input1,input2) + mul32_64(input3,input4))>>input5);
}
static inline int tmulscale(int32_t i1, int32_t i2, int32_t i3, int32_t i4, int32_t i5, int32_t i6,int32_t shift)
{
	return (int)((mul32_64(i1,i2) + mul32_64(i3,i4) + mul32_64(i5,i6))>>shift);
}
static inline int32_t divscale(int32_t i1, int32_t i2, int32_t i3)
{
	return BUILD_DIV64((int64_t)i1<<i3, i2);
}

#define DEFFUNCS \
DEFFUN(1)\
DEFFUN(2)\
DEFFUN(3)\
DEFFUN(4)\
DEFFUN(5)\
DEFFUN(6)\
DEFFUN(7)\
DEFFUN(8)\
DEFFUN(9)\
DEFFUN(10)\
DEFFUN(11)\
DEFFUN(12)\
DEFFUN(13)\
DEFFUN(14)\
DEFFUN(15)\
DEFFUN(16)\
DEFFUN(17)\
DEFFUN(18)\
DEFFUN(19)\
DEFFUN(20)\
DEFFUN(21)\
DEFFUN(22)\
DEFFUN(23)\
DEFFUN(24)\
DEFFUN(25)\
DEFFUN(26)\
DEFFUN(27)\
DEFFUN(28)\
DEFFUN(29)\
DEFFUN(30)\
DEFFUN(31)\
DEFFUN(32)

#define DEFFUN(N) \
static inline int32_t mulscale##N(int32_t input1, int32_t input2) \
{ return mulscale(input1,input2,N); }
DEFFUNCS
#undef DEFFUN

#define DEFFUN(N) \
static inline int32_t dmulscale##N(int32_t input1, int32_t input2,int32_t input3,int32_t input4) \
{ return dmulscale(input1,input2,input3,input4,N); }
DEFFUNCS
#undef DEFFUN

#define DEFFUN(N) \
static inline int32_t tmulscale##N(int32_t i1, int32_t i2,int32_t i3,int32_t i4,int32_t i5,int32_t i6) \
{ return tmulscale(i1,i2,i3,i4,i5,i6,N); }
DEFFUNCS
#undef DEFFUN

#define DEFFUN(N) \
static inline int32_t divscale##N(int32_t input1, int32_t input2) \
{ return divscale(input1,input2,N); }
DEFFUNCS
#undef DEFFUN

static inline int ksgn(int32_t i1)
{
  if (i1 < 0) return -1;
  else if (i1 > 0) return 1;
  else return 0;
}

static inline int sgn(int32_t i1) { return ksgn(i1); }
static inline int klabs (int32_t i1)
{
  if (i1 < 0) i1 = -i1;
  return i1;
}
static inline int mul3 (int32_t i1) { return i1*3; }
static inline int mul5 (int32_t i1) { return i1*5; }
static inline int mul9 (int32_t i1) { return i1*9; }

void copybufreverse(void *S, void *D, int32_t c);
void copybuf(void *s, void *d, int32_t c);
void clearbuf(void *d, int32_t c, int32_t a);
void clearbufbyte(void *D, int32_t c, int32_t a);
void copybufbyte(void *S, void *D, int32_t c);

void qinterpolatedown16 (int32_t* bufptr, int32_t num, int32_t val, int32_t add);
void qinterpolatedown16short (int32_t* bufptr, int32_t num, int32_t val, int32_t add);

#endif /* !defined _INCLUDE_PRAGMAS_H_ */


