/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * File: md_build.c
 * Description: A level's pack, made on the cartridge from the copy of the
 *              TT's DUKE3D.GRP on its card and the map the TT sent (see
 *              md_build.h, and duke_md_protocol.h for the pack).
 *
 * What goes in: the level's sectors and walls as the game starts it (MAP,
 * kept on the card until LEVEL), PALETTE.DAT's palookup and translucency,
 * LOOKUP.DAT's remaps, TABLES.DAT's sines and angles, every tile's size
 * and animation, and the columns of the tiles the TT wants (LEVEL's
 * bitmaps), with the frames of their animations. If they are more than
 * the flash holds, tiles go to half size, those the TT wants less and the
 * largest first, then, if it must, are left out the same way.
 *
 * Its memory is the renderer's arena (md_arena.h) for the tiles' table and
 * the cartridge window after the request (md_main_window) for the rest, as
 * no frame is drawn meanwhile. An error anywhere longjmps to
 * md_build_level with why.
 */

#include "md_build.h"

#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "debug.h"
#include "duke/r_build.h"
#include "duke/r_unpack.h"
#include "duke_md_protocol.h"
#include "md_arena.h"
#include "md_main.h"
#include "md_pack.h"
#include "md_sd.h"
#include "pico/stdlib.h"

#ifndef RELEASE_VERSION
#define RELEASE_VERSION "dev"
#endif

#define GRP 0u           /* the GRP's number in md_sd.c */
#define MAXARTS 64       /* TILES000.ART to TILES063.ART */
#define SCRATCH 16384u   /* the window's buffer for reading and writing */

/* A tile, while the pack is made: as the ART has it, and what of it goes
 * in. */
typedef struct {
  int16_t w, h;
  int32_t anm;
  uint32_t src; /* its columns' place in the GRP */
} btile_t;

#define BT_WANT 1  /* the TT wants it */
#define BT_FIRST 2 /* and wants it more than the rest */
#define BT_HALF 4  /* at half size */
#define BT_DROP 8  /* left out */

typedef struct {
  uint32_t ofs, size;
} gfile_t;

static jmp_buf s_jmp;
static char s_why[96];
static uint16_t s_err;

static const uint16_t *s_req;
static uint32_t s_reqwords;
static uint32_t s_id, s_check;

static gfile_t s_art[MAXARTS];
static unsigned s_numarts;
static gfile_t s_palette, s_lookup, s_tables;

static btile_t *s_tiles; /* numtiles, in the arena */
static uint8_t *s_flags; /* numtiles, in the arena */
static uint32_t s_numtiles;
static uint32_t s_numsectors, s_numwalls;
static uint32_t s_numpalookups, s_numremaps;
static uint8_t s_remapidx[MD_MAX_PALS];

static uint8_t *s_buf; /* SCRATCH bytes of the window */
static uint8_t *s_out; /* SCRATCH bytes of the window: what goes to flash */
static uint32_t s_outn;
static uint32_t s_pos; /* the pack's bytes written */

static unsigned s_bar;

/* ------------------------------------------------------------------ */
/* Errors and progress                                                  */
/* ------------------------------------------------------------------ */

static void fail(const char *fmt, ...)
    __attribute__((noreturn, format(printf, 1, 2)));
static void fail(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(s_why, sizeof(s_why), fmt, ap);
  va_end(ap);
  if (!s_err) s_err = MD_ERR_LEVEL;
  longjmp(s_jmp, 1);
}

static void show(unsigned step, unsigned bar) {
  if (bar > 256) bar = 256;
  s_bar = bar;
  md_main_status(MD_ST_PACK_BAR, (uint16_t)bar);
  md_main_status(MD_ST_PACK_STEP, (uint16_t)step);
}

static unsigned bar_at(unsigned from, unsigned to, uint32_t done,
                       uint32_t total) {
  if (!total || done >= total) return to;
  return from + (unsigned)((uint64_t)(to - from) * done / total);
}

/* ------------------------------------------------------------------ */
/* The GRP                                                              */
/* ------------------------------------------------------------------ */

