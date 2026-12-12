/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Timing for the Atari port, and the timedemo that compares builds.
 *
 * In play, every BENCH_FRAMES presents, or every 10 s if that is sooner,
 * one line goes to BENCH.LOG: the
 * frames' mean time from present to present, split into the game's
 * logic, the 3D view, the rest of the drawing, and STDL's conversion to
 * planes and flip (the flip includes any wait for the display).
 *
 * The timedemo (+bench=N) plays a demo N tics a frame with no timer, so
 * every build runs the same tics and draws the same frames, and writes
 * one line of totals at its end. With +check it hashes the game state
 * after each tic and the picture of each frame: two builds whose
 * BENCHTIC.TXT and BENCHFRM.TXT are the same played the same game and
 * drew the same pictures.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_stdl.h>
#include "stdl/stdl_video.h"
#include <SDL2/SDL_stdl_bench.h>
#include "stdl_bench.h"

#define BENCH_FRAMES 64
#define MAX_HASHES 16384

uint32_t stdl_bench_acc[4];
int32_t stdl_bench_tics;
int32_t stdl_bench_check;
int32_t stdl_bench_nodraw;
int32_t stdl_bench_maxframes;
int32_t stdl_bench_hold;
int32_t stdl_bench_screencheck;

/* The timedemo's totals, from its first frame. */
static int td_running;
static uint32_t td_t0, td_frames, td_tics;
static uint32_t td_acc[3], td_convert, td_flip;
static uint32_t *td_tichash, *td_frmhash;
static uint32_t td_ntic, td_nfrm;
static struct SDL_Renderer *td_renderer;
static const uint8_t *td_pixels;
static int td_w, td_h, td_pitch;
int32_t stdl_bench_dump;
int32_t stdl_bench_fullcopy;

/* +dump: the last frame's pixels (FRAME.RAW, w x h) and colours
   (FRAME.PAL, 256 x RGB) */
static void dump_frame(void)
{
	FILE *f;
	int y, i;
	const SDL_Color *c;

	if (td_pixels == NULL || td_renderer == NULL)
		return;
	f = fopen("FRAME.RAW", "wb");
	if (f != NULL)
	{
		/* the page shown, its planes back to pixels, where there is one of
		   8 planes, or an ST's 4 (pixels its 16 registers): the cartridge's
		   planes are on it and not in td_pixels */
		const STDL_Surface *scr = STDL_GetVideoSurface();
		const Uint8 *page = NULL;
		uint8_t *row = malloc(td_w);

		STDL_SDL2_GetShownPage(td_renderer, &page, NULL);
		if (page != NULL && scr != NULL &&
		    (scr->planes == 8 || scr->planes == 4) && row != NULL)
		{
			const int np = scr->planes;
			page += (long)((scr->h - td_h) / 2) * scr->stride +
			        ((((scr->w - td_w) / 2) & ~15) * np >> 3);
			for (y = 0; y < td_h; y++)
			{
				const Uint8 *l = page + (long)y * scr->stride;
				int x, p;
				for (x = 0; x < td_w; x++)
				{
					const Uint8 *g = l + (x >> 4) * 2 * np;
					const int bit = 15 - (x & 15);
					uint8_t v = 0;
					for (p = 0; p < np; p++)
						v |= ((((g[2 * p] << 8) | g[2 * p + 1]) >> bit) & 1) << p;
					row[x] = v;
				}
				fwrite(row, 1, td_w, f);
			}
		}
		else
			for (y = 0; y < td_h; y++)
				fwrite(td_pixels + y * td_pitch, 1, td_w, f);
		free(row);
		fclose(f);
	}
	c = STDL_SDL2_GetRegisterColours(td_renderer);
	f = fopen("FRAME.PAL", "wb");
	if (f != NULL && c != NULL)
	{
		for (i = 0; i < 256; i++)
		{
			fputc(c[i].r, f); fputc(c[i].g, f); fputc(c[i].b, f);
		}
	}
	if (f != NULL)
		fclose(f);
}

uint32_t stdl_bench_now(void)
{
	return (uint32_t)SDL_GetPerformanceCounter();
}

/* hundredths of a millisecond: ticks * 100000 / 38400 / n */
static void bench_ms(char *out, uint32_t ticks, uint32_t n)
{
	uint32_t c = (uint32_t)(((uint64_t)ticks * 100000u) / (38400u * (uint64_t)(n ? n : 1)));
	sprintf(out, "%lu.%02lu", (unsigned long)(c / 100), (unsigned long)(c % 100));
}

