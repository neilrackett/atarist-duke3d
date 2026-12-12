/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Duke Nukem 3D with a SidecarT running the Duke3D Accelerator
 * (sidecart/): the cartridge's RP2040 draws the 3D view, the Atari the
 * rest. sc_duke.c says how.
 */

#ifndef SC_DUKE_H
#define SC_DUKE_H

#include <stdint.h>

/* +nosidecart: don't look for it */
extern int sc_disabled;
/* +scsync: wait for each frame rather than draw it while the TT runs the
   next (the view then a frame behind) */
extern int sc_sync;

/* From main, in user mode, before the game takes the screen: is the
   Accelerator there, and has its card the GRP? The GRP is copied to it if
   not. Says what it found on the console. */
void sc_start(const char *grppath);

/* After a level is loaded and cached (enterlevel, a saved game's load):
   its map and its tiles to the cartridge, which makes the level's pack. */
void sc_level(void);

/* premap.c: the tiles the level can show into gotpic, cached or not. */
void sc_mark_tiles(void);

/* The cartridge draws this level's view. */
int sc_active(void);

/* In place of drawrooms, animatesprites and drawmasks, inside the half
   view (halfview.c) or the tile of a tilted view (setviewtotile, at most
   MD_VIEW_MAX_W by MD_VIEW_MAX_H): 1 if the cartridge drew the view, 0
   if the TT must. */
int sc_frame(int32_t x, int32_t y, int32_t z, short ang, int32_t horiz,
             short sect, int32_t smoothratio);

/* A frame the TT drew while the cartridge was up, and why. */
#define SC_MISS_CAMERA 0 /* a security camera's view */
#define SC_MISS_TILT 1   /* the view tilted (hit, or dead) */
#define SC_MISS_VIEW 2   /* a view it can't draw (too tall, a capture) */
void sc_missed(int why);

/* A line about the last frames, for BENCH.LOG; empty without one. */
void sc_stats(char *buf, int size);

#endif