static void grp_read(uint32_t pos, void *dst, uint32_t len) {
  if (!md_sd_read(GRP, pos, dst, len)) fail("couldn't read the GRP");
}

static bool name_is(const uint8_t *n, const char *want) {
  unsigned i;
  for (i = 0; i < 12; i++) {
    char c = (char)n[i];
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c != want[i]) return false;
    if (!c) return true;
  }
  return want[12] == 0;
}

/* The files the pack is made from, by the GRP's directory: 16 bytes of
 * header ("KenSilverman", the files), then 16 a file (its name, 12 bytes,
 * and its size), then the files in that order. */
static void grp_dir(void) {
  uint8_t hdr[16];
  uint32_t files, i, at, ofs;
  grp_read(0, hdr, 16);
  if (memcmp(hdr, "KenSilverman", 12)) fail("the GRP is damaged");
  files = md_le32(hdr + 12);
  if (!files || files > 4096) fail("the GRP is damaged");
  memset(s_art, 0, sizeof(s_art));
  memset(&s_palette, 0, sizeof(s_palette));
  memset(&s_lookup, 0, sizeof(s_lookup));
  memset(&s_tables, 0, sizeof(s_tables));
  ofs = 16 + files * 16;
  for (at = 0; at < files;) {
    const uint32_t n = files - at < SCRATCH / 16 ? files - at : SCRATCH / 16;
    grp_read(16 + at * 16, s_buf, n * 16);
    for (i = 0; i < n; i++) {
      const uint8_t *e = s_buf + i * 16;
      const uint32_t size = md_le32(e + 12);
      char want[13];
      unsigned k;
      if (name_is(e, "PALETTE.DAT")) {
        s_palette.ofs = ofs;
        s_palette.size = size;
      } else if (name_is(e, "LOOKUP.DAT")) {
        s_lookup.ofs = ofs;
        s_lookup.size = size;
      } else if (name_is(e, "TABLES.DAT")) {
        s_tables.ofs = ofs;
        s_tables.size = size;
      } else {
        for (k = 0; k < MAXARTS; k++) {
          snprintf(want, sizeof(want), "TILES%03u.ART", k);
          if (name_is(e, want)) {
            s_art[k].ofs = ofs;
            s_art[k].size = size;
            break;
          }
        }
      }
      ofs += size;
    }
    at += n;
  }
  if (!s_palette.size || !s_lookup.size || !s_tables.size || !s_art[0].size)
    fail("the GRP hasn't the art, the palette and the tables");
  /* as the engine loads them: from TILES000.ART until one isn't there */
  for (s_numarts = 0; s_numarts < MAXARTS && s_art[s_numarts].size;)
    s_numarts++;
}

/* Every tile's size and animation, and where its columns are, from the
 * ARTs' headers. */
