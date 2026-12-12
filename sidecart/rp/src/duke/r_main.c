/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * r_main.c: the Duke3D Accelerator's renderer (see r_main.h): the level
 * from the pack in flash, what the TT sends of it each frame, and the
 * view, drawn by the Build renderer (r_engine.c, r_draw.c) as the game
 * would draw it in low detail.
 *
 * The walls are the pack's, read in place in flash, but for those the TT
 * has sent since the level started that differ from them, which are in a
 * pool in RAM (WALL(), r_build.h). The sectors are in RAM, the pack's
 * when the level starts, then as the TT sends them. The sprites are the
 * TT's tsprites, after its animatesprites; of them, those in sectors
 * drawrooms drew are drawn.
 *
 * Pal 0's palookup is in RAM; another pal's is made from it and the pal's
 * remap (LOOKUP.DAT's, as makepalookup makes it) into one of a few slots
 * in RAM when it is wanted, the slot used longest ago given up for it.
 */

#include "r_main.h"

#include <string.h>

#include "duke_md_protocol.h"
#include "r_build.h"
#include "r_planes.h"
#include "r_unpack.h"

#include "md_arena.h"

#if MAXSECTORS != MD_MAX_SECTORS || MAXWALLS != MD_MAX_WALLS || \
    MAXSPRITESONSCREEN != MD_MAX_TSPRITES || MAXTILES != MD_MAX_TILES
#error "r_build.h's limits are not the protocol's"
#endif

/* shades a palookup may have */
#define R_MAXSHADES 32
#define R_PALBYTES (R_MAXSHADES * 256u)
/* the slots for the other pals' palookups: R_PALSLOTS if the pool keeps
   R_POOL_WANT walls beside them, else R_MINSLOTS */
#define R_MINSLOTS 3
#define R_POOL_WANT 512
/* the largest level Build allows, its sectors and its walls' overlay,
   with pal 0's palookup and R_MINSLOTS slots, leaves a pool of 240 */
#if MD_ARENA_BYTES < R_PALBYTES * (1 + R_MINSLOTS) + \
    MD_MAX_SECTORS * 40u + MD_MAX_WALLS * 2u + 64u * 34u
#error "MD_ARENA_BYTES is too small for the largest level"
#endif

/* ---- The level ---------------------------------------------------- */

/* All in the arena (md_arena.h), carved for each level by R_SetPack: the
   sectors, a slot a wall, and the pool of the walls that differ from the
   pack's, which gets what the palookups leave, MD_MAX_OVERLAY at most. */
static uint16_t *s_free;
static unsigned s_npool, s_nfree;
static unsigned s_novl; /* walls in the pool */

sectortype *sector;
const walltype *wall_flash;
uint16_t *wall_ovr;
walltype *wall_pool;

const tile_t *tiles;
int32_t r_numtiles;
const uint8_t *r_pack;
int32_t r_missing;
uint8_t gotpic[(MAXTILES + 7) >> 3];
uint8_t *frameplace;

static const md_pack_header_t *s_hdr;
static uint16_t s_ovf;

/* ---- The palookups ------------------------------------------------ */

static uint8_t *s_pal0; /* in the arena, as the slots are */
static uint8_t *s_slot[R_PALSLOTS];
static unsigned s_nslots;
static int16_t s_slotpal[R_PALSLOTS];
static uint32_t s_slotuse[R_PALSLOTS];
static uint32_t s_palclock;
static int8_t s_slotof[MD_MAX_PALS];
static const uint8_t *s_remapidx; /* the pack's: each pal's remap + 1 */
static const uint8_t *s_remaps;

uint8_t *r_palookup(int pal) {
  unsigned k, oldest;
  int8_t at;
  if (pal == 0) return s_pal0;
  if ((unsigned)pal >= MD_MAX_PALS || !s_remapidx || !s_remapidx[pal])
    return NULL;
  at = s_slotof[pal];
  if (at < 0) {
    const uint8_t *remap = s_remaps + (uint32_t)(s_remapidx[pal] - 1) * 256u;
    uint8_t *d;
    int s, c;
    oldest = 0;
    for (k = 1; k < s_nslots; k++)
      if (s_slotuse[k] < s_slotuse[oldest]) oldest = k;
    if (s_slotpal[oldest] >= 0) s_slotof[s_slotpal[oldest]] = -1;
    d = s_slot[oldest];
    for (s = 0; s < numpalookups; s++, d += 256) {
      const uint8_t *p0 = s_pal0 + s * 256;
      for (c = 0; c < 256; c++) d[c] = p0[remap[c]];
    }
    s_slotpal[oldest] = (int16_t)pal;
    s_slotof[pal] = (int8_t)oldest;
    at = (int8_t)oldest;
  }
  s_slotuse[(unsigned)at] = ++s_palclock;
  return s_slot[(unsigned)at];
}

static void pals_forget(void) {
  unsigned k;
  memset(s_slotof, -1, sizeof(s_slotof));
  for (k = 0; k < R_PALSLOTS; k++) {
    s_slotpal[k] = -1;
    s_slotuse[k] = 0;
  }
  s_palclock = 0;
}

/* ---- The tiles ---------------------------------------------------- */

void setgotpic(int32_t tilenume) {
  gotpic[tilenume >> 3] |= pow2char[tilenume & 7];
}

int animateoffs(int16_t tilenum) {
  int32_t i, k, offs = 0;
  const int32_t anm = tiles[tilenum].animFlags;

  i = (totalclocklock >> ((anm >> 24) & 15));
  if ((anm & 63) > 0) {
    switch (anm & 192) {
      case 64:
        k = (i % ((anm & 63) << 1));
        if (k < (anm & 63))
          offs = k;
        else
          offs = (((anm & 63) << 1) - k);
        break;
      case 128:
        offs = (i % ((anm & 63) + 1));
        break;
      case 192:
        offs = -(i % ((anm & 63) + 1));
        break;
    }
  }
  /* an animation past the art: its first frame */
  if (tilenum + offs < 0 || tilenum + offs >= r_numtiles) offs = 0;
  return offs;
}

/* ---- The pack ----------------------------------------------------- */

void R_Init(void) {
  r_planes_init();
  R_SetPack(NULL);
}

/* The arena for a level of numsectors and numwalls (see The level). */
static bool carve(void) {
  uint32_t size, used, rest;
  uint8_t *a = md_arena(&size);
  const uint32_t each = sizeof(walltype) + sizeof(uint16_t);
  unsigned k;

  s_pal0 = a;
  used = R_PALBYTES;
  sector = (sectortype *)(a + used);
  used += (uint32_t)numsectors * sizeof(sectortype);
  wall_ovr = (uint16_t *)(a + used);
  used += ((uint32_t)numwalls * sizeof(uint16_t) + 3u) & ~3u;
  if (used + R_MINSLOTS * R_PALBYTES + 64u * each > size) return false;
  rest = size - used;
  s_nslots = R_PALSLOTS;
  while (s_nslots > R_MINSLOTS &&
         rest < s_nslots * R_PALBYTES + R_POOL_WANT * each)
    s_nslots--;
  for (k = 0; k < s_nslots; k++, used += R_PALBYTES) s_slot[k] = a + used;
  s_npool = (size - used) / each;
  if (s_npool > MD_MAX_OVERLAY) s_npool = MD_MAX_OVERLAY;
  wall_pool = (walltype *)(a + used);
  s_free = (uint16_t *)(a + used + s_npool * sizeof(walltype));
  return true;
}

/* A sector's walls and a wall's neighbours, so that no index the engine
   follows leads out of the level's arrays. */
static bool sector_ok(const sectortype *s) {
  return s->wallptr >= 0 && s->wallnum >= 0 &&
         s->wallptr + s->wallnum <= numwalls;
}

static bool wall_ok(const walltype *w) {
  return w->point2 >= 0 && w->point2 < numwalls && w->nextwall >= -1 &&
         w->nextwall < numwalls && w->nextsector >= -1 &&
         w->nextsector < numsectors;
}

static bool inside(uint32_t ofs, uint32_t n) {
  return ofs >= MD_PACK_HEADER_BYTES && ofs <= s_hdr->size &&
         n <= s_hdr->size - ofs;
}

bool R_SetPack(const uint8_t *pack) {
  const md_pack_header_t *h = (const md_pack_header_t *)pack;
  unsigned i;
  bool ok;

  s_hdr = NULL;
  r_pack = NULL;
  tiles = NULL;
  s_remapidx = NULL;
  pals_forget();
  numsectors = 0;
  numwalls = 0;
  if (!h) return true;
  if (h->magic != MD_PACK_MAGIC || h->version != MD_PACK_VERSION ||
      h->numsectors > MD_MAX_SECTORS || h->numwalls > MD_MAX_WALLS ||
      !h->numtiles || h->numtiles > MD_MAX_TILES ||
      h->numpalookups == 0 || h->numpalookups > R_MAXSHADES ||
      h->numremaps > MD_MAX_PALS || h->pskybits > 15)
    return false;
  s_hdr = h;
  if (!inside(h->sectors, h->numsectors * sizeof(sectortype)) ||
      !inside(h->walls, h->numwalls * sizeof(walltype)) ||
      !inside(h->tiles, h->numtiles * sizeof(md_ptile_t)) ||
      !inside(h->picsiz, h->numtiles) ||
      !inside(h->palookup, h->numpalookups * 256u) ||
      !inside(h->remaps, MD_MAX_PALS + h->numremaps * 256u) ||
      !inside(h->transluc, 65536u) || !inside(h->tables, (2048 + 640) * 2)) {
    s_hdr = NULL;
    return false;
  }

  numsectors = (short)h->numsectors;
  numwalls = (short)h->numwalls;
  wall_flash = (const walltype *)(pack + h->walls);
  ok = carve();
  for (i = 0; ok && i < h->numsectors; i++)
    ok = sector_ok((const sectortype *)(pack + h->sectors) + i);
  for (i = 0; ok && i < h->numwalls; i++) ok = wall_ok(&wall_flash[i]);
  if (!ok) {
    s_hdr = NULL;
    numsectors = 0;
    numwalls = 0;
    return false;
  }
  r_pack = pack;
  memcpy(sector, pack + h->sectors, h->numsectors * sizeof(sectortype));
  memset(wall_ovr, 0, h->numwalls * sizeof(uint16_t));
  for (i = 0; i < s_npool; i++) s_free[i] = (uint16_t)(s_npool - 1 - i);
  s_nfree = s_npool;
  s_novl = 0;

  tiles = (const tile_t *)(pack + h->tiles);
  r_numtiles = (int32_t)h->numtiles;
  picsiz = pack + h->picsiz;
  numpalookups = (short)h->numpalookups;
  memcpy(s_pal0, pack + h->palookup, h->numpalookups * 256u);
  s_remapidx = pack + h->remaps;
  s_remaps = s_remapidx + MD_MAX_PALS;
  for (i = 0; i < MD_MAX_PALS; i++)
    if (s_remapidx[i] > h->numremaps) {
      s_hdr = NULL;
      r_pack = NULL;
      s_remapidx = NULL;
      return false;
    }
  transluc = (uint8_t *)(pack + h->transluc);
  sintable = (const short *)(pack + h->tables);
  r_tables((const short *)(pack + h->tables) + 2048);

  parallaxtype = (uint8_t)h->parallaxtype;
  pskybits = (short)h->pskybits;
  for (i = 0; i < MD_PSKY_MAX; i++) pskyoff[i] = h->pskyoff[i];
  parallaxyoffs = 0;
  parallaxyscale = 65536;
  showinvisibility = 0;
  return true;
}

/* ---- A frame ------------------------------------------------------ */

static inline short tile_ok(short t) {
  return (t >= 0 && t < r_numtiles) ? t : 0;
}

static void wall_set(int i, const walltype *w) {
  uint16_t o = wall_ovr[i];
  if (!memcmp(w, &wall_flash[i], sizeof(*w))) {
    /* as the pack has it again */
    if (o) {
      s_free[s_nfree++] = (uint16_t)(o - 1);
      wall_ovr[i] = 0;
      s_novl--;
    }
    return;
  }
  if (!o) {
    if (!s_nfree) {
      s_ovf |= MD_OVF_WALLS;
      return;
    }
    o = (uint16_t)(s_free[--s_nfree] + 1);
    wall_ovr[i] = o;
    s_novl++;
  }
  wall_pool[o - 1] = *w;
}

/* bits of the engine's, a byte each, into the window as the TT reads
   them */
static void put_bits(uint8_t *dst, const uint8_t *src, unsigned n) {
  unsigned i;
  for (i = 0; i < n; i++) dst[MD_SWAP_BYTE(i)] = src[i];
}

/* A tilted view's drawing: the TT's tile, its rows and columns the other
   way round, smaller by k / 16 if it must be to fit half the view's room
   (the other half the canvas) and the renderer's tables. */
#define R_TILT_BYTES (MD_VIEW_BYTES / 2)

static void tilt_size(unsigned ttw, unsigned tth, unsigned *dw, unsigned *dh) {
  unsigned k = 16;
  while (k > 1 && ((tth * k / 16) * (ttw * k / 16) > R_TILT_BYTES ||
                   tth * k / 16 > MAXXDIM || ttw * k / 16 > MAXYDIM))
    k--;
  *dw = tth * k / 16;
  *dh = ttw * k / 16;
}

bool R_RenderFrame(const uint16_t *rec, uint32_t words, uint8_t *view,
                   unsigned *w, unsigned *h, unsigned *planes, uint8_t *seen,
                   uint8_t *gotpic_out, r_stats_t *st) {
  const uint16_t *vw = NULL;
  uint32_t at = 0;
  int32_t i, j, sent;

  memset(st, 0, sizeof(*st));
  if (!s_hdr) return false;
  s_ovf = 0;
  spritesortcnt = 0;

  /* the records */
  while (at < words) {
    const unsigned type = rec[at] >> 8, n = rec[at] & 0xFFu;
    const uint16_t *r = rec + at + 1;
    if (type == MD_REC_END) break;
    if (at + 1 + n > words) return false;
    switch (type) {
      case MD_REC_VIEW:
        if (n != MD_VW_WORDS) return false;
        vw = r;
        break;
      case MD_REC_SECTOR:
        if (n != 1 + MD_SECTOR_WORDS) return false;
        if (r[0] < (uint16_t)numsectors) {
          sectortype sc;
          r_unpack_sector(r + 1, &sc);
          sc.ceilingpicnum = tile_ok(sc.ceilingpicnum);
          sc.floorpicnum = tile_ok(sc.floorpicnum);
          if (sector_ok(&sc)) sector[r[0]] = sc;
        }
        break;
      case MD_REC_WALL:
        if (n != 1 + MD_WALL_WORDS) return false;
        if (r[0] < (uint16_t)numwalls) {
          walltype wl;
          r_unpack_wall(r + 1, &wl);
          wl.picnum = tile_ok(wl.picnum);
          wl.overpicnum = tile_ok(wl.overpicnum);
          if (wall_ok(&wl)) wall_set(r[0], &wl);
        }
        break;
      case MD_REC_SPRITE:
        if (n != MD_SPRITE_WORDS) return false;
        if (spritesortcnt < MAXSPRITESONSCREEN) {
          spritetype *t = &tsprite[spritesortcnt];
          r_unpack_sprite(r, t);
          t->picnum = tile_ok(t->picnum);
          if (t->sectnum >= 0 && t->sectnum < numsectors) spritesortcnt++;
        } else {
          s_ovf |= MD_OVF_SPRITES;
        }
        break;
      case MD_REC_ROTATE:
        if (n != MD_RT_WORDS) return false;
        break; /* drawn after the view, below */
      default:
        break; /* reserved: passed over */
    }
    at += 1 + n;
  }
  if (!vw) return false;

  /* the view: a byte a pixel at MD_VIEW_PITCH, or for planes the canvas
     in the room's second half (r_planes.c), or the tilted view's tile in
     its first */
  {
    const unsigned flags = vw[MD_VW_FLAGS];
    const bool pl = (flags & MD_VWF_PLANES) != 0;
    const bool four = pl && (flags & MD_VWF_PLANES4) != 0;
    const bool tilt = pl && (flags & MD_VWF_TILT) != 0;
    const unsigned vwid = vw[MD_VW_W], vht = vw[MD_VW_H];
    const short sect = (short)vw[MD_VW_SECT];
    r_canvas_t cv;
    r_viewtile_t vt;
    uint8_t *dest = view;
    unsigned dw = vwid, dh = vht, dpitch = MD_VIEW_PITCH;

    if (vwid < 2 || vwid > MD_VIEW_MAX_W || vht < 1 || vht > MD_VIEW_MAX_H ||
        sect < 0 || sect >= numsectors)
      return false;
    if (pl) {
      cv.sx1 = (int16_t)vw[MD_VW_SX1];
      cv.sy1 = (int16_t)vw[MD_VW_SY1];
      cv.sx2 = (int16_t)vw[MD_VW_SX2];
      cv.sy2 = (int16_t)vw[MD_VW_SY2];
      if (cv.sx1 < 0 || (cv.sx1 & 15) || ((cv.sx2 + 1) & 15) ||
          cv.sx2 >= 320 || cv.sx2 <= cv.sx1 || cv.sy1 < 0 ||
          cv.sy2 >= R_MAXSCREENY || cv.sy2 < cv.sy1 ||
          vwid != (unsigned)(cv.sx2 - cv.sx1 + 1) / 2 ||
          vht != (unsigned)(cv.sy2 - cv.sy1 + 2) / 2 ||
          vht > MD_VIEW_PLANES_H)
        return false;
      cv.buf = view + MD_VIEW_BYTES / 2;
      cv.pitch = (int32_t)vwid;
      cv.w = (int32_t)vwid;
      cv.h = (int32_t)vht;
      dest = cv.buf;
      dpitch = vwid;
      if (tilt) {
        const unsigned ttw = vw[MD_VW_TILEW], tth = vw[MD_VW_TILEH];
        if (ttw < 1 || ttw > 320 || tth < 1 || tth > 320) return false;
        tilt_size(ttw, tth, &dw, &dh);
        if (dw < 2 || dh < 1) return false;
        dest = view;
        dpitch = dw;
        vt.data = view;
        vt.w = (int32_t)dh;
        vt.h = (int32_t)dw;
        vt.ttw = (int32_t)ttw;
        vt.tth = (int32_t)tth;
      }
    }
    *w = vwid;
    *h = vht;
    *planes = pl ? (four ? 4u : 8u) : 0u;

    frameplace = dest;
    setBytesPerLine(dpitch);
    for (i = 0; i <= (int32_t)dh; i++) ylookup[i] = i * (int32_t)dpitch;
    xdim = (int32_t)dw;
    r_set_ydim(vw[MD_VW_YDIM]);
    setview(0, 0, (int32_t)dw - 1, (int32_t)dh - 1);
    setaspect((int32_t)md_get32(vw + MD_VW_RANGE),
              (int32_t)md_get32(vw + MD_VW_YXASPECT));
    visibility = (int32_t)md_get32(vw + MD_VW_VIS);
    parallaxvisibility = (int32_t)md_get32(vw + MD_VW_PARAVIS);
    parallaxyoffs = (int32_t)md_get32(vw + MD_VW_PARAYOFFS);
    parallaxyscale = (int32_t)md_get32(vw + MD_VW_PARAYSCALE);
    totalclock = (int32_t)md_get32(vw + MD_VW_CLOCK);
    pskybits = (short)(vw[MD_VW_PSKYBITS] & 15);
    parallaxtype = (uint8_t)vw[MD_VW_PARALLAX];

    r_missing = 0;
    r_overflows = 0;
    memset(gotpic, 0, sizeof(gotpic));
    sent = spritesortcnt;

    {
      const uint32_t t0 = r_time_us();
      drawrooms((int32_t)md_get32(vw + MD_VW_X), (int32_t)md_get32(vw + MD_VW_Y),
                (int32_t)md_get32(vw + MD_VW_Z), (short)vw[MD_VW_ANG],
                (int32_t)md_get32(vw + MD_VW_HORIZ), sect);
      st->rooms_us = r_time_us() - t0;
    }

    /* of the sprites sent, those in the sectors drawn, in their order */
    for (i = j = 0; i < spritesortcnt; i++) {
      const int32_t sn = tsprite[i].sectnum;
      if (!(gotsector[sn >> 3] & pow2char[sn & 7])) continue;
      if (j != i) tsprite[j] = tsprite[i];
      j++;
    }
    spritesortcnt = j;
    st->sprites = (uint16_t)j;
    if (!(vw[MD_VW_FLAGS] & MD_VWF_NOSPRITES)) drawmasks();
    spritesortcnt = 0;

    if (pl) {
      /* what the TT draws over the view, in its order, then the planes */
      uint32_t k = 0;
      if (tilt) memset(cv.buf, 0, (size_t)vwid * vht);
      while (k < words) {
        const unsigned type = rec[k] >> 8, n = rec[k] & 0xFFu;
        if (type == MD_REC_END) break;
        if (type == MD_REC_ROTATE && r_rotate(&cv, rec + k + 1, tilt ? &vt : NULL))
          st->rotates++;
        k += 1 + n;
      }
      if (four)
        r_planes4(cv.buf, cv.pitch, cv.w, cv.h, view, st->colours);
      else
        r_planes(cv.buf, cv.pitch, cv.w, cv.h, view);
    }
  }

  put_bits(seen, gotsector, MD_SEEN_BYTES);
  put_bits(gotpic_out, gotpic, MD_GOTPIC_BYTES);
  for (i = 0, j = 0; i < (numsectors + 7) >> 3; i++) {
    uint8_t b = gotsector[i];
    while (b) {
      j += b & 1;
      b >>= 1;
    }
  }
  st->sectors = (uint16_t)j;
  st->sent = (uint16_t)sent;
  st->overlay = (uint16_t)s_novl;
  st->missing = (uint16_t)(r_missing > 65535 ? 65535 : r_missing);
  if (r_missing) s_ovf |= MD_OVF_TILES;
  if (r_overflows) s_ovf |= MD_OVF_BUNCH;
  st->overflows = s_ovf;
  return true;
}
