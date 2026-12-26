/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The Atari's sound effects (PORT_STDL): the calls of fx_man.h the game
 * makes, on a mixer of the port's own. The Apogee Sound System's mixer
 * (multivoc.c, mv_mix.c) interpolates each sample as a cubic, sums the
 * voices as doubles and divides once a sample a voice: on a 68030 with
 * no FPU that is library calls, far more than the sound is worth.
 *
 * The DMA sound loops a ring of ST-RAM at 12517Hz, signed 8 bits mono, a
 * rate an STE, a TT and a Falcon all play (STDL_PlaySampleLoop), and a
 * callback on the vertical blank (STDL_AddVBL) mixes the voices into it a
 * little ahead of where the DMA reads (STDL_SamplePosition), as STDL's
 * mixahead example does once a frame. So a sound is heard a VBL or two
 * after it starts however long a frame takes, where STDL's ring device,
 * refilled from the pump, holds a sound back by half its ring (164ms) and
 * plays silence if a frame takes more than 150ms.
 *
 * A voice steps through its samples nearest-neighbour, 16.16 a sample of
 * the mix (its own rate, times its pitch), through its level's table (64
 * levels, as the original's) into a sum a sample, which a table clips to
 * the DMA's 8 bits. On a 68020 and above the loop is six instructions of
 * assembler; its C twin is the 68000's, and fx_check()'s reference.
 *
 * What the VBL and the game share: a voice is the VBL's to mix while it
 * is active and not claimed. The game starts one by filling it inactive
 * and then setting it active, and stops one by claiming it with a bset,
 * which no interrupt can split; the VBL claims one whose samples end.
 * Whoever claims a voice calls its callback (TestCallBack: the count of a
 * sound's voices, and the lock that keeps its samples in the cache): the
 * game at once, as MV_Kill did, and the VBL through a queue the game
 * empties at its next call here, so that the game's arrays never change
 * under it.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mint/osbind.h>
#include <stdl/stdl_audio.h>
#include <stdl/stdl_vbl.h>
#include <stdl/stdl_video.h>
#include <stdl/stdl_time.h>

#include "fx_man.h"
#include "pitch.h"
#include "../sounddebugdefs.h"

#if defined(__mc68020__) || defined(__mc68030__) || \
    defined(__mc68040__) || defined(__mc68060__)
#define FX_ASM 1
#else
#define FX_ASM 0
#endif

#define FX_RATE      12517
#define FX_RING      4096      /* samples (bytes) the DMA loops: 0.33s */
#define FX_LEAD      512       /* mixed ahead of the DMA: 41ms         */
#define FX_RESTART   64        /* after a late VBL, mixing starts this
                                * far ahead of the DMA                  */
#define FX_MAXVOICES 16
#define FX_LEVELS    64        /* the original's MV_MaxVolume + 1       */
#define FX_CLIP      (FX_MAXVOICES * 128)
#define FX_QUEUE     32        /* more than the voices: a power of 2    */

typedef struct
{
    /* the samples playing: the VBL's while the voice is */
    const uint8_t *data;       /* this block's: unsigned 8 bits, or 16 LE */
    uint32_t len;              /* its samples                            */
    uint32_t pos, frac;        /* the next sample, and 16 bits past it   */
    uint32_t step;             /* a mixed sample's, 16.16                */
    const int16_t *vol;        /* the level's table, NULL for level 0    */
    const uint8_t *next;       /* the next VOC block's header, or NULL   */
    const uint8_t *loop;       /* where a loop goes back to, or NULL     */
    uint32_t loopsize;         /* its samples                            */
    int32_t loopstart, loopend;/* a VOC's loop, until its first block    */
    const uint8_t *rep;        /* a VOC repeat's start, and its count    */
    uint32_t repcount;
    uint32_t rate, pitch;      /* the block's rate, the pitch's scale    */
    uint8_t bits, wav;
    /* the game's */
    int handle, priority;
    uint32_t callbackval, order;
    volatile uint8_t active, claimed;
} FXVoice;

static FXVoice fx_voice[FX_MAXVOICES];
static int fx_voices;
static int fx_installed;
static int fx_handle = 0;
static uint32_t fx_order;
static int fx_total = 255;     /* FX_SetVolume's */
static int fx_reverse;
static int fx_error = FX_Ok;
static void (*fx_callback)(int32_t);

/* FX_Init's block, so that a build with no sound has none of it: */
static int16_t *fx_vol;        /* FX_LEVELS tables of 256        */
static int16_t *fx_sum;        /* a sum a sample, FX_LEAD        */
static int8_t *fx_clip;        /* a sum's sample, from -FX_CLIP  */
#define FX_BLOCK ((FX_LEVELS * 256 + FX_LEAD) * sizeof(int16_t) + 2 * FX_CLIP)

static int8_t *fx_ring;        /* ST-RAM: the DMA reads it */
static int fx_fill, fx_last;   /* the next sample to mix; where the DMA was */

/* finished voices' callbacks, the VBL's to add to, the game's to call */
static volatile uint32_t fx_q[FX_QUEUE];
static volatile uint8_t fx_qhead, fx_qtail;

/* for the timedemo's log */
static volatile uint32_t fx_late, fx_mixed, fx_vbls;

static uint32_t le16(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8;
}

static uint32_t le32(const uint8_t *p)
{
    return le16(p) | le16(p + 2) << 16;
}

/* the original's MV_GetVolumeTable, mono: MIX_VOLUME, then the total */
static const int16_t *fx_table(int vol)
{
    int level;

    if (vol < 0)
        vol = 0;
    if (vol > 255)
        vol = 255;
    level = ((vol * FX_LEVELS) >> 8) * fx_total / 255;
    return level ? fx_vol + (level << 8) : NULL;
}

/* a 3D sound's level, as MV_PlayVOC3D's mid: louder nearer */
static int fx_mid(int distance)
{
    if (distance < 0)
        distance = -distance;
    return distance > 255 ? 0 : 255 - distance;
}

static void fx_setstep(FXVoice *v)
{
    v->step = (uint32_t)(((uint64_t)v->rate * v->pitch) / FX_RATE);
    if (v->step == 0)
        v->step = 1;
}

/* the voice's next VOC block of samples, MV_GetNextVOCBlock's walk with
   the file's numbers read little-endian; 0 at the end */
static int fx_voc_block(FXVoice *v)
{
    const uint8_t *p = v->next;
    uint32_t len = 0, rate = v->rate, tc = 0;
    int last = 0, pack = 0, mode = 0, bits = v->bits;

    for (;;)
    {
        int type;

        if (p == NULL)
            return 0;
        type = p[0];
        len = p[1] | (uint32_t)p[2] << 8 | (uint32_t)p[3] << 16;
        p += 4;
        switch (type)
        {
            case 0:
                return 0;
            case 1:
                if (last != 8)
                {
                    tc = (uint32_t)p[0] << 8;
                    pack = p[1];
                }
                p += 2;
                len -= 2;
                rate = 256000000UL / (65536 - tc);
                if (pack == 0 && mode == 0)
                {
                    bits = 8;
                    goto found;
                }
                p += len;
                mode = 0;
                break;
            case 2:
                goto found;
            case 6:
                if (v->loopend < 0)
                {
                    v->repcount = le16(p);
                    v->rep = p + len;
                }
                p += len;
                break;
            case 7:
                p += len;
                if (last == 6)
                    v->repcount = 0;
                else if (v->repcount > 0 && v->rep != NULL)
                {
                    p = v->rep;
                    if (v->repcount < 0xffff && --v->repcount == 0)
                        v->rep = NULL;
                }
                break;
            case 8:
                tc = le16(p);
                pack = p[2];
                mode = p[3];
                p += len;
                break;
            case 9:
                rate = le32(p);
                if (p[4] == 8 && p[5] == 1 && le16(p + 6) == 0)
                    bits = 8;
                else if (p[4] == 16 && p[5] == 1 && le16(p + 6) == 4)
                    bits = 16;
                else
                {
                    p += len;
                    break;
                }
                p += 12;
                len -= 12;
                goto found;
            case 3:
            case 4:
            case 5:
                p += len;
                break;
            default:
                return 0;
        }
        last = type;
    }

found:
    v->next = p + len;
    v->data = p;
    v->bits = (uint8_t)bits;
    v->rate = rate;
    fx_setstep(v);
    /* a loop asked for is the first block's, its ends offsets into it in
       bytes, the end no further than the block's */
    if (v->loopstart >= 0 && v->loopend >= 0)
    {
        uint32_t end = (uint32_t)v->loopend;

        if (len > end)
            len = end;
        else
            end = len;
        if ((uint32_t)v->loopstart < end)
        {
            v->loop = p + v->loopstart;
            v->loopsize = end - (uint32_t)v->loopstart;
            if (bits == 16)
                v->loopsize /= 2;
        }
        v->loopstart = v->loopend = -1;
    }
    if (bits == 16)
        len /= 2;
    v->len = len;
    v->pos = 0;
    return 1;
}

/* past the end of a block: the loop, or the next block; 0 at the end */
static int fx_next(FXVoice *v)
{
    do
    {
        if (v->loop != NULL)
        {
            if (v->loopsize == 0)
                return 0;
            v->data = v->loop;
            v->len = v->loopsize;
            v->pos = 0;
        }
        else if (v->wav || !fx_voc_block(v))
            return 0;
    }
    while (v->len == 0);
    return 1;
}

/* n samples of 8 bits through tab into dst, stepping v: added to dst, or
   with store, put there (the first voice of a run, so that no clear of
   the sums comes first) */
#define FX_LOOP(op) \
        "1:\tmove.b (%[src],%[p].l),%[t]\n\t" \
        "move.w (%[tab],%[t].w*2),%[s]\n\t" \
        op "  %[s],(%[dst])+\n\t" \
        "add.w  %[sf],%[f]\n\t" \
        "addx.l %[si],%[p]\n\t" \
        "dbf    %[c],1b"
static void fx_mix8(FXVoice *v, const int16_t *tab, int16_t *dst, int n,
                    int store)
{
    const uint8_t *src = v->data;
    uint32_t p = v->pos, f = v->frac;
#if FX_ASM
    const uint32_t si = v->step >> 16, sf = v->step & 0xffff;
    uint32_t t = 0, s;
    int c = n - 1;

    if (store)
        __asm__ volatile (FX_LOOP("move.w")
            : [p] "+d" (p), [f] "+d" (f), [dst] "+a" (dst), [c] "+d" (c),
              [t] "+d" (t), [s] "=&d" (s)
            : [src] "a" (src), [tab] "a" (tab), [sf] "d" (sf), [si] "d" (si)
            : "cc", "memory");
    else
        __asm__ volatile (FX_LOOP("add.w ")
            : [p] "+d" (p), [f] "+d" (f), [dst] "+a" (dst), [c] "+d" (c),
              [t] "+d" (t), [s] "=&d" (s)
            : [src] "a" (src), [tab] "a" (tab), [sf] "d" (sf), [si] "d" (si)
            : "cc", "memory");
    v->pos = p;
    v->frac = f & 0xffff;
#else
    const uint32_t step = v->step;
    int i;

    for (i = 0; i < n; i++)
    {
        dst[i] = (int16_t)((store ? 0 : dst[i]) + tab[src[p]]);
        f += step;
        p += f >> 16;
        f &= 0xffff;
    }
    v->pos = p;
    v->frac = f;
#endif
}

/* the same in C, for 16 bits (the high byte, signed) and for fx_check */
static void fx_mix_c(FXVoice *v, const int16_t *tab, int16_t *dst, int n,
                     int store)
{
    const uint8_t *src = v->data;
    const int wide = v->bits == 16;
    uint32_t p = v->pos, f = v->frac;
    int i;

    for (i = 0; i < n; i++)
    {
        const int16_t x = tab[wide ? (uint8_t)(src[2 * p + 1] ^ 0x80)
                                   : src[p]];

        dst[i] = (int16_t)((store ? 0 : dst[i]) + x);
        f += v->step;
        p += f >> 16;
        f &= 0xffff;
    }
    v->pos = p;
    v->frac = f;
}

/* n samples of v into dst, or with store all n put there, zeros where it
   is silent or has ended; 0 once its samples have ended */
static int fx_mix_voice(FXVoice *v, int16_t *dst, int n, int store)
{
    while (n > 0)
    {
        uint32_t left;
        int k = n;

        if (v->pos >= v->len)
        {
            if (!fx_next(v))
            {
                if (store)
                    memset(dst, 0, (size_t)n * sizeof(dst[0]));
                return 0;
            }
            continue;
        }
        /* the last sample read is (frac + step * (k - 1)) >> 16 past pos:
           near the end, as many as the block has (left << 16 then fits,
           as left is at most a step of 16 times FX_LEAD) */
        left = v->len - v->pos;
        if ((v->frac + v->step * (uint32_t)(k - 1)) >> 16 >= left)
            k = (int)(((left << 16) - v->frac + v->step - 1) / v->step);
        if (k > 0)
        {
            const int16_t *tab = v->vol;

            if (tab == NULL)
            {
                const uint32_t f = v->frac + v->step * (uint32_t)k;

                v->pos += f >> 16;
                v->frac = f & 0xffff;
                if (store)
                    memset(dst, 0, (size_t)k * sizeof(dst[0]));
            }
            else if (v->bits == 8)
                fx_mix8(v, tab, dst, k, store);
            else
                fx_mix_c(v, tab, dst, k, store);
            fx_mixed += k;
            dst += k;
            n -= k;
        }
        if (v->pos >= v->len && !fx_next(v))
        {
            if (store && n > 0)
                memset(dst, 0, (size_t)n * sizeof(dst[0]));
            return 0;
        }
    }
    return 1;
}

/* n sums (n even, and never 0: 1 or less would go round 65,536 times)
   clipped into d, two samples a write: d is ST-RAM, which a TT reaches
   16 bits at a time */
static void fx_clip_out(const int16_t *sum, int8_t *d, int n)
{
#ifdef __m68k__
    uint32_t x, y;
    int c = n / 2 - 1;

    __asm__ volatile (
        "1:\tmove.w (%[sum])+,%[x]\n\t"
        "move.b (%[clip],%[x].w),%[y]\n\t"
        "lsl.w  #8,%[y]\n\t"
        "move.w (%[sum])+,%[x]\n\t"
        "move.b (%[clip],%[x].w),%[y]\n\t"
        "move.w %[y],(%[d])+\n\t"
        "dbf    %[c],1b"
        : [sum] "+a" (sum), [d] "+a" (d), [c] "+d" (c), [x] "=&d" (x),
          [y] "=&d" (y)
        : [clip] "a" (fx_clip)
        : "cc", "memory");
#else
    int i;

    for (i = 0; i < n; i++)
        d[i] = fx_clip[sum[i]];
#endif
}

/* n samples (an even number) at fx_ring + fx_fill */
static void fx_run(int n)
{
    int i, stored = 0;

    for (i = 0; i < fx_voices; i++)
    {
        FXVoice *v = &fx_voice[i];

        if (!v->active || v->claimed)
            continue;
        if (!fx_mix_voice(v, fx_sum, n, !stored))
        {
            uint8_t h = fx_qhead;

            v->claimed = 0x80;
            fx_q[h & (FX_QUEUE - 1)] = v->callbackval;
            fx_qhead = (uint8_t)(h + 1);
        }
        stored = 1;
    }
    /* with no voice the ring is silent there: the VBL cleared it */
    if (stored)
        fx_clip_out(fx_sum, fx_ring + fx_fill, n);
    fx_fill = (fx_fill + n) & (FX_RING - 1);
}

/* Each vertical blank: what the DMA played since the last cleared, so
   that a late VBL plays silence and not the ring again, then the voices
   mixed up to FX_LEAD ahead of the DMA.

   The position is rounded down to a word, so that every run mixed is
   even, as fx_clip_out needs. An STE's or a TT's counter steps in words,
   but a Falcon's, in Hatari at least, gives odd bytes too, and a run of
   one sample then wrote 128 KB from the ring on: over the program, which
   on TOS 4.04 lies just above it (bombs in the first demo). */
static void fx_vbl(void)
{
    const int play = (int)STDL_SamplePosition() & ~1;   /* < 0 stays so */
    int played, mixed, ahead;

    if (play < 0)
        return;
    fx_vbls++;
    played = (play - fx_last) & (FX_RING - 1);
    if (played)
    {
        const int first = FX_RING - fx_last < played ? FX_RING - fx_last : played;

        memset(fx_ring + fx_last, 0, (size_t)first);
        memset(fx_ring, 0, (size_t)(played - first));
    }
    mixed = (fx_fill - fx_last) & (FX_RING - 1);
    if (played > mixed)
    {
        fx_late++;
        fx_fill = (play + FX_RESTART) & (FX_RING - 1);
    }
    ahead = (fx_fill - play) & (FX_RING - 1);
    while (ahead < FX_LEAD)
    {
        int n = FX_LEAD - ahead;

        if (n > FX_RING - fx_fill)
            n = FX_RING - fx_fill;
        fx_run(n);
        ahead += n;
    }
    fx_last = play;
}

/* 1 if this call claimed v, 0 if the VBL or an earlier call had */
static int fx_claim(FXVoice *v)
{
#ifdef __m68k__
    uint8_t was;

    __asm__ volatile ("bset #7,%1\n\tsne %0"
                      : "=d" (was), "+m" (v->claimed) : : "cc");
    return !was;
#else
    if (v->claimed)
        return 0;
    v->claimed = 0x80;
    return 1;
#endif
}

static void fx_called(uint32_t val)
{
    --sounddebugActiveSounds;
    ++sounddebugDeallocateSoundCalls;
    if (fx_callback != NULL)
        fx_callback((int32_t)val);
}

/* the callbacks of the voices whose samples ended */
static void fx_drain(void)
{
    while (fx_qtail != fx_qhead)
    {
        const uint32_t val = fx_q[fx_qtail & (FX_QUEUE - 1)];

        fx_qtail = (uint8_t)(fx_qtail + 1);
        fx_called(val);
    }
}

/* MV_Kill: stopped, and its callback called now */
static void fx_kill(FXVoice *v)
{
    if (fx_claim(v))
    {
        v->active = 0;
        fx_called(v->callbackval);
    }
}

static int fx_live(const FXVoice *v)
{
    return v->active && !v->claimed;
}

static FXVoice *fx_find(int handle)
{
    int i;

    for (i = 0; i < fx_voices; i++)
        if (fx_live(&fx_voice[i]) && fx_voice[i].handle == handle)
            return &fx_voice[i];
    return NULL;
}

/* the playing voice of the lowest priority, the oldest of those */
static FXVoice *fx_lowest(void)
{
    FXVoice *low = NULL;
    int i;

    for (i = 0; i < fx_voices; i++)
    {
        FXVoice *v = &fx_voice[i];

        if (fx_live(v) && (low == NULL || v->priority < low->priority ||
            (v->priority == low->priority && v->order < low->order)))
            low = v;
    }
    return low;
}

/* MV_AllocVoice: a free voice, or the lowest playing one's if this
   priority is at least its, stopped */
static FXVoice *fx_alloc(int priority)
{
    FXVoice *low;
    int i;

    for (i = 0; i < fx_voices; i++)
        if (!fx_live(&fx_voice[i]))
            break;
    if (i < fx_voices)
        low = &fx_voice[i];
    else
    {
        low = fx_lowest();
        if (low == NULL || priority < low->priority)
            return NULL;
        fx_kill(low);
    }
    low->active = 0;
    return low;
}

/* the voice filled, handed to the VBL */
static int fx_start(FXVoice *v, int vol, int priority, uint32_t callbackval)
{
    do
        if (++fx_handle < 1)
            fx_handle = 1;
    while (fx_find(fx_handle) != NULL);
    v->handle = fx_handle;
    v->priority = priority;
    v->callbackval = callbackval;
    v->order = ++fx_order;
    v->vol = fx_table(vol);
    v->claimed = 0;
    __asm__ volatile ("" : : : "memory");
    v->active = 1;
    ++sounddebugActiveSounds;
    ++sounddebugAllocateSoundCalls;
    return v->handle;
}

char *FX_ErrorString(int ErrorNumber)
{
    switch (ErrorNumber)
    {
        case FX_Warning:
        case FX_Error:
            return FX_ErrorString(fx_error);
        case FX_Ok:
            return "Fx ok.";
        case FX_SoundCardError:
            return "No DMA sound, or its sound DMA in use.";
        case FX_MultiVocError:
            return "No voice to play the sound, or not a sound.";
        default:
            return "Unknown Fx error code.";
    }
}

int FX_Init(int SoundCard, int numvoices, int numchannels, int samplebits,
            int mixrate)
{
    long ring;
    int i, l;

    (void)SoundCard;
    (void)numchannels;
    (void)samplebits;
    (void)mixrate;
    if (fx_installed)
        FX_Shutdown();
    fx_voices = numvoices < 1 ? 1 : numvoices > FX_MAXVOICES ? FX_MAXVOICES
                                                             : numvoices;
    memset(fx_voice, 0, sizeof(fx_voice));
    fx_qhead = fx_qtail = 0;
    fx_late = fx_mixed = fx_vbls = 0;

    fx_vol = (int16_t *)malloc(FX_BLOCK);
    ring = Sversion() >= 0x1900 ? Mxalloc(FX_RING, 0) : Malloc(FX_RING);
    if (fx_vol == NULL || ring <= 0)
    {
        free(fx_vol);
        fx_vol = NULL;
        if (ring > 0)
            Mfree((void *)ring);
        fx_error = FX_SoundCardError;
        return FX_Error;
    }
    fx_ring = (int8_t *)ring;
    fx_sum = fx_vol + FX_LEVELS * 256;
    fx_clip = (int8_t *)(fx_sum + FX_LEAD) + FX_CLIP;
    for (l = 0; l < FX_LEVELS; l++)
        for (i = 0; i < 256; i++)
            fx_vol[(l << 8) + i] = (int16_t)((i - 128) * l / (FX_LEVELS - 1));
    for (i = -FX_CLIP; i < FX_CLIP; i++)
        fx_clip[i] = (int8_t)(i < -128 ? -128 : i > 127 ? 127 : i);
    memset(fx_ring, 0, FX_RING);
    fx_fill = fx_last = 0;

    if (STDL_PlaySampleLoop(fx_ring, FX_RING, FX_RATE) < 0)
    {
        printf("Sound: %s\n", STDL_GetError());
        Mfree(fx_ring);
        free(fx_vol);
        fx_ring = NULL;
        fx_vol = NULL;
        fx_error = FX_SoundCardError;
        return FX_Error;
    }
    fx_installed = 1;
    fx_vbl();               /* the first FX_LEAD, at once */
    if (STDL_AddVBL(fx_vbl) < 0)
    {
        printf("Sound: %s\n", STDL_GetError());
        FX_Shutdown();
        fx_error = FX_SoundCardError;
        return FX_Error;
    }
    return FX_Ok;
}

int FX_Shutdown(void)
{
    if (!fx_installed)
        return FX_Ok;
    FX_StopAllSounds();
    STDL_RemoveVBL(fx_vbl);
    STDL_StopSample();
    Mfree(fx_ring);
    free(fx_vol);
    fx_ring = NULL;
    fx_vol = NULL;
    fx_installed = 0;
    return FX_Ok;
}

int FX_SetCallBack(void (*function)(int32_t))
{
    fx_callback = function;
    return FX_Ok;
}

void FX_SetVolume(int volume)
{
    fx_total = volume < 0 ? 0 : volume > 255 ? 255 : volume;
}

void FX_SetReverseStereo(int setting)
{
    fx_reverse = setting;
}

int FX_GetReverseStereo(void)
{
    return fx_reverse;
}

/* no reverb: a game in mono at 12517Hz has no room for it */
void FX_SetReverb(int reverb)
{
    (void)reverb;
}

void FX_SetReverbDelay(int delay)
{
    (void)delay;
}

int FX_VoiceAvailable(int priority)
{
    FXVoice *low;
    int i;

    if (!fx_installed)
        return 0;
    fx_drain();
    for (i = 0; i < fx_voices; i++)
        if (!fx_live(&fx_voice[i]))
            return 1;
    low = fx_lowest();
    return low != NULL && priority >= low->priority;
}

int FX_PlayLoopedVOC(uint8_t *ptr, int32_t loopstart, int32_t loopend,
                     int32_t pitchoffset, int32_t vol, int32_t left,
                     int32_t right, int32_t priority, uint32_t callbackval)
{
    FXVoice *v;

    (void)left;
    (void)right;
    if (!fx_installed)
        return FX_Warning;
    fx_drain();
    if (strncmp((const char *)ptr, "Creative Voice File", 19) != 0 ||
        (v = fx_alloc(priority)) == NULL)
    {
        fx_error = FX_MultiVocError;
        return FX_Warning;
    }
    v->wav = 0;
    v->bits = 8;
    v->next = ptr + le16(ptr + 0x14);
    v->loop = NULL;
    v->rep = NULL;
    v->repcount = 0;
    v->loopstart = loopstart < 0 ? -1 : loopstart;
    v->loopend = loopstart < 0 ? -1 : loopend;
    v->pitch = PITCH_GetScale(pitchoffset);
    v->rate = 11025;
    v->frac = 0;
    if (!fx_voc_block(v))
    {
        /* nothing to play: the VBL ends it at once, as the original's */
        v->len = v->pos = 0;
        v->next = NULL;
        v->loop = NULL;
        v->step = 1;
    }
    return fx_start(v, vol, priority, callbackval);
}

int FX_PlayLoopedWAV(uint8_t *ptr, int32_t loopstart, int32_t loopend,
                     int32_t pitchoffset, int32_t vol, int32_t left,
                     int32_t right, int32_t priority, uint32_t callbackval)
{
    const uint8_t *data;
    uint32_t size, length, bits, absend;
    FXVoice *v;

    (void)left;
    (void)right;
    if (!fx_installed)
        return FX_Warning;
    fx_drain();
    data = ptr + 20 + le32(ptr + 16);
    bits = le16(ptr + 34);
    if (memcmp(ptr, "RIFF", 4) != 0 || memcmp(ptr + 8, "WAVE", 4) != 0 ||
        memcmp(ptr + 12, "fmt ", 4) != 0 || le16(ptr + 20) != 1 ||
        le16(ptr + 22) != 1 || (bits != 8 && bits != 16) ||
        memcmp(data, "data", 4) != 0 || (v = fx_alloc(priority)) == NULL)
    {
        fx_error = FX_MultiVocError;
        return FX_Warning;
    }
    /* MV_PlayLoopedWAV's: the loop's ends in samples, played from the
       start to its end, then from its start */
    size = le32(data + 4);
    length = bits == 16 ? size / 2 : size;
    v->wav = 1;
    v->bits = (uint8_t)bits;
    v->data = data + 8;
    v->next = NULL;
    v->loop = NULL;
    v->rep = NULL;
    v->loopstart = v->loopend = -1;
    v->len = length;
    absend = loopend < 0 ? 0 : (uint32_t)loopend < length ? (uint32_t)loopend
                                                          : length;
    if (loopstart >= 0 && (uint32_t)loopstart < length &&
        (uint32_t)loopstart < absend)
    {
        v->len = absend;
        v->loop = v->data + (bits == 16 ? 2 : 1) * (uint32_t)loopstart;
        v->loopsize = absend - (uint32_t)loopstart;
    }
    v->pos = v->frac = 0;
    v->rate = le32(ptr + 24);
    v->pitch = PITCH_GetScale(pitchoffset);
    fx_setstep(v);
    return fx_start(v, vol, priority, callbackval);
}

int FX_PlayVOC3D(uint8_t *ptr, int32_t pitchoffset, int32_t angle,
                 int32_t distance, int32_t priority, uint32_t callbackval)
{
    const int mid = fx_mid(distance);

    (void)angle;
    return FX_PlayLoopedVOC(ptr, -1, -1, pitchoffset, mid, mid, mid,
                            priority, callbackval);
}

int FX_PlayWAV3D(uint8_t *ptr, int pitchoffset, int angle, int distance,
                 int priority, uint32_t callbackval)
{
    const int mid = fx_mid(distance);

    (void)angle;
    return FX_PlayLoopedWAV(ptr, -1, -1, pitchoffset, mid, mid, mid,
                            priority, callbackval);
}

int32_t FX_Pan3D(int handle, int angle, int distance)
{
    FXVoice *v;

    (void)angle;
    if (!fx_installed)
        return FX_Warning;
    fx_drain();
    v = fx_find(handle);
    if (v == NULL)
    {
        fx_error = FX_MultiVocError;
        return FX_Warning;
    }
    v->vol = fx_table(fx_mid(distance));
    return FX_Ok;
}

int32_t FX_StopSound(int handle)
{
    FXVoice *v;

    if (!fx_installed)
        return FX_Warning;
    fx_drain();
    v = fx_find(handle);
    if (v == NULL)
    {
        fx_error = FX_MultiVocError;
        return FX_Warning;
    }
    fx_kill(v);
    return FX_Ok;
}

int32_t FX_StopAllSounds(void)
{
    int i;

    if (!fx_installed)
        return FX_Ok;
    fx_drain();
    for (i = 0; i < fx_voices; i++)
        if (fx_live(&fx_voice[i]))
            fx_kill(&fx_voice[i]);
    return FX_Ok;
}

/* the timedemo's line: what the VBL mixed */
void FX_Stats(char *buf, int size)
{
    if (!fx_installed)
    {
        snprintf(buf, (size_t)size, "sound: off");
        return;
    }
    {
        int i, live = 0;

        for (i = 0; i < fx_voices; i++)
            live += fx_live(&fx_voice[i]);
        snprintf(buf, (size_t)size,
                 "sound: %d voices at %dHz, %lu samples of voices mixed in "
                 "%lu VBLs, %lu late, %d playing at the end, %lu started",
                 fx_voices, FX_RATE, (unsigned long)fx_mixed,
                 (unsigned long)fx_vbls, (unsigned long)fx_late, live,
                 (unsigned long)fx_order);
    }
}

/*
 * +fxcheck: the mixer against its C twin, random samples, steps, phases
 * and levels, on the machine (where the twin is the 68000's and the
 * assembler a 68030's), and the time each takes. Returns the runs whose
 * sums or positions differ.
 */
int FX_Check(int runs)
{
    static uint8_t src[4096];
    static int16_t a[FX_LEAD], b[FX_LEAD];
    static int16_t tabs[FX_LEVELS * 256];
    static int8_t out[FX_LEAD];
    uint32_t seed = 12345;
    int r, i, store, bad = 0;

    if (fx_clip == NULL)    /* FX_Init's tables */
    {
        puts("fxcheck: sound off");
        return 0;
    }
    for (i = 0; i < FX_LEVELS * 256; i++)
        tabs[i] = (int16_t)(((i & 255) - 128) * (i >> 8) / (FX_LEVELS - 1));
    for (i = 0; i < (int)sizeof(src); i++)
    {
        seed = seed * 1103515245 + 12345;
        src[i] = (uint8_t)(seed >> 16);
    }
    for (r = 0; r < runs; r++)
    {
        FXVoice va, vb;
        int n;

        memset(&va, 0, sizeof(va));
        seed = seed * 1103515245 + 12345;
        n = 1 + (int)((seed >> 8) % FX_LEAD);
        seed = seed * 1103515245 + 12345;
        va.step = 0x2000 + (seed >> 8) % 0x3e000;   /* 1/8 to 4 */
        seed = seed * 1103515245 + 12345;
        va.frac = (seed >> 8) & 0xffff;
        seed = seed * 1103515245 + 12345;
        va.pos = (seed >> 8) % 64;
        va.data = src;
        va.bits = 8;
        for (i = 0; i < n; i++)
            a[i] = b[i] = (int16_t)(i * 37 - 999);
        vb = va;
        seed = seed * 1103515245 + 12345;
        store = (int)(seed >> 30) & 1;
        fx_mix8(&va, tabs + (((seed >> 8) % FX_LEVELS) << 8), a, n, store);
        fx_mix_c(&vb, tabs + (((seed >> 8) % FX_LEVELS) << 8), b, n, store);
        if (memcmp(a, b, (size_t)n * sizeof(a[0])) != 0 ||
            va.pos != vb.pos || va.frac != vb.frac)
            bad++;
        /* and the clip, for sums of up to 8 voices at full volume */
        n &= ~1;
        for (i = 0; i < n; i++)
        {
            seed = seed * 1103515245 + 12345;
            a[i] = (int16_t)((int)((seed >> 8) % (2 * FX_CLIP + 1)) - FX_CLIP);
        }
        if (n > 0)
        {
            fx_clip_out(a, out, n);
            for (i = 0; i < n && out[i] == fx_clip[a[i]]; i++)
                ;
            if (i < n)
                bad++;
        }
    }
    /* and their time: 400 runs of FX_LEAD samples of a voice at 8000Hz */
    {
        FXVoice v;
        uint32_t t, ms[2];
        int k;

        memset(&v, 0, sizeof(v));
        v.data = src;
        v.bits = 8;
        v.step = 8000UL * 65536 / FX_RATE;
        for (k = 0; k < 2; k++)
        {
            t = STDL_GetTicks();
            for (r = 0; r < 400; r++)
            {
                v.pos = v.frac = 0;
                if (k == 0)
                    fx_mix8(&v, tabs + (40 << 8), a, FX_LEAD, 0);
                else
                    fx_mix_c(&v, tabs + (40 << 8), a, FX_LEAD, 0);
            }
            ms[k] = STDL_GetTicks() - t;
        }
        /* ns a sample, ms * 1000000 / (400 * FX_LEAD), in a form that
           does not overflow 32 bits past 4.3s (an ST's) */
        printf("fxcheck: %d runs, %d differ; a voice's sample mixed in "
               "%lu ns%s, %lu in C\n", runs, bad,
               (unsigned long)(ms[0] * (1000000UL / 1600) / (FX_LEAD / 4)),
               FX_ASM ? "" : " (C too, a 68000's)",
               (unsigned long)(ms[1] * (1000000UL / 1600) / (FX_LEAD / 4)));
    }
    return bad;
}