static void art_tiles(uint32_t arena_size, uint8_t *arena) {
  unsigned a;
  uint32_t i, used;
  /* the art's end first, for the table's size */
  s_numtiles = 0;
  for (a = 0; a < s_numarts; a++) {
    uint8_t h[16];
    int32_t end;
    if (s_art[a].size < 16) fail("TILES%03u.ART is damaged", a);
    grp_read(s_art[a].ofs, h, 16);
    end = (int32_t)md_le32(h + 12);
    if (md_le32(h) != 1 || end < (int32_t)md_le32(h + 8) || end < 0)
      fail("TILES%03u.ART is damaged", a);
    if ((uint32_t)end + 1 > s_numtiles) s_numtiles = (uint32_t)end + 1;
  }
  if (s_numtiles > MD_MAX_TILES) s_numtiles = MD_MAX_TILES;
  used = s_numtiles * (uint32_t)sizeof(btile_t);
  if (used + s_numtiles > arena_size) fail("the art has too many tiles");
  s_tiles = (btile_t *)arena;
  s_flags = arena + used;
  memset(s_tiles, 0, used);
  memset(s_flags, 0, s_numtiles);

  for (a = 0; a < s_numarts; a++) {
    uint8_t h[16];
    uint32_t start, end, n, data, j;
    grp_read(s_art[a].ofs, h, 16);
    start = md_le32(h + 8);
    end = md_le32(h + 12);
    n = end - start + 1;
    data = 16 + n * 8;
    if (data > s_art[a].size) fail("TILES%03u.ART is damaged", a);
    /* the sizes, a part at a time: x, then y, then picanm */
    for (j = 0; j < n;) {
      const uint32_t k = n - j < SCRATCH / 8 ? n - j : SCRATCH / 8;
      uint32_t t;
      grp_read(s_art[a].ofs + 16 + j * 2, s_buf, k * 2);
      grp_read(s_art[a].ofs + 16 + n * 2 + j * 2, s_buf + k * 2, k * 2);
      grp_read(s_art[a].ofs + 16 + n * 4 + j * 4, s_buf + k * 4, k * 4);
      for (t = 0; t < k; t++) {
        const uint32_t tile = start + j + t;
        int16_t w = (int16_t)md_le16(s_buf + t * 2);
        int16_t ht = (int16_t)md_le16(s_buf + k * 2 + t * 2);
        const uint32_t bytes =
            (w > 0 && ht > 0) ? (uint32_t)w * (uint32_t)ht : 0;
        if (tile < s_numtiles) {
          btile_t *bt = &s_tiles[tile];
          bt->w = w;
          bt->h = ht;
          bt->anm = (int32_t)md_le32(s_buf + k * 4 + t * 4);
          bt->src = s_art[a].ofs + data;
        }
        data += bytes;
      }
      j += k;
    }
    if (data > s_art[a].size) fail("TILES%03u.ART is damaged", a);
  }
  /* zero-sized tiles have no columns */
  for (i = 0; i < s_numtiles; i++)
    if (s_tiles[i].w <= 0 || s_tiles[i].h <= 0) {
      s_tiles[i].w = s_tiles[i].w < 0 ? 0 : s_tiles[i].w;
      s_tiles[i].h = s_tiles[i].h < 0 ? 0 : s_tiles[i].h;
    }
}

/* The engine's picsiz: each side's log2, rounded down, at least 1. */
static uint8_t picsiz_of_size(int w, int h) {
  int j = 15, k = 15;
  while (j > 1 && (1 << j) > w) j--;
  while (k > 1 && (1 << k) > h) k--;
  return (uint8_t)(j + (k << 4));
}

/* ------------------------------------------------------------------ */
/* What the TT wants                                                    */
/* ------------------------------------------------------------------ */

static bool req_bit(unsigned which, uint32_t t) {
  const uint16_t *b = s_req + MD_LV_TILES + which * MD_LV_TILE_WORDS;
  return t < MD_MAX_TILES && (b[t >> 4] >> (t & 15)) & 1u;
}

static void want(uint32_t t, uint8_t f) {
  if (t < s_numtiles && s_tiles[t].w > 0 && s_tiles[t].h > 0)
    s_flags[t] |= f;
}

/* the tiles wanted, and the frames of their animations, as animateoffs
 * can pick them */
static uint32_t wanted(void) {
  uint32_t t, n = 0;
  for (t = 0; t < s_numtiles; t++) {
    uint8_t f = 0;
    if (req_bit(0, t)) f |= BT_WANT;
    if (req_bit(1, t)) f |= BT_WANT | BT_FIRST;
    if (!f) continue;
    want(t, f);
    {
      const int32_t anm = s_tiles[t].anm;
      const int32_t frames = anm & 63;
      int32_t k;
      if (frames > 0 && (anm & 192)) {
        for (k = 1; k <= frames; k++) {
          if ((anm & 192) == 192)
            want((uint32_t)((int32_t)t - k), f);
          else
            want(t + (uint32_t)k, f);
        }
      }
    }
  }
  for (t = 0; t < s_numtiles; t++)
    if (s_flags[t] & BT_WANT) n++;
  return n;
}

