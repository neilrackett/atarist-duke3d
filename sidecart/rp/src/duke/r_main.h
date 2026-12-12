/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * r_main.h: the Duke3D Accelerator's renderer, for md_main.c: the level
 * from the pack in flash, and a frame from its records (MD_REC_*,
 * duke_md_protocol.h) into the window.
 */

#ifndef R_MAIN_H
#define R_MAIN_H

#include <stdbool.h>
#include <stdint.h>

#include "duke_md_protocol.h"

typedef struct {
  uint32_t rooms_us;   /* drawrooms                              */
  uint16_t sectors;    /* sectors drawn                          */
  uint16_t sprites;    /* sprites drawn, of those sent           */
  uint16_t sent;       /* sprites sent                           */
  uint16_t overlay;    /* walls changed since the level started  */
  uint16_t missing;    /* tiles drawn that the pack hasn't       */
  uint16_t overflows;  /* MD_OVF_*                               */
  uint16_t rotates;    /* rotatesprites drawn over a planes view */
  uint16_t colours[MD_ST_COLOUR_WORDS]; /* an ST's planes' colours */
} r_stats_t;

/* Once, at boot. */
void R_Init(void);

/* The pack for the renderer, or NULL for none (md_build.c has the arena
 * meanwhile). False if the pack makes no sense. */
bool R_SetPack(const uint8_t *pack);

/* A frame: its records, words of them; the view into view (MD_VIEW_PITCH
 * bytes a row, in the MD's byte order: the TT swaps each word's two, or
 * with MD_VWF_PLANES the screen's planes, *planes then 8, or 4 with
 * MD_VWF_PLANES4; 0 for the bytes), its size
 * into *w and *h; the sectors drawn into seen and the tiles into gotpic,
 * a bit each, as the TT reads them (MD_SWAP_BYTE). False if the records
 * make no sense. */
bool R_RenderFrame(const uint16_t *rec, uint32_t words, uint8_t *view,
                   unsigned *w, unsigned *h, unsigned *planes, uint8_t *seen,
                   uint8_t *gotpic, r_stats_t *st);

/* md_main.c's clock, in us. */
uint32_t r_time_us(void);

#endif /* R_MAIN_H */