static uint32_t hash_pixels(const uint8_t *pixels, int w, int h, int pitch)
{
	uint32_t hash = 5381;
	int x, y;

	for (y = 0; y < h; y++)
	{
		const uint32_t *row = (const uint32_t *)(pixels + y * pitch);
		for (x = 0; x < (w >> 2); x++)
			hash = (hash << 5) + hash + row[x];
	}
	return hash;
}

void stdl_bench_alloc(void)
{
	if (!stdl_bench_check)
		return;
	if (td_tichash == NULL)
		td_tichash = malloc(MAX_HASHES * sizeof(uint32_t));
	/* +nodraw shows no frames */
	if (td_frmhash == NULL && !stdl_bench_nodraw)
		td_frmhash = malloc(MAX_HASHES * sizeof(uint32_t));
}

void stdl_bench_start(void)
{
	Uint32 convert, flip;

	if (td_running)
		return;
	td_running = 1;
	stdl_bench_alloc();
	if (td_renderer != NULL)
		STDL_SDL2_GetPresentTimes(td_renderer, &convert, &flip, 1);
	memset(stdl_bench_acc, 0, sizeof(stdl_bench_acc));
	td_frames = td_tics = 0;
	td_convert = td_flip = 0;
	td_acc[0] = td_acc[1] = td_acc[2] = 0;
	td_t0 = stdl_bench_now();
	/* the console writes on the screen, which the screen check would
	   count against the model */
	if (!stdl_bench_screencheck)
	{
		printf("timedemo start\n");
		fflush(stdout);
	}
}

int32_t stdl_bench_tic(uint32_t hash)
{
	if (td_tichash == NULL || td_ntic >= MAX_HASHES)
		return -1;
	td_tichash[td_ntic] = hash;
	return (int32_t)td_ntic++;
}

int stdl_bench_running(void)
{
	return td_running;
}

int stdl_bench_done(void)
{
	return td_running && stdl_bench_maxframes > 0 &&
	       td_frames >= (uint32_t)stdl_bench_maxframes;
}

static void write_hashes(const char *name, const uint32_t *h, uint32_t n)
{
	FILE *f = fopen(name, "w");
	uint32_t i;

	if (f == NULL)
		return;
	for (i = 0; i < n; i++)
		fprintf(f, "%lu %08lx\n", (unsigned long)i, (unsigned long)h[i]);
	fclose(f);
}

void (*stdl_bench_extra)(char *buf, int size);

static void (*bench_on_finish[4])(void);

void stdl_bench_on_finish(void (*fn)(void))
{
	int i;
	for (i = 0; i < 4; i++)
		if (bench_on_finish[i] == NULL)
		{
			bench_on_finish[i] = fn;
			return;
		}
}

void stdl_bench_finish(const char *why)
{
	uint32_t total = stdl_bench_now() - td_t0;
	uint32_t other = total - td_convert - td_flip - td_acc[0] - td_acc[1] - td_acc[2];
	uint32_t fps100 = (uint32_t)(((uint64_t)td_frames * 38400u * 100u) / (total ? total : 1));
	char st[16], sl[16], sr[16], sx[16], sc[16], sf[16], so[16], ss[16];
	FILE *log;

	bench_ms(st, total, td_frames);
	bench_ms(sl, td_acc[0], td_tics);
	bench_ms(sr, td_acc[1], td_frames);
	bench_ms(sx, td_acc[2], td_frames);
	bench_ms(sc, td_convert, td_frames);
	bench_ms(sf, td_flip, td_frames);
	bench_ms(so, other, td_frames);
	bench_ms(ss, total, 1000);

	{
		int i;
		for (i = 0; i < 4 && bench_on_finish[i] != NULL; i++)
			bench_on_finish[i]();
	}
	if (stdl_bench_dump == 1)
		dump_frame();
	/* the hashes first: a script waiting for BENCH.LOG's line may end
	   the machine as soon as it is there */
	if (td_tichash != NULL)
		write_hashes("BENCHTIC.TXT", td_tichash, td_ntic);
	if (td_frmhash != NULL)
		write_hashes("BENCHFRM.TXT", td_frmhash, td_nfrm);

	if (stdl_bench_screencheck && td_renderer != NULL)
	{
		STDL_SDL2_Check c;
		log = fopen("BENCH.LOG", "a");
		if (log != NULL && STDL_SDL2_GetCheck(td_renderer, &c) == 0)
			fprintf(log, "screen check: %lu flips, %lu unlike the model, first %ld row %d\n",
				(unsigned long)c.flips, (unsigned long)c.bad,
				c.bad ? (long)c.first_flip : -1L, c.first_row);
		if (log != NULL)
			fclose(log);
	}

	log = fopen("BENCH.LOG", "a");
	if (log != NULL)
	{
		fprintf(log, "timedemo %s: %lu frames, %lu tics, %s s | a frame %s ms (%lu.%02lu fps) | logic %s ms a tic | view %s | rest %s | convert %s | flip %s | other %s\n",
			why, (unsigned long)td_frames, (unsigned long)td_tics, ss, st,
			(unsigned long)(fps100 / 100), (unsigned long)(fps100 % 100),
			sl, sr, sx, sc, sf, so);
		if (stdl_bench_extra != NULL)
		{
			char extra[512];
			stdl_bench_extra(extra, sizeof(extra));
			fprintf(log, "%s\n", extra);
		}
		fclose(log);
	}
	printf("timedemo end\n");
	fflush(stdout);
	if (stdl_bench_hold)
		for (;;)
			SDL_Delay(1000);
	SDL_Quit();
	exit(0);
}