/* ------------------------------------------------------------------ */
/* Sizes                                                                */
/* ------------------------------------------------------------------ */

static inline uint32_t al4(uint32_t n) { return (n + 3u) & ~3u; }

static inline bool can_halve(const btile_t *t) {
  return t->w >= 4 && t->h >= 4;
}

static uint32_t tile_bytes(uint32_t t) {
  const btile_t *bt = &s_tiles[t];
  const uint8_t f = s_flags[t];
  if (!(f & BT_WANT) || (f & BT_DROP)) return 0;
  if (f & BT_HALF)
    return al4((uint32_t)((bt->w + 1) >> 1) * (uint32_t)((bt->h + 1) >> 1));
  return al4((uint32_t)bt->w * (uint32_t)bt->h);
}

/* the pack's parts, at offsets from its start */
typedef struct {
  uint32_t sectors, walls, tiles, picsiz, palookup, remaps, transluc, tables,
      art, end;
} layout_t;

static void lay_out(layout_t *l) {
  uint32_t t, art = 0;
  l->sectors = MD_PACK_HEADER_BYTES;
  l->walls = l->sectors + al4(s_numsectors * (uint32_t)sizeof(sectortype));
  l->tiles = l->walls + al4(s_numwalls * (uint32_t)sizeof(walltype));
  l->picsiz = l->tiles + s_numtiles * (uint32_t)sizeof(md_ptile_t);
  l->palookup = l->picsiz + al4(s_numtiles);
  l->remaps = l->palookup + al4(s_numpalookups * 256u);
  l->transluc = l->remaps + MD_MAX_PALS + s_numremaps * 256u;
  l->tables = l->transluc + 65536u;
  l->art = l->tables + al4((2048 + 640) * 2);
  for (t = 0; t < s_numtiles; t++) art += tile_bytes(t);
  l->end = l->art + art;
}

/* the tiles that may change, largest first, those wanted less before
 * the others; returns how many */
static uint32_t candidates(uint16_t *list, uint32_t room, uint8_t without) {
  uint32_t t, n = 0, i;
  for (t = 0; t < s_numtiles && n < room; t++) {
    const uint8_t f = s_flags[t];
    if (!(f & BT_WANT) || (f & without)) continue;
    if ((without & BT_HALF) && !can_halve(&s_tiles[t])) continue;
    list[n++] = (uint16_t)t;
  }
  /* insertion sort: less wanted first, then larger first */
  for (i = 1; i < n; i++) {
    const uint16_t c = list[i];
    const uint32_t cf = s_flags[c] & BT_FIRST;
    const uint32_t cs = (uint32_t)s_tiles[c].w * (uint32_t)s_tiles[c].h;
    uint32_t j = i;
    while (j > 0) {
      const uint16_t p = list[j - 1];
      const uint32_t pf = s_flags[p] & BT_FIRST;
      const uint32_t ps = (uint32_t)s_tiles[p].w * (uint32_t)s_tiles[p].h;
      if (pf < cf || (pf == cf && ps >= cs)) break;
      list[j] = p;
      j--;
    }
    list[j] = c;
  }
  return n;
}

/* halve, then drop, until the pack fits; returns its size */
static uint32_t fit(uint32_t max, uint32_t *halved, uint32_t *dropped) {
  layout_t l;
  uint16_t *list = (uint16_t *)s_buf;
  const uint32_t room = SCRATCH / 2;
  uint32_t n, i;
  int32_t over;
  *halved = *dropped = 0;
  lay_out(&l);
  if (l.end <= max) return l.end;
  over = (int32_t)(l.end - max);
  n = candidates(list, room, BT_HALF);
  for (i = 0; i < n && over > 0; i++) {
    const uint32_t before = tile_bytes(list[i]);
    s_flags[list[i]] |= BT_HALF;
    over -= (int32_t)(before - tile_bytes(list[i]));
    (*halved)++;
  }
  if (over > 0) {
    n = candidates(list, room, BT_DROP);
    for (i = 0; i < n && over > 0; i++) {
      over -= (int32_t)tile_bytes(list[i]);
      s_flags[list[i]] |= BT_DROP;
      (*dropped)++;
    }
  }
  lay_out(&l);
  return l.end;
}

