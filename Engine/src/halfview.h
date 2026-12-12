/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Low detail for the Atari port: the 3D view drawn half as wide and
 * doubled out (halfview.c).
 */

#ifndef HALFVIEW_H
#define HALFVIEW_H

#include <stdint.h>

/* 0 if it cannot (the view stack full, no memory): draw at full width */
int setviewtohalf(void);
void setviewhalfback(void);
int halfview_dest(uint8_t **dst, int32_t *pitch, int32_t *w, int32_t *h);
void halfview_filled(void);
int halfview_box(int32_t *x, int32_t *y, int32_t *w, int32_t *h);

#endif