void stdl_bench_frame(struct SDL_Renderer *renderer, const uint8_t *pixels,
                      int w, int h, int pitch)
{
	static uint32_t t0;
	static int frames;
	uint32_t now = stdl_bench_now();
	Uint32 convert, flip, total, fps100, tics;
	char st[16], sc[16], sf[16], sl[16], sr[16], sx[16], so[16], spt[16];
	FILE *log;

	td_renderer = renderer;
	td_pixels = pixels;
	td_w = w; td_h = h; td_pitch = pitch;

	if (td_running)
	{
		STDL_SDL2_GetPresentTimes(renderer, &convert, &flip, 1);
		td_convert += convert;
		td_flip += flip;
		td_acc[0] += stdl_bench_acc[BENCH_LOGIC];
		td_acc[1] += stdl_bench_acc[BENCH_ROOMS];
		td_acc[2] += stdl_bench_acc[BENCH_REST];
		td_tics += stdl_bench_acc[BENCH_TICS];
		memset(stdl_bench_acc, 0, sizeof(stdl_bench_acc));
		td_frames++;
		if (stdl_bench_dump > 1 && td_frames == (uint32_t)stdl_bench_dump)
			dump_frame();
		if (td_frmhash != NULL && td_nfrm < MAX_HASHES)
			td_frmhash[td_nfrm++] = hash_pixels(pixels, w, h, pitch);
		return;
	}
	if (stdl_bench_tics)
		return;

	if (t0 == 0)
	{
		STDL_SDL2_GetPresentTimes(renderer, &convert, &flip, 1);
		memset(stdl_bench_acc, 0, sizeof(stdl_bench_acc));
		t0 = now;
		frames = 0;
		return;
	}
	/* every BENCH_FRAMES frames, or every 10 s where they are slower */
	if (++frames < BENCH_FRAMES && now - t0 < 38400u * 10u)
		return;

	STDL_SDL2_GetPresentTimes(renderer, &convert, &flip, 1);
	total = now - t0;
	tics = stdl_bench_acc[BENCH_TICS];
	bench_ms(st, total, frames);
	bench_ms(sc, convert, frames);
	bench_ms(sf, flip, frames);
	bench_ms(sl, stdl_bench_acc[BENCH_LOGIC], frames);
	bench_ms(sr, stdl_bench_acc[BENCH_ROOMS], frames);
	bench_ms(sx, stdl_bench_acc[BENCH_REST], frames);
	bench_ms(so, total - convert - flip - stdl_bench_acc[BENCH_LOGIC] - stdl_bench_acc[BENCH_ROOMS] - stdl_bench_acc[BENCH_REST], frames);
	bench_ms(spt, stdl_bench_acc[BENCH_LOGIC], tics);
	fps100 = (Uint32)(((uint64_t)frames * 38400u * 100u) / (total ? total : 1));

	log = fopen("BENCH.LOG", "a");
	if (log != NULL)
	{
		fprintf(log, "frames %d ms %s fps %lu.%02lu | logic %s (%lu.%02lu tics, %s/tic) view %s rest %s convert %s flip %s other %s\n",
			frames, st,
			(unsigned long)(fps100 / 100), (unsigned long)(fps100 % 100),
			sl, (unsigned long)(tics * 100 / frames / 100), (unsigned long)(tics * 100 / frames % 100), spt,
			sr, sx, sc, sf, so);
		fclose(log);
	}

	memset(stdl_bench_acc, 0, sizeof(stdl_bench_acc));
	t0 = stdl_bench_now();
	frames = 0;
}