/* ------------------------------------------------------------------ */
/* Writing                                                              */
/* ------------------------------------------------------------------ */

static void out_flush(void) {
  if (s_outn) md_pack_write(s_out, s_outn);
  s_pos += s_outn;
  s_outn = 0;
}

static void out(const void *p, uint32_t n) {
  const uint8_t *b = p;
  while (n) {
    uint32_t k = SCRATCH - s_outn;
    if (k > n) k = n;
    memcpy(s_out + s_outn, b, k);
    s_outn += k;
    b += k;
    n -= k;
    if (s_outn == SCRATCH) out_flush();
  }
}

static void out_pad(void) {
  static const uint8_t z[4] = {0, 0, 0, 0};
  const uint32_t at = s_pos + s_outn;
  if (at & 3u) out(z, 4u - (at & 3u));
}

static void out_grp(uint32_t pos, uint32_t n) {
  while (n) {
    const uint32_t k = n < SCRATCH ? n : SCRATCH;
    grp_read(pos, s_buf, k);
    out(s_buf, k);
    pos += k;
    n -= k;
  }
}

/* the map from the card, unpacked */
static void out_map(void) {
  uint32_t i;
  const uint32_t sw = MD_SECTOR_WORDS * 2u, ww = MD_WALL_WORDS * 2u;
  for (i = 0; i < s_numsectors; i++) {
    sectortype s;
    if (!md_sd_map_read(i * sw, s_buf, sw)) fail("couldn't read the map");
    r_unpack_sector((const uint16_t *)s_buf, &s);
    if (s.ceilingpicnum < 0 || (uint32_t)s.ceilingpicnum >= s_numtiles)
      s.ceilingpicnum = 0;
    if (s.floorpicnum < 0 || (uint32_t)s.floorpicnum >= s_numtiles)
      s.floorpicnum = 0;
    if (s.wallptr < 0 || s.wallnum < 0 ||
        (uint32_t)s.wallptr + (uint32_t)s.wallnum > s_numwalls)
      fail("the map is damaged");
    out(&s, sizeof(s));
  }
  out_pad();
  for (i = 0; i < s_numwalls; i++) {
    walltype w;
    if (!md_sd_map_read(s_numsectors * sw + i * ww, s_buf, ww))
      fail("couldn't read the map");
    r_unpack_wall((const uint16_t *)s_buf, &w);
    if (w.picnum < 0 || (uint32_t)w.picnum >= s_numtiles) w.picnum = 0;
    if (w.overpicnum < 0 || (uint32_t)w.overpicnum >= s_numtiles)
      w.overpicnum = 0;
    if (w.point2 < 0 || (uint32_t)w.point2 >= s_numwalls)
      fail("the map is damaged");
    out(&w, sizeof(w));
  }
  out_pad();
}

/* a tile's columns, or every other texel of every other column */
static void out_tile(uint32_t t) {
  const btile_t *bt = &s_tiles[t];
  const uint32_t w = (uint32_t)bt->w, h = (uint32_t)bt->h;
  if (!(s_flags[t] & BT_HALF)) {
    out_grp(bt->src, w * h);
  } else {
    const uint32_t hh = (h + 1) >> 1;
    uint8_t col[(MD_VIEW_MAX_H + 1) / 2 + 1];
    uint32_t x, y;
    /* columns two at a time, of which the first is taken */
    const uint32_t per = SCRATCH / (2 * h) ? SCRATCH / (2 * h) : 0;
    if (per == 0) fail("tile %lu is too tall", (unsigned long)t);
    for (x = 0; x < w; x += 2 * per) {
      uint32_t cols = w - x < 2 * per ? w - x : 2 * per;
      uint32_t c;
      grp_read(bt->src + x * h, s_buf, cols * h);
      for (c = 0; c < cols; c += 2) {
        const uint8_t *src = s_buf + c * h;
        uint32_t done = 0;
        for (y = 0; y < hh; y++) {
          col[done++] = src[y * 2];
          if (done == sizeof(col)) {
            out(col, done);
            done = 0;
          }
        }
        if (done) out(col, done);
      }
    }
  }
  out_pad();
}

