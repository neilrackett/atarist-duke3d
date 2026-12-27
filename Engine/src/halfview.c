/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The Atari port's 3D view drawn smaller than the screen shows it:
 * - half as wide, its pixels twice as wide as they are tall (low detail),
 *   so the engine draws half the columns and half of each floor's span;
 * - and half as tall, each row shown twice, while the view moves, when
 *   the eye sees less of it, so the walls' columns are half as long and
 *   the floors have half the spans.
 * Unlike the game's own low detail (setviewtotile at half the width and
 * half the height, then rotatesprite), making it the screen's size again
 * is a copy, and here seldom that.
 *
 * setviewtohalf() is the view's setviewtotile(): drawrooms and drawmasks
 * between it and setviewhalfback() draw into the half buffer, with the
 * aspect the engine would set for a mode of that size. setviewhalfback()
 * puts the view back, with the aspect it had.
 *
 * On a TT's or a Falcon's 256 colours the view then stays in the half
 * buffer, and halfview_present() turns that straight into the planes of
 * the page about to be shown (viewc2p_030.S), each pixel to the two
 * columns, and lines, it covers: to double it out and then convert the
 * screen's every pixel took 36 ms of a 120 ms frame on a TT, and this
 * takes 15, or 11 with half the rows. What the game draws over the view,
 * the weapon and the text, it draws at the screen's full size, into its
 * own pixels as ever: halfview_fill() first doubles out the 16-pixel
 * groups that will be under it, and marks them, and those are converted
 * from the game's pixels.
 *
 * Anywhere else (an ST's screen, a view not on whole groups)
 * setviewhalfback() doubles it all out for STDL to convert.
 */

#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "build.h"
#include "engine.h"
#include "draw.h"
#include "display.h"
#include "halfview.h"
#ifdef M68K_020
#include <SDL2/SDL_stdl_c2p.h>
#include "stdl/stdl_video.h"

/* viewc2p_030.S */
typedef void view_c2p(const uint8_t *src, long sp, uint8_t *dst, long dp,
                      long groups, long rows);
view_c2p d030_halfc2p1, d030_halfc2p2, d030_halfc2p4, d030_fullc2p4;
void d030_halffill(const uint8_t *src, uint8_t *dst, uint8_t *dst2,
                   long groups);
#endif

int32_t halfview_rows = 0;
int halfview_on;
uint32_t halfview_rest;

static uint8_t *halfbuf;
static int32_t halfbuf_bytes;
static int32_t half_vr, half_ya;
static int32_t half_x1, half_y1, half_ww, half_wh, half_w, half_h;
static int half_xs, half_ys;		/* halved across, and down */
/* 1: the first of its rows is on the screen's row half_y1 - 1, the view's
   middle being an odd row down it, so that the horizon stays where it is
   as the rows are halved and not */
static int half_up;
static uint8_t *half_dst;		/* the view's first pixel on the screen */
static int32_t half_pitch;		/* the screen's bytes a row */
static int half_filled;			/* the screen has the view already */

int setviewtohalf(int xs, int ys)
{
    const int32_t ww = windowx2 - windowx1 + 1;
    const int32_t wh = windowy2 - windowy1 + 1;
    const int32_t w = (ww + xs) >> xs;
    const int up = ys && ((wh >> 1) & 1);
    const int32_t h = (wh + up + ys) >> ys;
    int32_t i, j;

    if (setviewcnt >= 4 || ww < 2 || h < 1)
        return 0;
    if (halfbuf == NULL || halfbuf_bytes < w * h)
    {
        free(halfbuf);
        halfbuf_bytes = xdim * ydim;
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
    half_wh = wh;
    half_w = w;
    half_h = h;
    half_xs = xs;
    half_ys = ys;
    half_up = up;
    half_pitch = ylookup[1];
    half_dst = frameplace + ylookup[windowy1] + windowx1;
    half_filled = 0;

    /* setviewtotile's backup: bakxsiz is the rows of ylookup that
       setviewback puts back */
    bakxsiz[setviewcnt] = wh;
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
    setaspect(half_vr, (half_ya << xs) >> ys);
    for (i = 0, j = 0; i <= h; i++, j += w)
        ylookup[i] = j;
    setBytesPerLine(w);
    setviewcnt++;
    return 1;
}

#ifdef M68K_020
/* the groups of each of the screen's rows that are in the game's pixels */
static uint32_t half_mark[200];

/* the half view's groups in m (bit g, the screen's pixels g * 16 on),
   doubled out into the game's pixels' row y, and the next, n of them, of
   the same row of the half view's */
static void fill_rows(int32_t y, int n, uint32_t m)
{
    const uint8_t *half = halfbuf +
                          ((y - half_y1 + half_up) >> half_ys) * half_w;
    uint8_t *d = frameplace + ylookup[y];
    uint8_t *d2 = n > 1 ? d + ylookup[1] : d;
    int g = 0, e;

    for (; m; g = e)
    {
        for (; !(m & 1); m >>= 1)
            g++;
        for (e = g; m & 1; m >>= 1)
            e++;
        if (half_xs)
            d030_halffill(half + ((g * 16 - half_x1) >> 1), d + g * 16,
                          d2 + g * 16, e - g);
        else
        {
            memcpy(d + g * 16, half + g * 16 - half_x1, (e - g) * 16);
            if (n > 1)
                memcpy(d2 + g * 16, half + g * 16 - half_x1, (e - g) * 16);
        }
    }
}

/* a TT's or a Falcon's screen, and the view on it on whole groups */
static int planes_fit(void)
{
    const STDL_Surface *scr = STDL_GetVideoSurface();

    return scr != NULL && scr->planes == 8 && scr->w >= xdim &&
           scr->h >= ydim && xdim == 320 && ydim <= 200 && setviewcnt == 0 &&
           !((half_x1 | half_ww) & 15);
}
#endif

void setviewhalfback(void)
{
    int32_t y, x;

    setviewback();
    setaspect(half_vr, half_ya);
    if (half_filled)
    {
        half_filled = 0;
        return;
    }
#ifdef M68K_020
    if (planes_fit())
    {
        memset(half_mark + half_y1, 0, half_wh * sizeof(half_mark[0]));
        halfview_on = 1;
        return;
    }
#endif
    for (y = 0; y < half_wh; y++)
    {
        const uint8_t *s = halfbuf + ((y + half_up) >> half_ys) * half_w;
        uint8_t *d = frameplace + ylookup[half_y1 + y] + half_x1;

        if (!half_xs)
            memcpy(d, s, half_ww);
        else if (((uintptr_t)d & 1) == 0)
        {
            uint16_t *d16 = (uint16_t *)d;
            for (x = 0; x < half_ww >> 1; x++)
            {
                const uint16_t v = s[x];
                d16[x] = (uint16_t)(v | (v << 8));
            }
            if (half_ww & 1)
                d[half_ww - 1] = s[half_w - 1];
        }
        else
            for (x = 0; x < half_ww; x++)
                d[x] = s[x >> 1];
    }
}

/* the box about to be drawn in, in the game's pixels, filled in from the
   half view where it isn't yet */
void halfview_fill(int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
#ifdef M68K_020
    const int32_t vx2 = half_x1 + half_ww - 1, vy2 = half_y1 + half_wh - 1;
    uint32_t want;
    int32_t y, n;

    if (x1 < half_x1 || y1 < half_y1 || x2 > vx2 || y2 > vy2)
    {
        halfview_rest++;
        if (x1 < half_x1) x1 = half_x1;
        if (y1 < half_y1) y1 = half_y1;
        if (x2 > vx2) x2 = vx2;
        if (y2 > vy2) y2 = vy2;
    }
    if (x1 > x2 || y1 > y2)
        return;
    /* both the rows a half row covers, so that it is converted whole or
       not at all */
    if (half_ys)
    {
        y1 = ((y1 - half_y1 + half_up) & ~1) - half_up + half_y1;
        y2 = ((y2 - half_y1 + half_up) | 1) - half_up + half_y1;
        if (y1 < half_y1) y1 = half_y1;
        if (y2 > vy2) y2 = vy2;
    }
    want = (uint32_t)(((2UL << (x2 >> 4)) - 1) & ~((1UL << (x1 >> 4)) - 1));
    for (y = y1; y <= y2; y += n)
    {
        const uint32_t m = want & ~half_mark[y];

        n = half_ys && y < y2 && !((y - half_y1 + half_up) & 1) ? 2 : 1;
        if (m)
        {
            half_mark[y] |= m;
            half_mark[y + n - 1] |= m;
            fill_rows(y, n, m);
        }
    }
#endif
}

#ifdef M68K_020
/* rows y to y + n - 1 of the view, all marked alike, onto the page: line
   is y's on it. The half view's rows there are whole pairs, or one alone
   at the view's top or bottom */
static void present_rows(uint8_t *line, long stride, int32_t y, int32_t n)
{
    const int two = stride == 640;	/* a TT's row is two lines */
    const long dp = two ? 320 : stride;
    /* rows of the screen's to one of the half view's */
    const int each = half_ys && n > 1 ? 2 : 1;
    const uint8_t *half = halfbuf +
                          ((y - half_y1 + half_up) >> half_ys) * half_w;
    const uint32_t mark = half_mark[y];
    const int last = (half_x1 + half_ww) >> 4;
    int g = half_x1 >> 4, e;

    for (; g < last; g = e)
    {
        const uint32_t own = (mark >> g) & 1;

        for (e = g + 1; e < last && ((mark >> e) & 1) == own; e++)
            ;
        if (own)
            STDL_SDL2_ConvertBox(frameplace + ylookup[y] + g * 16, ylookup[1],
                                 line + g * 16, dp, e - g, n, two, 0);
        else if (half_xs)
            (each * (two + 1) == 4 ? d030_halfc2p4 :
             each * (two + 1) == 2 ? d030_halfc2p2 : d030_halfc2p1)
                (half + ((g * 16 - half_x1) >> 1), half_w, line + g * 16, dp,
                 e - g, n / each);
        else if (each * (two + 1) == 4)
            d030_fullc2p4(half + g * 16 - half_x1, half_w, line + g * 16, dp,
                          e - g, n / each);
        else
            STDL_SDL2_ConvertBox(half + g * 16 - half_x1, half_w,
                                 line + g * 16, dp, e - g, n / each,
                                 each * (two + 1) == 2, 0);
    }
}

static void present_page(uint8_t *page, const STDL_Surface *scr)
{
    /* the game's row 0 on the page: STDL centres it */
    uint8_t *origin = page + (long)((scr->h - ydim) / 2) * scr->stride +
                      (((scr->w - xdim) / 2) & ~15);
    const int32_t end = half_y1 + half_wh;
    int32_t y = half_y1, n;

    while (y < end)
    {
        const uint32_t m = half_mark[y];

        /* a half row's one row alone, then pairs */
        if (half_ys && ((y - half_y1 + half_up) & 1))
            n = 1;
        else
        {
            for (n = 1 + half_ys; y + n < end && half_mark[y + n] == m; )
                n += 1 + half_ys;
            if (y + n > end)
                n = end - y == 1 ? 1 : (end - y) & ~1;
        }
        present_rows(origin + y * (long)scr->stride, scr->stride, y, n);
        y += n;
    }
}
#endif

int halfview_present(int *fresh)
{
#ifdef M68K_020
    STDL_Surface *scr = STDL_GetVideoSurface();
    const uint8_t *shown;
    int also;

    if (!halfview_on)
        return 0;
    halfview_on = 0;
    if (!planes_fit())
        return 0;
    also = planes_onto_box(half_x1, half_y1, half_x1 + half_ww - 1,
                           half_y1 + half_wh - 1, fresh);
    present_page(scr->pixels, scr);
    /* and onto the page on show, while it may owe the view's groups from a
       frame STDL converted */
    shown = display_shown_page();
    if (also && shown != NULL && shown != scr->pixels)
    {
        present_page((uint8_t *)shown, scr);
        planes_box.owe--;
    }
    return 1;
#else
    return 0;
#endif
}

/* the camera, and when it last moved: a view that has stood still for
   HALFVIEW_STILL of the clock's ticks (120 a second) is drawn whole */
#define HALFVIEW_STILL 30

int halfview_moving(int32_t x, int32_t y, int32_t z, int32_t ang,
                    int32_t horiz)
{
    static int32_t was[5], since;
    const int32_t now[5] = {x, y, z, ang, horiz};

    if (memcmp(was, now, sizeof(was)) || totalclock < since)
    {
        memcpy(was, now, sizeof(was));
        since = totalclock;
    }
    return halfview_rows == 1 ? totalclock - since < HALFVIEW_STILL
                              : halfview_rows != 0;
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
