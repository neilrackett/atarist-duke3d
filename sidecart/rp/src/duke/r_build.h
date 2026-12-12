/*
 * "Build Engine & Tools" Copyright (c) 1993-1997 Ken Silverman
 * Ken Silverman's official web site: "http://www.advsys.net/ken"
 * See the included license file "BUILDLIC.TXT" for license info.
 *
 * r_build.h: what the Duke3D Accelerator's copy of the Build renderer
 * (r_engine.c, r_draw.c) shares, in place of the game's build.h, engine.h,
 * tiles.h, display.h and draw.h. Modified 2026 by Neil Rackett for the
 * RP2040:
 *
 * - The walls are the level pack's, in flash, read in place, except those
 *   that have changed since the level started, which are in RAM: WALL(i)
 *   is the one the renderer should see.
 * - The sectors are in RAM, the TT's as they are.
 * - The tiles are the pack's (md_ptile_t, duke_md_protocol.h): TILEDATA(i)
 *   is a tile's columns, or NULL where the pack hasn't it.
 * - The screen is the view in the cartridge window, at most 160 x 200.
 */

#ifndef R_BUILD_H
#define R_BUILD_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"
#include "fixedPoint_math.h"
#include "draw.h"

#define MAXSECTORS 1024
#define MAXWALLS 8192
#define MAXSPRITES 4096
#define MAXTILES 9216
#define MAXSTATUS 1024
#define MAXXDIM 160
#define MAXYDIM 200
#define MAXPALOOKUPS 256
#define MAXPSKYTILES 16
#define MAXSPRITESONSCREEN 256
#define R_MAXSCREENY 240 /* the TT's screen's rows, at most */

#ifdef ENGINE
#define EXTERN
#else
#define EXTERN extern
#endif

/* 40 bytes */
typedef struct {
  short wallptr, wallnum;
  int32_t ceilingz, floorz;
  short ceilingstat, floorstat;
  short ceilingpicnum, ceilingheinum;
  int8_t ceilingshade;
  uint8_t ceilingpal, ceilingxpanning, ceilingypanning;
  short floorpicnum, floorheinum;
  int8_t floorshade;
  uint8_t floorpal, floorxpanning, floorypanning;
  uint8_t visibility, filler;
  short lotag, hitag, extra;
} sectortype;

/* 32 bytes */
typedef struct {
  int32_t x, y;
  short point2, nextwall, nextsector, cstat;
  short picnum, overpicnum;
  int8_t shade;
  uint8_t pal, xrepeat, yrepeat, xpanning, ypanning;
  short lotag, hitag, extra;
} walltype;

/* 44 bytes */
typedef struct {
  int32_t x, y, z;
  short cstat, picnum;
  int8_t shade;
  uint8_t pal, clipdist, filler;
  uint8_t xrepeat, yrepeat;
  int8_t xoffset, yoffset;
  short sectnum, statnum;
  short ang, owner, xvel, yvel, zvel;
  short lotag, hitag, extra;
} spritetype;

typedef char r_sectortype_is_40[sizeof(sectortype) == 40 ? 1 : -1];
typedef char r_walltype_is_32[sizeof(walltype) == 32 ? 1 : -1];
typedef char r_spritetype_is_44[sizeof(spritetype) == 44 ? 1 : -1];

/* ---- The level ---------------------------------------------------- */

extern sectortype *sector;          /* numsectors, in RAM             */
extern const walltype *wall_flash;  /* numwalls, the pack's           */
extern uint16_t *wall_ovr;          /* each wall's slot in wall_pool + 1,
                                       or 0 for the pack's            */
extern walltype *wall_pool;         /* the walls that have changed    */

static inline walltype *r_wall(int i) {
  const uint16_t o = wall_ovr[i];
  return o ? &wall_pool[o - 1] : (walltype *)&wall_flash[i];
}
#define WALL(i) (*r_wall(i))

EXTERN short numsectors, numwalls;
EXTERN int32_t spritesortcnt;
EXTERN spritetype tsprite[MAXSPRITESONSCREEN];

/* ---- The tiles ---------------------------------------------------- */

extern const uint8_t *picsiz; /* the pack's */
#define picsiz_of(i) (picsiz[i])

typedef struct dimensions_s {
  short width;
  short height;
} dimensions_t;

/* md_ptile_t's layout: data is the columns' offset in the pack, with
   MD_PT_HALF in its low bits for a tile at half size, or 0 */