static void tick(uint32_t done, uint32_t total) {
  const unsigned bar = bar_at(96, 224, done, total);
  if (bar != s_bar) show(MD_PS_PACKING, bar);
}

static void erase_progress(unsigned step, uint32_t done, uint32_t size) {
  show(step, bar_at(64, 96, done, size));
}

static void card_progress(unsigned step, uint32_t done, uint32_t total) {
  if (step == MD_PS_ERASING)
    show(step, bar_at(0, 64, done, total));
  else if (step == MD_PS_LOADING)
    show(step, bar_at(64, 256, done, total));
  else
    show(step, bar_at(224, 256, done, total));
}

/* ------------------------------------------------------------------ */
/* The level                                                            */
/* ------------------------------------------------------------------ */

static void hash(md_sum_t *s, uint32_t *fnv, const void *p, uint32_t n) {
  const uint8_t *b = p;
  uint32_t i;
  md_sum(s, b, n & ~1u);
  for (i = 0; i < n; i++) *fnv = (*fnv ^ b[i]) * 16777619u;
}

/* the pack's id and check, from all it is made from; and the card's
 * stamp (md_sd_cache_stamp), from all but the request */
static uint32_t key(void) {
  md_sum_t s = {0, 0};
  uint32_t fnv = 2166136261u, grp[4];
  struct {
    uint32_t version, max;
    char firmware[48];
  } k;
  uint32_t stamp;
  memset(&k, 0, sizeof(k));
  k.version = MD_PACK_VERSION;
  k.max = md_pack_max();
  strncpy(k.firmware, RELEASE_VERSION, sizeof(k.firmware) - 1);
  hash(&s, &fnv, &k, sizeof(k));
  if (md_sd_pak_ident(GRP, grp)) hash(&s, &fnv, grp, sizeof(grp));
  stamp = fnv | 1u;
  hash(&s, &fnv, s_req, s_reqwords * 2);
  s_id = md_sum_value(&s) | 1u;
  s_check = fnv;
  return stamp;
}

/* what the pack in flash is, and how it came there, for the TT's console */
static void say(const char *how) {
  const md_pack_header_t *h = (const md_pack_header_t *)md_pack_base();
  char text[128];
  int n = snprintf(text, sizeof(text), "%lu KB, %lu tiles",
                   (unsigned long)(h->size >> 10), (unsigned long)h->wanted);
  if (h->halved)
    n += snprintf(text + n, sizeof(text) - (size_t)n, ", %lu at half size",
                  (unsigned long)h->halved);
  if (h->dropped)
    n += snprintf(text + n, sizeof(text) - (size_t)n, ", %lu left out",
                  (unsigned long)h->dropped);
  snprintf(text + n, sizeof(text) - (size_t)n, ", %s", how);
  md_main_result("%s", text);
}

uint8_t *md_arena(uint32_t *size) {
#ifdef MDFW_VERSION
  static uint8_t s_arena[MD_ARENA_MIN] __attribute__((aligned(8)));
  *size = sizeof(s_arena);
  return s_arena;
#else
  extern uint8_t __arena_start__[], __arena_end__[];
  *size = (uint32_t)(__arena_end__ - __arena_start__);
  return __arena_start__;
#endif
}

