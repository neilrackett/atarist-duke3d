#ifndef _INCLUDE_PLATFORM_H_
#define _INCLUDE_PLATFORM_H_

#include <stdint.h>

#if (defined WIN32)
    #include "win32_compat.h"
#elif (defined UNIX)
    #include "unix_compat.h"
#elif (defined __APPLE__)
    #include "macos_compat.h"
#else
#error Define your platform!
#endif

#if (!defined __EXPORT__)
    #define __EXPORT__
#endif

uint16_t _swap16(uint16_t D);
unsigned int _swap32(unsigned int D);
#if (defined(PLATFORM_MACOSX) && defined(__ppc__)) || defined(__m68k__)
#define PLATFORM_BIGENDIAN 1
#define BUILDSWAP_INTEL16(x) _swap16(x)
#define BUILDSWAP_INTEL32(x) _swap32(x)
#else
#define PLATFORM_LITTLEENDIAN 1
#define BUILDSWAP_INTEL16(x) (x)
#define BUILDSWAP_INTEL32(x) (x)
#endif

/* A 68020 or later (gcc defines __mc68000__ for every 68k) */
#if defined(__m68k__) && (defined(__mc68020__) || defined(__mc68030__) || \
    defined(__mc68040__) || defined(__mc68060__) || defined(__M68020__))
#define M68K_020 1
#endif

#ifdef M68K_020
/* Leading zeros of a 32-bit value (32 for 0) in one bfffo: GCC 4.6's
   __builtin_clz calls libgcc's __clzsi2 instead. */
static inline int m68k_clz(uint32_t x)
{
    int n;
    __asm__ ("bfffo %1{#0:#0},%0" : "=d" (n) : "d" (x) : "cc");
    return n;
}
#endif

#endif  /* !defined _INCLUDE_PLATFORM_H_ */

/* end of platform.h ... */


