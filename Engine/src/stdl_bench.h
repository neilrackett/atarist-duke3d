/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Timing for the Atari port, and the timedemo that compares builds.
 */

#ifndef STDL_BENCH_H
#define STDL_BENCH_H

#include <stdint.h>

#define BENCH_LOGIC 0
#define BENCH_ROOMS 1
#define BENCH_REST  2
#define BENCH_TICS  3

/* Filled by the game's main loop: logic, the 3D view, the rest of the
   frame's drawing (STDL's 38,400Hz counter ticks), and the tics run. */
extern uint32_t stdl_bench_acc[4];

/* The timedemo (+bench=N on the command line): a demo played N tics a
   frame, as fast as it goes, with no timer; 0 when off. */
extern int32_t stdl_bench_tics;
/* +check: each tic's game state and each frame's picture hashed, and
   the hashes written to BENCHTIC.TXT and BENCHFRM.TXT at the end. */
extern int32_t stdl_bench_check;
/* +nodraw: the timedemo draws nothing, for the game logic's time alone. */
extern int32_t stdl_bench_nodraw;
/* +frames=N: stop the timedemo after N frames (0: the whole demo). */
extern int32_t stdl_bench_maxframes;
/* +skip=N: play the demo's first N tics with nothing drawn or timed. */
extern int32_t stdl_bench_skip;
/* +hold: stay at the end rather than quit (for the profiler). */
extern int32_t stdl_bench_hold;
extern int32_t stdl_bench_screencheck;
extern int32_t stdl_bench_dump;
extern int32_t stdl_bench_fullcopy;

uint32_t stdl_bench_now(void);

/* A line more for BENCH.LOG at the timedemo's end (the SidecarT's), if set. */
extern void (*stdl_bench_extra)(char *buf, int size);

struct SDL_Renderer;
/* After each present: the frame's timing, and its picture's hash. */
void stdl_bench_frame(struct SDL_Renderer *renderer, const uint8_t *pixels,
                      int w, int h, int pitch);

/* The timedemo's tic, with the game state's hash (game.c's): its line
   in BENCHTIC.TXT, from 0, or -1 where it has none. */
int32_t stdl_bench_tic(uint32_t hash);
/* +check's tables of hashes, once the options are read: before the art
   cache, which on a 4MB ST leaves no 64KB for them by the demo's start. */
void stdl_bench_alloc(void);
/* The timedemo's first frame: the clocks start here, after the load. */
void stdl_bench_start(void);
/* The first +skip=N tics are done: the clocks start here instead. */
void stdl_bench_skipped(void);
/* 1 from the timedemo's first frame: the timer is then the demo's. */
int stdl_bench_running(void);
/* 1 once the timedemo has drawn its frames (+frames=N). */
int stdl_bench_done(void);
/* fn to run at the timedemo's end, before its results are written (a
   script may stop the machine as soon as they are there): for a
   profiling build's own files. */
void stdl_bench_on_finish(void (*fn)(void));
/* The results to BENCH.LOG (and the hashes), then the program ends. */
void stdl_bench_finish(const char *why);

#endif