static void build(void) {
  const uint32_t t0 = time_us_32();
  uint32_t wsize, asize, size, halved, dropped, numwanted, t, tdone;
  uint8_t *w = md_main_window(&wsize);
  uint8_t *arena = md_arena(&asize);
  md_pack_header_t hdr;
  layout_t l;
  uint8_t pal[2];

  if (wsize < MD_REQUEST_BYTES + 2 * SCRATCH) fail("the window is too small");
  s_buf = w + MD_REQUEST_BYTES;
  s_out = s_buf + SCRATCH;
  show(MD_PS_READING, 0);

  grp_dir();
  show(MD_PS_READING, 16);
  art_tiles(asize, arena);
  show(MD_PS_READING, 48);
  numwanted = wanted();

  /* PALETTE.DAT: the palette, the shades, pal 0's palookup, transluc */
  grp_read(s_palette.ofs + 768, pal, 2);
  s_numpalookups = md_le16(pal);
  if (!s_numpalookups || s_numpalookups > 64 ||
      768 + 2 + s_numpalookups * 256u + 65536u > s_palette.size)
    fail("PALETTE.DAT is damaged");
  /* LOOKUP.DAT: the remaps, each a pal and 256 bytes */
  {
    uint8_t numl;
    uint32_t i;
    grp_read(s_lookup.ofs, &numl, 1);
    if (1u + numl * 257u > s_lookup.size) fail("LOOKUP.DAT is damaged");
    memset(s_remapidx, 0, sizeof(s_remapidx));
    s_numremaps = 0;
    for (i = 0; i < numl; i++) {
      uint8_t p;
      grp_read(s_lookup.ofs + 1 + i * 257u, &p, 1);
      if (p && !s_remapidx[p]) s_remapidx[p] = (uint8_t)++s_numremaps;
    }
  }
  if (s_tables.size < (2048 + 640) * 2) fail("TABLES.DAT is damaged");

  size = fit(md_pack_max(), &halved, &dropped);
  if (size > md_pack_max()) {
    s_err = MD_ERR_PACK_SIZE;
    fail("the level needs %lu KB of flash, of %lu",
         (unsigned long)(size >> 10), (unsigned long)(md_pack_max() >> 10));
  }
  lay_out(&l);
  show(MD_PS_ERASING, 64);
  if (!md_pack_begin(size, erase_progress))
    fail("it couldn't make room for the level");
  show(MD_PS_PACKING, 96);

  /* the header */
  memset(&hdr, 0, sizeof(hdr));
  hdr.magic = MD_PACK_MAGIC;
  hdr.version = MD_PACK_VERSION;
  hdr.id = s_id;
  hdr.size = size;
  hdr.check = s_check;
  hdr.sum = 0; /* md_pack_end's */
  hdr.numsectors = s_numsectors;
  hdr.numwalls = s_numwalls;
  hdr.sectors = l.sectors;
  hdr.walls = l.walls;
  hdr.numtiles = s_numtiles;
  hdr.tiles = l.tiles;
  hdr.picsiz = l.picsiz;
  hdr.numpalookups = s_numpalookups;
  hdr.palookup = l.palookup;
  hdr.remaps = l.remaps;
  hdr.numremaps = s_numremaps;
  hdr.transluc = l.transluc;
  hdr.tables = l.tables;
  hdr.parallaxtype = s_req[MD_LV_PARALLAX];
  hdr.pskybits = s_req[MD_LV_PSKYBITS] & 15u;
  for (t = 0; t < MD_PSKY_MAX; t++)
    hdr.pskyoff[t] = (int16_t)s_req[MD_LV_PSKYOFF + t];
  hdr.halved = halved;
  hdr.dropped = dropped;
  hdr.tilebytes = l.end - l.art;
  hdr.wanted = numwanted;
  s_pos = 0;
  s_outn = 0;
  out(&hdr, sizeof(hdr));

  /* the map */
  out_map();
  if (s_pos + s_outn != l.tiles) fail("the level came out the wrong size");

  /* the tiles' table */
  {
    uint32_t data = l.art;
    for (t = 0; t < s_numtiles; t++) {
      md_ptile_t pt;
      const uint32_t n = tile_bytes(t);
      pt.w = s_tiles[t].w;
      pt.h = s_tiles[t].h;
      pt.anm = s_tiles[t].anm;
      pt.data = n ? data | ((s_flags[t] & BT_HALF) ? MD_PT_HALF : 0) : 0;
      data += n;
      out(&pt, sizeof(pt));
    }
    for (t = 0; t < s_numtiles; t++) {
      const uint8_t p = picsiz_of_size(s_tiles[t].w, s_tiles[t].h);
      out(&p, 1);
    }
    out_pad();
  }
  /* the palookup, the remaps, transluc, the tables */
  out_grp(s_palette.ofs + 770, s_numpalookups * 256u);
  out_pad();
  out(s_remapidx, MD_MAX_PALS);
  {
    uint8_t numl;
    uint32_t i;
    grp_read(s_lookup.ofs, &numl, 1);
    for (i = 0; i < s_numremaps; i++) {
      /* the remaps in the order their pals were first seen */
      uint32_t j;
      for (j = 0; j < numl; j++) {
        uint8_t p;
        grp_read(s_lookup.ofs + 1 + j * 257u, &p, 1);
        if (p && s_remapidx[p] == i + 1) {
          out_grp(s_lookup.ofs + 2 + j * 257u, 256);
          break;
        }
      }
    }
  }
  if (s_pos + s_outn != l.transluc) fail("the level came out the wrong size");
  out_grp(s_palette.ofs + 770 + s_numpalookups * 256u, 65536u);
  out_grp(s_tables.ofs, (2048 + 640) * 2);
  out_pad();
  if (s_pos + s_outn != l.art) fail("the level came out the wrong size");

  /* the art */
  tdone = 0;
  for (t = 0; t < s_numtiles; t++) {
    if (!tile_bytes(t)) continue;
    out_tile(t);
    tdone += tile_bytes(t);
    tick(tdone, hdr.tilebytes);
  }
  out_flush();
  if (s_pos != size) fail("the level came out the wrong size");
  s_err = md_pack_end();
  if (s_err) fail("the level didn't go into flash whole");
  DPRINTF("LEVEL %08lx: %lu bytes, %lu tiles (%lu halved, %lu dropped) in "
          "%lu ms\n",
          (unsigned long)s_id, (unsigned long)size, (unsigned long)numwanted,
          (unsigned long)halved, (unsigned long)dropped,
          (unsigned long)((time_us_32() - t0) / 1000));
}

