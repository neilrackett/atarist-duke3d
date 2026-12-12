/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * r_planes.c: a planes frame's last two steps (MD_VWF_PLANES,
 * duke_md_protocol.h). What the TT draws over the view, its rotatesprites
 * (the weapon, the crosshair, messages, the tilted view), drawn into the
 * view as it lies at half the screen's size each way; then the view
 * turned into the screen's eight planes, each of its pixels two of the
 * screen's across, for the TT to copy to its screen as they are; or into
 * an ST's four (r_planes4), each colour shown as the ST's PALETTE says,
 * as two of its 16 dithered.
 *
 * A rotatesprite comes worked out on the TT as far as where its tile
 * lands on the screen (MD_RT_*), so it lands where the TT's own would.
 * Here each of the view's pixels takes the texel under the middle of the
 * four screen pixels it stands for: the affine map turned round, stepped
 * across and down.
 */

#include "r_planes.h"

#include <string.h>

#include "duke_md_protocol.h"
#include "r_build.h"

/* a nibble's bits, bit b to bit 8 b: four pixels' bit of a plane, to the
   bottom of four bytes */
static uint32_t s_spread[16];
/* a nibble's bits each twice: bit b to bits 2 b and 2 b + 1 */
static uint8_t s_twice[16];

/* PALETTE's dither (r_palette): each colour's two pens, a in the low
   nibble and b in the next, and 16 - k above them, the thresholds below
   which a shows */
static uint16_t s_mix[256];

void r_planes_init(void) {
  unsigned n, b;
  for (n = 0; n < 256; n++) s_mix[n] = (uint16_t)((16u << 8) | (n & 15u));
  for (n = 0; n < 16; n++) {
    uint32_t s = 0;
    uint8_t t = 0;
    for (b = 0; b < 4; b++)
      if (n & (1u << b)) {
        s |= 1u << (8 * b);
        t |= (uint8_t)(3u << (2 * b));
      }
    s_spread[n] = s;
    s_twice[n] = t;
  }
}

static inline int32_t rd32(const uint16_t *w) { return (int32_t)md_get32(w); }

/* the shade's row of a palookup, as getpalookup(0, shade) */
static const uint8_t *shade_row(int pal, int shade) {
  const uint8_t *p = PALOOKUP(pal);
  if (!p) p = PALOOKUP(0);
  if (!p) return NULL;
  if (shade < 0) shade = 0;
  if (shade > numpalookups - 1) shade = numpalookups - 1;
  return p + ((uint32_t)shade << 8);
}

static inline int64_t div64(int64_t n, int64_t d) { return n / d; }

