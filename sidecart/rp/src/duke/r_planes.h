/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * r_planes.h: a planes frame's rotatesprites and its planes (r_planes.c).
 */

#ifndef R_PLANES_H
#define R_PLANES_H

#include <stdbool.h>
#include <stdint.h>

/* The view at half the screen's size each way: its pixel (i, j) the
   screen's (sx1 + 2 i, sy1 + 2 j) and the three right of and below it. */
typedef struct {
  uint8_t *buf;
  int32_t pitch, w, h;
  int32_t sx1, sy1, sx2, sy2; /* the view's window on the screen */
} r_canvas_t;

/* The tilted view as drawn: a tile w by h, column-major, for the TT's tile
   of ttw by tth. */
typedef struct {
  const uint8_t *data;
  int32_t w, h, ttw, tth;
} r_viewtile_t;

/* Once, at boot. */
void r_planes_init(void);

/* An MD_REC_ROTATE's words into the canvas; vt for MD_RTF_VIEWTILE. False
   if it has no tile to draw (one the pack hasn't counts in r_missing). */
bool r_rotate(const r_canvas_t *cv, const uint16_t *rt,
              const r_viewtile_t *vt);

/* h rows of w pixels (w a multiple of 8, at most MD_VIEW_MAX_W), pitch
   bytes apart, to w / 8 groups a row of the screen's planes at dst, each
   pixel two across (duke_md_protocol.h's MD_VWF_PLANES): words in the
   MD's order, which the TT reads as they are. dst may lie over src, if
   no row of planes ends past the start of the next row of pixels. */
void r_planes(const uint8_t *src, int32_t pitch, int32_t w, int32_t h,
              uint8_t *dst);

/* PALETTE's 256 words (duke_md_protocol.h): how an ST shows each colour
   in its 16, for r_planes4. */
void r_palette(const uint16_t *words);

/* As r_planes, to an ST's four planes: w / 8 groups a row of four words,
   each pixel two of the screen's across, its pens from r_palette's
   dither by its place, the row's y & 3 and the screen's x & 3. dst may lie
   over src as for r_planes. The colours the pixels have into colours,
   a bit each (MD_ST_COLOURS). */
void r_planes4(const uint8_t *src, int32_t pitch, int32_t w, int32_t h,
               uint8_t *dst, uint16_t *colours);

#endif /* R_PLANES_H */