uint16_t md_build_level(const uint16_t *req, uint32_t words) {
  s_req = req;
  s_reqwords = words;
  s_err = 0;
  if (words != MD_LV_WORDS) {
    md_main_result(MD_NAME ": the level's request makes no sense");
    return MD_ERR_BAD_CMD;
  }
  s_numsectors = req[MD_LV_NUMSECTORS];
  s_numwalls = req[MD_LV_NUMWALLS];
  if (!s_numsectors || s_numsectors > MD_MAX_SECTORS || !s_numwalls ||
      s_numwalls > MD_MAX_WALLS) {
    md_main_result(MD_NAME ": the level's request makes no sense");
    return MD_ERR_BAD_CMD;
  }
  if (!md_sd_paks_ok()) {
    md_main_result(MD_NAME ": the GRP isn't on SD card");
    return MD_ERR_NO_GRP;
  }
  if (!md_sd_map_ok(s_numsectors, s_numwalls, md_get32(req + MD_LV_MAPSUM))) {
    md_main_result(MD_NAME ": the map didn't come whole");
    return MD_ERR_ORDER;
  }
  md_sd_cache_stamp(key());

  /* the flash holds it, or the card does */
  if (md_pack_id() == s_id && md_pack_check() == s_check) {
    say("in flash already");
    return 0;
  }
  show(MD_PS_LOADING, 0);
  if (md_sd_pack_load(s_id, s_check, card_progress)) {
    md_sd_close();
    say("from SD card");
    return 0;
  }

  if (setjmp(s_jmp)) {
    md_sd_close();
    md_main_result(MD_NAME ": %s", s_why);
    DPRINTF("LEVEL: %s\n", s_why);
    return s_err;
  }
  build();
  md_sd_close();
  say("made");
  md_sd_pack_save(card_progress);
  return 0;
}