bool r_rotate(const r_canvas_t *cv, const uint16_t *rt,
              const r_viewtile_t *vt) {
  const unsigned stat = rt[MD_RT_STAT];
  int32_t x0 = rd32(rt + MD_RT_X0), y0 = rd32(rt + MD_RT_Y0);
  int64_t ux = rd32(rt + MD_RT_UX), uy = rd32(rt + MD_RT_UY);
  int64_t vx = rd32(rt + MD_RT_VX), vy = rd32(rt + MD_RT_VY);
  const uint8_t *data, *pal;
  int32_t tw, th, stride, half = 0;
  int32_t cx1, cy1, cx2, cy2, i0, i1, j0, j1, i, j;
  int64_t det, minx, maxx, miny, maxy, cx[4], cy[4];
  int32_t du_i, dv_i, du_j, dv_j, u_row, v_row;

  if (stat & MD_RTF_VIEWTILE) {
    /* the tilted view, drawn smaller than the TT's tile if it must be:
       the steps for the TT's texels made the steps for these */
    if (!vt || !vt->data || vt->w < 1 || vt->h < 1) return false;
    data = vt->data;
    tw = vt->w;
    th = vt->h;
    stride = th;
    ux = ux * vt->ttw / tw;
    uy = uy * vt->ttw / tw;
    vx = vx * vt->tth / th;
    vy = vy * vt->tth / th;
  } else {
    const int pic = rt[MD_RT_PIC];
    if (pic < 0 || pic >= r_numtiles) return false;
    tw = tiles[pic].dim.width;
    th = tiles[pic].dim.height;
    if (tw <= 0 || th <= 0) return false;
    data = TILEDATA(pic);
    if (!data) return false;
    half = r_tilehalf(pic);
    stride = half ? (th + 1) >> 1 : th;
  }
  pal = shade_row((int)(rt[MD_RT_SHADE] >> 8),
                  (int)(int8_t)(rt[MD_RT_SHADE] & 0xFFu));
  if (!pal) return false;

  det = ux * vy - vx * uy;
  if (det == 0) return false;

  /* the box its corners make, on the screen, in its clip and the view */
  cx[0] = x0;
  cy[0] = y0;
  cx[1] = x0 + ux * tw;
  cy[1] = y0 + uy * tw;
  cx[2] = x0 + vx * th;
  cy[2] = y0 + vy * th;
  cx[3] = cx[1] + vx * th;
  cy[3] = cy[1] + vy * th;
  minx = maxx = cx[0];
  miny = maxy = cy[0];
  for (i = 1; i < 4; i++) {
    if (cx[i] < minx) minx = cx[i];
    if (cx[i] > maxx) maxx = cx[i];
    if (cy[i] < miny) miny = cy[i];
    if (cy[i] > maxy) maxy = cy[i];
  }
  cx1 = (int16_t)rt[MD_RT_CX1];
  cy1 = (int16_t)rt[MD_RT_CY1];
  cx2 = (int16_t)rt[MD_RT_CX2];
  cy2 = (int16_t)rt[MD_RT_CY2];
  if (cx1 < cv->sx1) cx1 = cv->sx1;
  if (cy1 < cv->sy1) cy1 = cv->sy1;
  if (cx2 > cv->sx2) cx2 = cv->sx2;
  if (cy2 > cv->sy2) cy2 = cv->sy2;
  if ((int64_t)cx1 < (minx >> 16)) cx1 = (int32_t)(minx >> 16);
  if ((int64_t)cy1 < (miny >> 16)) cy1 = (int32_t)(miny >> 16);
  if ((int64_t)cx2 > (maxx >> 16)) cx2 = (int32_t)(maxx >> 16);
  if ((int64_t)cy2 > (maxy >> 16)) cy2 = (int32_t)(maxy >> 16);
  if (cx1 > cx2 || cy1 > cy2) return true;
  /* the view's pixels whose first screen pixel is in it */
  i0 = (cx1 - cv->sx1 + 1) >> 1;
  i1 = (cx2 - cv->sx1) >> 1;
  j0 = (cy1 - cv->sy1 + 1) >> 1;
  j1 = (cy2 - cv->sy1) >> 1;
  if (i1 >= cv->w) i1 = cv->w - 1;
  if (j1 >= cv->h) j1 = cv->h - 1;
  if (i0 > i1 || j0 > j1) return true;

  /* (u, v) under the middle of pixel (i0, j0)'s four, 16.16, and its steps
     a pixel across (two of the screen's) and a row down */
  {
    const int64_t dx = ((int64_t)(cv->sx1 + 2 * i0 + 1) << 16) - x0;
    const int64_t dy = ((int64_t)(cv->sy1 + 2 * j0 + 1) << 16) - y0;
    u_row = (int32_t)div64((vy * dx - vx * dy) * 65536, det);
    v_row = (int32_t)div64((ux * dy - uy * dx) * 65536, det);
    const int64_t two = (int64_t)1 << 33; /* two screen pixels, 16.16 x 16.16 */
    du_i = (int32_t)div64(vy * two, det);
    dv_i = (int32_t)div64(-uy * two, det);
    du_j = (int32_t)div64(-vx * two, det);
    dv_j = (int32_t)div64(ux * two, det);
  }

  for (j = j0; j <= j1; j++, u_row += du_j, v_row += dv_j) {
    uint8_t *d = cv->buf + j * cv->pitch + i0;
    int32_t u = u_row, v = v_row;
    for (i = i0; i <= i1; i++, d++, u += du_i, v += dv_i) {
      int32_t tu = u >> 16, tv = v >> 16;
      uint8_t c;
      if ((uint32_t)tu >= (uint32_t)tw || (uint32_t)tv >= (uint32_t)th)
        continue;
      if (stat & 4) tv = th - 1 - tv;
      if (half) {
        tu >>= 1;
        tv >>= 1;
      }
      c = data[tu * stride + tv];
      if (c == 255 && !(stat & 64)) continue;
      c = pal[c];
      if (stat & 1) {
        if (!transluc) continue;
        c = (stat & 32) ? transluc[((uint32_t)c << 8) | *d]
                        : transluc[((uint32_t)*d << 8) | c];
      }
      *d = c;
    }
  }
  return true;
}

