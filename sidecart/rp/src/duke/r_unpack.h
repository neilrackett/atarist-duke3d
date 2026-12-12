/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * r_unpack.h: the TT's sectors, walls and sprites, as they come in MAP and
 * FRAME (duke_md_protocol.h): its structs as they are in its memory, a
 * 16-bit word at a time, big-endian. Two bytes share a word, the first the
 * high byte; a long is two words, the high first.
 */

#ifndef R_UNPACK_H
#define R_UNPACK_H

#include <stdint.h>

#include "r_build.h"

#define R_HI(w) ((uint8_t)((w) >> 8))
#define R_LO(w) ((uint8_t)(w))
#define R_L(p) ((int32_t)(((uint32_t)(p)[0] << 16) | (uint32_t)(p)[1]))

static inline void r_unpack_sector(const uint16_t *w, sectortype *s) {
  s->wallptr = (short)w[0];
  s->wallnum = (short)w[1];
  s->ceilingz = R_L(w + 2);
  s->floorz = R_L(w + 4);
  s->ceilingstat = (short)w[6];
  s->floorstat = (short)w[7];
  s->ceilingpicnum = (short)w[8];
  s->ceilingheinum = (short)w[9];
  s->ceilingshade = (int8_t)R_HI(w[10]);
  s->ceilingpal = R_LO(w[10]);
  s->ceilingxpanning = R_HI(w[11]);
  s->ceilingypanning = R_LO(w[11]);
  s->floorpicnum = (short)w[12];
  s->floorheinum = (short)w[13];
  s->floorshade = (int8_t)R_HI(w[14]);
  s->floorpal = R_LO(w[14]);
  s->floorxpanning = R_HI(w[15]);
  s->floorypanning = R_LO(w[15]);
  s->visibility = R_HI(w[16]);
  s->filler = R_LO(w[16]);
  s->lotag = (short)w[17];
  s->hitag = (short)w[18];
  s->extra = (short)w[19];
}

static inline void r_unpack_wall(const uint16_t *w, walltype *s) {
  s->x = R_L(w);
  s->y = R_L(w + 2);
  s->point2 = (short)w[4];
  s->nextwall = (short)w[5];
  s->nextsector = (short)w[6];
  s->cstat = (short)w[7];
  s->picnum = (short)w[8];
  s->overpicnum = (short)w[9];
  s->shade = (int8_t)R_HI(w[10]);
  s->pal = R_LO(w[10]);
  s->xrepeat = R_HI(w[11]);
  s->yrepeat = R_LO(w[11]);
  s->xpanning = R_HI(w[12]);
  s->ypanning = R_LO(w[12]);
  s->lotag = (short)w[13];
  s->hitag = (short)w[14];
  s->extra = (short)w[15];
}

static inline void r_unpack_sprite(const uint16_t *w, spritetype *s) {
  s->x = R_L(w);
  s->y = R_L(w + 2);
  s->z = R_L(w + 4);
  s->cstat = (short)w[6];
  s->picnum = (short)w[7];
  s->shade = (int8_t)R_HI(w[8]);
  s->pal = R_LO(w[8]);
  s->clipdist = R_HI(w[9]);
  s->filler = R_LO(w[9]);
  s->xrepeat = R_HI(w[10]);
  s->yrepeat = R_LO(w[10]);
  s->xoffset = (int8_t)R_HI(w[11]);
  s->yoffset = (int8_t)R_LO(w[11]);
  s->sectnum = (short)w[12];
  s->statnum = (short)w[13];
  s->ang = (short)w[14];
  s->owner = (short)w[15];
  s->xvel = (short)w[16];
  s->yvel = (short)w[17];
  s->zvel = (short)w[18];
  s->lotag = (short)w[19];
  s->hitag = (short)w[20];
  s->extra = (short)w[21];
}

#endif /* R_UNPACK_H */
