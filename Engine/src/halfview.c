/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Low detail for the Atari port: the 3D view drawn half as wide, its
 * pixels twice as wide as they are tall, then doubled out across the
 * view, so the engine draws half the columns and half of each floor's
 * span. Unlike the game's own low detail (setviewtotile at half the
 * width and half the height, then rotatesprite), the view keeps all
 * its rows, and the doubling is a copy.
 *
 * setviewtohalf() is the view's setviewtotile(): drawrooms and drawmasks
 * between it and setviewhalfback() draw into the half buffer, w = the
 * view's width / 2 bytes a row, with the aspect doubled (as the engine
 * would set for a mode half as wide). setviewhalfback() puts the view
 * back, with the aspect it had, and doubles the half buffer into it.
 */

#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "build.h"
#include "engine.h"
#include "draw.h"
#include "display.h"
#include "halfview.h"

static uint8_t *halfbuf;
static int32_t halfbuf_bytes;
static int32_t half_vr, half_ya;
static int32_t half_x1, half_y1, half_ww, half_w, half_h;
static uint8_t *half_dst;		/* the view's first pixel on the screen */
static int32_t half_pitch;		/* the screen's bytes a row */
static int half_filled;			/* the screen has the view already */

int setviewtohalf(void)
{
    int32_t ww = windowx2 - windowx1 + 1;
    int32_t h = windowy2 - windowy1 + 1;
    int32_t w = (ww + 1) >> 1;
    int32_t i, j;

    if (setviewcnt >= 4 || ww < 2 || h < 1)
        return 0;
    if (halfbuf == NULL || halfbuf_bytes < w * h)
    {
        free(halfbuf);
        halfbuf_bytes = ((xdim + 1) >> 1) * ydim;
        if (halfbuf_bytes < w * h)
            halfbuf_bytes = w * h;
        halfbuf = malloc(halfbuf_bytes);
        if (halfbuf == NULL)
        {
            halfbuf_bytes = 0;
            return 0;
        }
    }

    half_vr = viewingrange;
    half_ya = yxaspect;
    half_x1 = windowx1;
    half_y1 = windowy1;
    half_ww = ww;
    half_w = w;
    half_h = h;
    half_pitch = ylookup[1];
    half_dst = frameplace + ylookup[windowy1] + windowx1;
    half_filled = 0;

    /* setviewtotile's backup: bakxsiz is the rows of ylookup that
       setviewback puts back */
    bakxsiz[setviewcnt] = h;
    bakysiz[setviewcnt] = w;
    bakvidoption[setviewcnt] = vidoption;
    vidoption = 2;
    bakframeplace[setviewcnt] = frameplace;
    frameplace = halfbuf;
    bakwindowx1[setviewcnt] = windowx1;
    bakwindowy1[setviewcnt] = windowy1;
    bakwindowx2[setviewcnt] = windowx2;
    bakwindowy2[setviewcnt] = windowy2;
    memcpy(&bakumost[windowx1], &startumost[windowx1], ww * sizeof(bakumost[0]));
    memcpy(&bakdmost[windowx1], &startdmost[windowx1], ww * sizeof(bakdmost[0]));
    setview(0, 0, w - 1, h - 1);
    setaspect(half_vr, half_ya << 1);
    for (i = 0, j = 0; i <= h; i++, j += w)
        ylookup[i] = j;
    setBytesPerLine(w);
    setviewcnt++;
    return 1;
}

void setviewhalfback(void)
{
    int32_t y, x, n = half_ww >> 1;

    setviewback();
    setaspect(half_vr, half_ya);
    if (half_filled)
    {
        half_filled = 0;
        return;
    }

    for (y = 0; y < half_h; y++)
    {
        const uint8_t *s = halfbuf + y * half_w;
        uint8_t *d = frameplace + ylookup[half_y1 + y] + half_x1;

        if (((uintptr_t)d & 1) == 0)
        {
            uint16_t *d16 = (uint16_t *)d;
            for (x = 0; x < n; x++)
            {
                uint16_t v = s[x];
                d16[x] = (uint16_t)(v | (v << 8));
            }
        }
        else
        {
            for (x = 0; x < n; x++)
                d[2 * x] = d[2 * x + 1] = s[x];
        }
        if (half_ww & 1)
            d[half_ww - 1] = s[half_w - 1];
    }
}

/* where the view goes on the screen, for a copy that doubles it there
   itself (sc_duke.c): its first pixel, the screen's bytes a row, and the
   half view's pixels a row and rows; 0 while the half view is off */
int halfview_dest(uint8_t **dst, int32_t *pitch, int32_t *w, int32_t *h)
{
    if (setviewcnt == 0 || frameplace != halfbuf)
        return 0;
    *dst = half_dst;
    *pitch = half_pitch;
    *w = half_w;
    *h = half_h;
    return 1;
}

/* the screen has the view already: setviewhalfback() leaves it */
void halfview_filled(void)
{
    half_filled = 1;
}

/* the view's box, in pairs from an even x, while the half view is on */
int halfview_box(int32_t *x, int32_t *y, int32_t *w, int32_t *h)
{
    if (half_w == 0)
        return 0;
    *x = half_x1;
    *y = half_y1;
    *w = half_ww;
    *h = half_h;
    return 1;
}