void r_planes(const uint8_t *src, int32_t pitch, int32_t w, int32_t h,
              uint8_t *dst) {
  const int32_t groups = w >> 3;
  uint8_t row[MD_VIEW_MAX_W];
  uint16_t *d = (uint16_t *)(void *)dst;
  int32_t y, g, k;

  for (y = 0; y < h; y++) {
    const uint8_t *s = row;
    /* the row first, as the planes it makes may lie over it */
    memcpy(row, src + y * pitch, (size_t)groups * 8u);
    for (g = 0; g < groups; g++, s += 8, d += 8) {
      uint32_t lo = 0, hi = 0;
      for (k = 0; k < 8; k++) {
        lo = (lo << 1) | s_spread[s[k] & 15u];
        hi = (hi << 1) | s_spread[s[k] >> 4];
      }
      for (k = 0; k < 4; k++) {
        const uint32_t a = (lo >> (8 * k)) & 0xFFu, b = (hi >> (8 * k)) & 0xFFu;
        d[k] = (uint16_t)((s_twice[a >> 4] << 8) | s_twice[a & 15u]);
        d[k + 4] = (uint16_t)((s_twice[b >> 4] << 8) | s_twice[b & 15u]);
      }
    }
  }
}

void r_palette(const uint16_t *words) {
  unsigned c;
  for (c = 0; c < 256; c++) {
    const unsigned w = words[c], k = (w & 0xFFu) > 16 ? 16 : (w & 0xFFu);
    const unsigned a = (w >> 12) & 15u, b = (w >> 8) & 15u;
    s_mix[c] = (uint16_t)(((16u - k) << 8) | (b << 4) | a);
  }
}

void r_planes4(const uint8_t *src, int32_t pitch, int32_t w, int32_t h,
               uint8_t *dst, uint16_t *colours) {
  static const uint8_t bayer[4][4] = MD_BAYER_ROWS;
  const int32_t groups = w >> 3;
  uint16_t *d = (uint16_t *)(void *)dst;
  int32_t y, g, k, p;

  for (k = 0; k < MD_ST_COLOUR_WORDS; k++) colours[k] = 0;
  for (y = 0; y < h; y++) {
    const uint8_t *s = src + y * pitch, *t = bayer[y & 3];
    for (g = 0; g < groups; g++, s += 8, d += 4) {
      /* a pixel's pens, the screen's two across, each plane's bit of
         them two bits of its byte of hi (the group's first eight of the
         screen's pixels) or lo (its last), the leftmost highest */
      uint32_t hi = 0, lo = 0;
      for (k = 0; k < 8; k++) {
        const unsigned m = s_mix[s[k]], lim = m >> 8;
        colours[s[k] >> 4] |= (uint16_t)(1u << (s[k] & 15u));
        const unsigned a = m & 15u, b = (m >> 4) & 15u;
        const unsigned l = t[(2 * k) & 3] < lim ? a : b;
        const unsigned r = t[(2 * k + 1) & 3] < lim ? a : b;
        const uint32_t two = (s_spread[l] << 1) | s_spread[r];
        if (k < 4)
          hi = (hi << 2) | two;
        else
          lo = (lo << 2) | two;
      }
      for (p = 0; p < 4; p++)
        d[p] = (uint16_t)((((hi >> (8 * p)) & 0xFFu) << 8) |
                          ((lo >> (8 * p)) & 0xFFu));
    }
  }
}