typedef struct tile_s {
  dimensions_t dim;
  int32_t animFlags;
  uint32_t data;
} tile_t;

#define R_PT_HALF 1u /* MD_PT_HALF */

extern const tile_t *tiles;
extern int32_t r_numtiles;
extern const uint8_t *r_pack;
extern int32_t r_missing; /* tiles drawn that the pack hasn't, this frame */

static inline uint8_t *r_tiledata(int i) {
  const uint32_t d = tiles[i].data & ~3u;
  if (!d) {
    r_missing++;
    return NULL;
  }
  return (uint8_t *)(r_pack + d);
}
#define TILEDATA(i) r_tiledata(i)

/* 1 for a tile at half size: (w + 1) / 2 columns of (h + 1) / 2, each
   texel two by two of the tile's */
static inline int32_t r_tilehalf(int i) {
  return (int32_t)(tiles[i].data & R_PT_HALF);
}

/* picsiz of a tile's data: one less each way at half size */
static inline int32_t r_datapicsiz(int i) {
  return (int32_t)picsiz_of(i) - (r_tilehalf(i) ? 0x11 : 0);
}

extern uint8_t gotpic[(MAXTILES + 7) >> 3];
extern uint8_t gotsector[(MAXSECTORS + 7) >> 3]; /* drawn this frame */
extern int32_t r_overflows;  /* the renderer's tables ran out */
extern int32_t totalclocklock;
void setgotpic(int32_t tilenume);
int animateoffs(int16_t tilenum);
#define TILE_MakeAvailable(picID) ((void)0)

/* ---- The view ----------------------------------------------------- */

EXTERN int32_t xdim, ydim;
EXTERN int32_t ylookup[MAXYDIM + 1];
EXTERN int32_t yxaspect, viewingrange;
EXTERN volatile int32_t totalclock;
EXTERN int32_t numframes;
extern const short *sintable; /* the pack's */
EXTERN short numpalookups;
/* A palookup: pal 0's in RAM, the others made from it and the pal's
   remap into a few slots in RAM as they are wanted (r_main.c), or NULL
   for a pal that has none. A pointer stays good until 3 other pals have
   been wanted since (R_PALSLOTS slots at most, 3 for the largest
   levels). */
#define R_PALSLOTS 4
uint8_t *r_palookup(int pal);
#define PALOOKUP(i) r_palookup(i)
EXTERN uint8_t parallaxtype, showinvisibility;
EXTERN int32_t parallaxyoffs, parallaxyscale;
EXTERN int32_t visibility, parallaxvisibility;
EXTERN int32_t windowx1, windowy1, windowx2, windowy2;
EXTERN short startumost[MAXXDIM], startdmost[MAXXDIM];
EXTERN short pskyoff[MAXPSKYTILES], pskybits;
EXTERN uint8_t vidoption;
EXTERN uint8_t show2dsector[(MAXSECTORS + 7) >> 3];

extern uint8_t *frameplace;
extern int32_t bytesperline;
extern uint8_t *transluc;

extern int32_t xdimen, xdimenrecip, halfxdimen, xdimenscale, xdimscale;
extern int32_t wx1, wy1, wx2, wy2, ydimen;
extern int32_t *horizlookup, *horizlookup2, horizycent;
extern int32_t oxdimen, oviewingrange, oxyaspect;
extern uint8_t pow2char[8];
extern int32_t pow2long[32];
extern int32_t reciptable[2048];

/* ---- The renderer's calls ----------------------------------------- */

#define faketimerhandler() ((void)0)

void drawrooms(int32_t daposx, int32_t daposy, int32_t daposz, short daang,
               int32_t dahoriz, short dacursectnum);
void drawmasks(void);
void setview(int32_t x1, int32_t y1, int32_t x2, int32_t y2);
void setaspect(int32_t daxrange, int32_t daaspect);
int getceilzofslope(short sectnum, int32_t dax, int32_t day);
int getflorzofslope(short sectnum, int32_t dax, int32_t day);
void getzsofslope(short sectnum, int32_t dax, int32_t day, int32_t *ceilz,
                  int32_t *florz);
int getangle(int32_t xvect, int32_t yvect);
int ksqrt(int32_t num);
int32_t krecip(int32_t num);
void r_tables(const short *radarang640);
void r_set_ydim(int32_t newydim);

#endif /* R_BUILD_H */
