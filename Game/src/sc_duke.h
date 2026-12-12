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
#include "platform.h"	/* M68K_020 */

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

/* +scchunky: the view a byte a pixel, which the TT converts to its
   screen's planes, as before the cartridge sent them */
extern int sc_chunky;
/* +scsmall=N: what the TT draws over the cartridge's planes itself, at
   the screen's size, where the cartridge's half size would leave text
   unreadable: a solid rotatesprite of at most N of the screen's pixels
   (2400; 0 for none) */
extern int32_t sc_small;

/* The cartridge draws this level's view. */
int sc_active(void);
/* The cartridge is there and answering: it will draw the next level's
   view, which the Atari then need not cache the tiles of (premap.c). */
int sc_draws_views(void);

/* displayrooms, before it sets the view up: 1 if this frame's view goes
   onto the screen as the cartridge's planes, with what the TT draws over
   it (sc_rotate). The TT then draws nothing of the view, nor sets up the
   half view; a tilted view's tile is set up, and sc_frame sends its size.
   The frame goes to the cartridge at the present (sc_present_planes). */
int sc_planes_frame(void);

/* engine.c's rotatesprite, its tile animated already: in a planes frame,
   what it draws over the view goes to the cartridge, which draws it; 1 if
   that is all of it, and the TT is to draw none. */
int sc_rotate(int32_t sx, int32_t sy, int32_t z, short a, short picnum,
              int8_t dashade, uint8_t dapalnum, uint8_t dastat, int32_t cx1,
              int32_t cy1, int32_t cx2, int32_t cy2);

/* display.c, before the present: for a planes frame, the last frame's
   planes onto the screen's page about to be shown, with what the TT drew
   small over the view, then this frame sent to the cartridge. 1 if the
   view's box is the cartridge's, which is then not to be copied; *fresh
   1 if the rest is to be converted whole, not compared (the planes were
   there before). */
int sc_present_planes(int *fresh);

/* In place of drawrooms, animatesprites and drawmasks, inside the half
   view (halfview.c) or the tile of a tilted view (setviewtotile, at most
   MD_VIEW_MAX_W by MD_VIEW_MAX_H): 1 if the cartridge drew the view, 0
   if the TT must. */
int sc_frame(int32_t x, int32_t y, int32_t z, short ang, int32_t horiz,
             short sect, int32_t smoothratio);

/* display.c's VBE_setPalette, in the 68000's build: the 256 colours as
   setbrightness gives them (blue, green, red, 0-63, and a byte spare), for
   an ST's 16 while the cartridge's planes are on its screen. */
void sc_palette(const uint8_t *bgrx);

/* A frame the TT drew while the cartridge was up, and why. */
#define SC_MISS_CAMERA 0 /* a security camera's view */
#define SC_MISS_TILT 1   /* the view tilted (hit, or dead) */
#define SC_MISS_VIEW 2   /* a view it can't draw (too tall, a capture) */
void sc_missed(int why);

/* A line about the last frames, for BENCH.LOG; empty without one. */
void sc_stats(char *buf, int size);

#ifndef M68K_020
/* An ST's frame holds back the small draws over the view that are the
   last frame's, in order, the groups they made kept (sc_duke.c's rp_
   functions): the last frame's draws, as sc_rotate had them. */
typedef struct
{
	int32_t sx, sy, z;
	int16_t a, picnum;
	int16_t cx1, cy1, cx2, cy2;
	int8_t shade;
	uint8_t pal, stat;
	/* what sc_rotate made of them: the tile's top left, the box marked */
	int32_t x0, y0;
	int16_t mx1, my1, mx2, my2;
} sc_rp_draw;
extern sc_rp_draw sc_rp_draws[];
extern int sc_rp_n;		/* this frame's so far */
extern int sc_rp_last;		/* the last frame's, its groups kept; -1 none */
extern int sc_rp_held;		/* this frame's so far are those, held back */
extern int sc_pl_open;		/* a planes frame is being drawn */
extern unsigned long sc_st_small;	/* small draws over the view */

/* rotatesprite's arguments, its tile animated already, the last frame's
   next small draw while this frame's are held back: 1, the draw counted,
   and nothing to draw. sc_rotate asks it; game.c's text asks it inline,
   before a call of rotatesprite and sc_rotate, each of which saves
   eleven registers and passes on twelve arguments. */
static inline int sc_held(int32_t sx, int32_t sy, int32_t z, short a,
                          short picnum, int8_t shade, uint8_t pal,
                          uint8_t stat, int32_t cx1, int32_t cy1,
                          int32_t cx2, int32_t cy2)
{
	const sc_rp_draw *d;

	if (!sc_pl_open || !sc_rp_held || sc_rp_n >= sc_rp_last)
		return 0;
	d = &sc_rp_draws[sc_rp_n];
	if (d->sx != sx || d->sy != sy || d->z != z || d->a != a ||
	    d->picnum != picnum || d->shade != shade || d->pal != pal ||
	    d->stat != stat || d->cx1 != cx1 || d->cy1 != cy1 ||
	    d->cx2 != cx2 || d->cy2 != cy2)
		return 0;
	sc_rp_n++;
	sc_st_small++;
	return 1;
}
#endif

#endif
