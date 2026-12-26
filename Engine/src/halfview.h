/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The 3D view drawn smaller than the screen shows it, for the Atari port:
 * half its columns (low detail), half its rows (while it moves), or both
 * (halfview.c).
 */

#ifndef HALFVIEW_H
#define HALFVIEW_H

#include <stdint.h>

/* The view's drawrooms and drawmasks go between these two. xs, ys: half
   the columns, half the rows, 0 or 1. 0 if it cannot (the view stack full,
   no memory): draw at full size. */
int setviewtohalf(int xs, int ys);
void setviewhalfback(void);

/* +halfrows=N: half the rows while the view moves (1, the default), never
   (0) or always (2) */
extern int32_t halfview_rows;
/* once a frame, where the view is from and faces: 1 if it is to be drawn
   in half its rows */
int halfview_moving(int32_t x, int32_t y, int32_t z, int32_t ang,
                    int32_t horiz);

int halfview_dest(uint8_t **dst, int32_t *pitch, int32_t *w, int32_t *h);
void halfview_filled(void);

/* From setviewhalfback to the present the view may be in the half buffer
   alone, not in the game's pixels: before anything draws there, the box it
   draws in is filled in from the half view. */
extern int halfview_on;
void halfview_fill(int32_t x1, int32_t y1, int32_t x2, int32_t y2);
#define HALFVIEW_UNDER(x1, y1, x2, y2) \
	do { if (halfview_on) halfview_fill(x1, y1, x2, y2); } while (0)
/* counts what was drawn outside the view while it was on */
extern uint32_t halfview_rest;

/* display.c, at the present: 1 if the view went onto the page about to be
   shown as planes. *fresh as sc_present_planes has it (sc_duke.h). */
int halfview_present(int *fresh);

#endif
