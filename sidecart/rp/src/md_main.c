/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * File: md_main.c
 * Description: MD/Duke command handling, after the ROTT Accelerator's:
 *              the GRP on the card, the level's pack and the frames,
 *              published in the ROM4 status block. Platform-free, so EmuMD
 *              can run it; emul.c brings the Pico up and calls it.
 *
 * Commands arrive decoded and acknowledged by the ROM3 interrupt
 * (md_proto.c); md_main_poll() takes them in order and does the work.
 * HELLO looks for the TT's GRP on the card (md_sd.c), GRP_WRITE copies it
 * there, MAP keeps the level's sectors and walls on the card, and LEVEL,
 * in parts gathered in the window, has the level's pack made
 * (md_build.c). A frame comes in parts too, gathered in the window's
 * hole; with the last, the renderer (duke/r_main.c) draws the view into
 * the window, where the TT, which has finished copying the frame before,
 * reads it.
 */

#include "md_main.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "debug.h"
#include "hardware/sync.h"
#include "md_arena.h"
#include "md_build.h"
#include "md_pack.h"
#include "md_proto.h"
#include "md_sd.h"
#include "duke/r_main.h"
#include "duke/r_planes.h"
#include "duke_md_protocol.h"
#include "pico/stdlib.h"

#ifndef RELEASE_VERSION
#define RELEASE_VERSION "dev"
#endif

static uintptr_t s_rom_base;
static volatile uint16_t *s_status;
static uint16_t s_errors;
static uint16_t s_frames;

/* A frame's records, gathered from its parts: in the window's hole, which
 * a level's pack uses too, as it forgets any frame. */
#define FRAME_WORDS (MD_FRAME_MAX_BYTES / 2)
#if MD_HOLE_A_OFFSET + MD_FRAME_MAX_BYTES > MD_HOLE_A_END
#error "a frame doesn't fit the window's hole"
#endif
static uint16_t *s_frame;
static uint32_t s_frame_words;
static uint16_t s_frame_seq;
static unsigned s_frame_part;
static uint16_t s_last_seq; /* the last frame drawn */

/* A LEVEL's request, gathered from its parts at the window's start. */
#define LEVEL_MAX_WORDS (MD_REQUEST_BYTES / 2)
#if MD_LV_WORDS > LEVEL_MAX_WORDS
#error "a LEVEL's request doesn't fit MD_REQUEST_BYTES"
#endif
static uint32_t s_level_words;

/* ------------------------------------------------------------------ */
/* ROM4 helpers                                                         */
/* ------------------------------------------------------------------ */

static inline void status_set(unsigned word, uint16_t value) {
  s_status[word] = value;
}

static inline uint16_t sat16(uint32_t value) {
  return value > 65535u ? 65535u : (uint16_t)value;
}

static inline void status_set32(unsigned word, uint32_t value) {
  s_status[word] = (uint16_t)value;
  s_status[word + 1] = (uint16_t)(value >> 16);
}

static void add_error(uint16_t bits) {
  s_errors |= bits;
  status_set(MD_ST_ERRORS, s_errors);
}

/* The result text, stored so the TT reads it with byte reads: the cart bus
 * swaps the two bytes of each word. */
static void write_result(const char *text) {
  uint8_t *dst = (uint8_t *)(s_rom_base + MD_RESULT_OFFSET);
  size_t len = strlen(text);
  if (len > MD_RESULT_SIZE - 2) len = MD_RESULT_SIZE - 2;
  memset(dst, 0, MD_RESULT_SIZE);
  for (size_t i = 0; i < len; i++) dst[i ^ 1u] = (uint8_t)text[i];
}

static uint8_t *view(void) {
  return (uint8_t *)(s_rom_base + MD_VIEW_OFFSET);
}

uint32_t r_time_us(void) { return time_us_32(); }

static void publish_counters(void) {
  status_set(MD_ST_CMDS, (uint16_t)md_proto_cmds);
  status_set(MD_ST_CHKERRS, (uint16_t)md_proto_chkerrs);
  status_set(MD_ST_DROPS, (uint16_t)md_proto_drops);
}

static void publish_pack(uint16_t state) {
  status_set32(MD_ST_PACK_ID, md_pack_id());
  __dmb();
  status_set(MD_ST_PACK_STATE, state);
}

/* Make the view in the window the ready one: its size first, the seq
 * last, as the TT polls the seq and then reads the rest. */
static void publish_frame(uint16_t seq, unsigned w, unsigned h,
                          unsigned planes, uint32_t render_us) {
  status_set(MD_ST_VIEW_W, (uint16_t)w);
  status_set(MD_ST_VIEW_H, (uint16_t)h);
  status_set(MD_ST_VIEW_PLANES, (uint16_t)planes);
  status_set(MD_ST_RENDER_US, sat16(render_us));
  status_set(MD_ST_FRAMES, ++s_frames);
  __dmb();
  status_set(MD_ST_READY_SEQ, seq);
}

#ifdef MDFW_VERSION
/* EmuMD (emu/mdfw_app.c): each view as drawn, a byte a pixel. */
void mdfw_app_view(const uint8_t *chunky, int pitch, int w, int h);
#endif

/* ------------------------------------------------------------------ */
/* Commands                                                             */
/* ------------------------------------------------------------------ */

/* The ask word of a command the TT waits on (d5), once it has run. */
static void answer(const uint16_t *w) {
  __dmb();
  status_set(MD_ST_ANSWER, w[4]);
}

/* The pack in flash for the renderer, or forgotten if it makes no
 * sense, so that it is made again. */
static bool use_pack(void) {
  if (R_SetPack(md_pack_base())) return true;
  md_pack_forget();
  add_error(MD_ERR_PACK_BAD);
  write_result(MD_NAME ": the pack makes no sense");
  publish_pack(MD_PACK_ERROR);
  return false;
}

static void cmd_hello(const uint16_t *w, uint32_t n) {
  char text[MD_RESULT_SIZE], why[96];
  uint16_t ok = 0;
  if (md_get32(w) != MD_HELLO_MAGIC) {
    add_error(MD_ERR_BAD_CMD);
    return;
  }
  /* A new session: the old errors are history. */
  s_errors = 0;
  status_set(MD_ST_ERRORS, 0);
  /* the TT's GRP, on the card or not */
  const uint16_t err = md_sd_hello(w + 6, n - 6, &ok, why, sizeof(why));
  if (err) add_error(err);
  status_set(MD_ST_GRP_OK, ok);
  status_set(MD_ST_CAPS,
             (uint16_t)(MD_CAP_LEVEL | (md_sd_ok() ? MD_CAP_GRP_COPY : 0)));
  status_set(MD_ST_PACK_MAX_KB, (uint16_t)(md_pack_max() / 1024u));
  s_frame_part = 0;
  s_level_words = 0;
  publish_pack(md_pack_id() ? MD_PACK_READY : MD_PACK_NONE);
  snprintf(text, sizeof(text), MD_NAME " %s%s%s", RELEASE_VERSION,
           why[0] ? ": " : "", why);
  write_result(text);
  s_frame_seq = 0;
  s_last_seq = 0;
  answer(w);
  DPRINTF("HELLO: %s\n", text);
}

static void cmd_grp_write(const uint16_t *w, uint32_t n) {
  const uint32_t offset = md_get32(w), size = md_get32(w + 2),
                 len = md_get32(w + 4);
  if (len > MD_CMD_MAX_BYTES || n < 6 + (len + 1u) / 2u) {
    add_error(MD_ERR_BAD_CMD);
    return;
  }
  md_sd_copy(offset, size, 0, w + 6, len);
}

static void cmd_map(const uint16_t *w, uint32_t n) {
  md_sd_map_write(md_get32(w), md_get32(w + 2), w + 6, n - 6);
  /* the part is on the card: the TT may send the next */
  if (w[4]) status_set(MD_ST_ANSWER, w[4]);
}

/* an ST's dither, for its frames from the next */
static void cmd_palette(const uint16_t *w, uint32_t n) {
  if (n < 6 + MD_PAL_BYTES / 2) {
    add_error(MD_ERR_BAD_CMD);
    return;
  }
  r_palette(w + 6);
}

static void cmd_level(const uint16_t *w, uint32_t n) {
  uint16_t *req = (uint16_t *)md_main_window(NULL);
  const uint32_t first = md_get32(w), total = md_get32(w + 2);
  const uint32_t words = n - 6;
  if (first == 0) s_level_words = 0;
  /* a retry of a part already taken */
  if (first < s_level_words && first + words <= s_level_words) return;
  if (first != s_level_words || total > LEVEL_MAX_WORDS ||
      words > total - first) {
    add_error(MD_ERR_ORDER);
    write_result(MD_NAME ": the level's request came out of order");
    publish_pack(MD_PACK_ERROR);
    s_level_words = 0;
    return;
  }
  memcpy(req + first, w + 6, words * 2u);
  s_level_words += words;
  if (s_level_words < total) return;

  /* All of it: the TT waits for the pack while it is made. */
  status_set(MD_ST_PACK_STEP, MD_PS_LOOKING);
  status_set(MD_ST_PACK_BAR, 0);
  publish_pack(MD_PACK_MAKING);
  answer(w);
  s_frame_part = 0;
  R_SetPack(NULL); /* the arena is md_build.c's meanwhile */
  const uint16_t err = md_build_level(req, total);
  if (err) {
    add_error(err);
    R_SetPack(NULL);
    publish_pack(MD_PACK_ERROR);
  } else if (use_pack()) {
    publish_pack(MD_PACK_READY);
    DPRINTF("LEVEL %08lx: ready\n", (unsigned long)md_pack_id());
  }
}

static void render(uint16_t seq) {
  static unsigned s_vw = MD_VIEW_MAX_W, s_vh = MD_VIEW_MAX_H;
  unsigned vw = 0, vh = 0;
  unsigned planes = 0;
  r_stats_t st;
  const uint32_t t0 = time_us_32();
  if (R_RenderFrame(s_frame, s_frame_words, view(), &vw, &vh, &planes,
                    (uint8_t *)(s_rom_base + MD_SEEN_OFFSET),
                    (uint8_t *)(s_rom_base + MD_GOTPIC_OFFSET), &st)) {
    s_vw = vw;
    s_vh = vh;
  } else {
    /* still a frame, black, at the last size: the TT waits for one (a
       byte a pixel, which a TT that wanted planes doesn't copy) */
    add_error(MD_ERR_BAD_CMD);
    planes = 0;
    vw = s_vw;
    vh = s_vh;
    for (unsigned y = 0; y < vh; y++)
      memset(view() + y * MD_VIEW_PITCH, 0, vw);
    memset((uint8_t *)(s_rom_base + MD_SEEN_OFFSET), 0, MD_SEEN_BYTES);
    memset((uint8_t *)(s_rom_base + MD_GOTPIC_OFFSET), 0, MD_GOTPIC_BYTES);
  }
#ifdef MDFW_VERSION
  if (!planes) mdfw_app_view(view(), MD_VIEW_PITCH, (int)vw, (int)vh);
#endif
  const uint32_t t1 = time_us_32();
  status_set(MD_ST_ROOMS_US, sat16(st.rooms_us));
  status_set(MD_ST_SECTORS, st.sectors);
  status_set(MD_ST_SPRITES, st.sprites);
  status_set(MD_ST_OVERLAY, st.overlay);
  status_set(MD_ST_MISSING, st.missing);
  status_set(MD_ST_OVERFLOWS, st.overflows);
  status_set(MD_ST_ROTATES, st.rotates);
  for (unsigned i = 0; i < MD_ST_COLOUR_WORDS; i++)
    status_set(MD_ST_COLOURS + i, st.colours[i]);
  publish_frame(seq, vw, vh, planes, t1 - t0);
#if defined(_DEBUG) && (_DEBUG != 0)
  if ((s_frames & 63u) == 0) {
    DPRINTF("frame %u: render %lu us (rooms %lu), sectors %u sprites %u/%u "
            "overlay %u missing %u ovf %x\n",
            s_frames, (unsigned long)(t1 - t0), (unsigned long)st.rooms_us,
            st.sectors, st.sprites, st.sent, st.overlay, st.missing,
            st.overflows);
  }
#endif
}

static void cmd_frame(const uint16_t *w, uint32_t n) {
  const uint16_t seq = (uint16_t)md_get32(w);
  const uint32_t d4 = md_get32(w + 2);
  const unsigned part = (d4 >> 8) & 0xFFu, parts = d4 & 0xFFu;
  if (md_get32(w + 4) != md_pack_id() || !md_pack_id()) {
    add_error(MD_ERR_NO_PACK);
    return;
  }
  /* A retry of a part already taken, or of a frame already drawn. */
  if (seq == s_last_seq ||
      (seq == s_frame_seq && s_frame_part && part + 1u == s_frame_part)) {
    return;
  }
  if (part == 0) {
    s_frame_words = 0;
    s_frame_seq = seq;
    s_frame_part = 0;
  } else if (seq != s_frame_seq || part != s_frame_part) {
    add_error(MD_ERR_FRAME);
    s_frame_part = 0;
    return;
  }
  const uint32_t words = n - 6;
  if (s_frame_words + words > FRAME_WORDS) {
    add_error(MD_ERR_FRAME);
    s_frame_part = 0;
    return;
  }
  memcpy(s_frame + s_frame_words, w + 6, words * 2u);
  s_frame_words += words;
  s_frame_part = part + 1;
  if (s_frame_part >= parts) {
    s_frame_part = 0;
    s_last_seq = seq;
    render(seq);
  }
}

static void dispatch(const md_cmd_t *c) {
  const uint16_t *w = md_cmd_words(c);
  const uint32_t n = md_cmd_word_count(c);

  /* every command starts with d3 to d5, a long each */
  if (n < 6) {
    add_error(MD_ERR_BAD_CMD);
    return;
  }
  switch (c->command_id) {
    case MD_CMD_HELLO:
      cmd_hello(w, n);
      break;
    case MD_CMD_GRP_WRITE:
      cmd_grp_write(w, n);
      break;
    case MD_CMD_MAP:
      cmd_map(w, n);
      break;
    case MD_CMD_LEVEL:
      cmd_level(w, n);
      break;
    case MD_CMD_FRAME:
      cmd_frame(w, n);
      break;
    case MD_CMD_PALETTE:
      cmd_palette(w, n);
      break;
    default:
      add_error(MD_ERR_BAD_CMD);
      break;
  }
}

/* ------------------------------------------------------------------ */

void md_main_init(uintptr_t rom_base, bool sd_ok) {
  s_rom_base = rom_base;
  s_status = (volatile uint16_t *)(s_rom_base + MD_STATUS_OFFSET);
  s_frame = (uint16_t *)(s_rom_base + MD_HOLE_A_OFFSET);
  md_sd_init(sd_ok);

  status_set(MD_ST_MAGIC, MD_STATUS_MAGIC);
  status_set(MD_ST_PROTO, MD_PROTOCOL_VERSION);
  write_result(MD_NAME " " RELEASE_VERSION);
  md_pack_init();
  R_Init();
  if (md_pack_id() && !R_SetPack(md_pack_base())) md_pack_forget();
  status_set(MD_ST_PACK_MAX_KB, (uint16_t)(md_pack_max() / 1024u));
  publish_pack(md_pack_id() ? MD_PACK_READY : MD_PACK_NONE);
}

void md_main_ready(void) {
  /* Both bytes of the ready word, so a byte read at either address sees
   * it. */
  *(volatile uint16_t *)(s_rom_base + MD_READY_OFFSET) =
      (uint16_t)((MD_READY_MAGIC << 8) | MD_READY_MAGIC);
  DPRINTF("MD/Duke %s ready\n", RELEASE_VERSION);
}

void md_main_status(unsigned word, uint16_t value) {
  status_set(word, value);
}

void md_main_status32(unsigned word, uint32_t value) {
  status_set32(word, value);
}

void md_main_result(const char *fmt, ...) {
  char text[MD_RESULT_SIZE];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof(text), fmt, ap);
  va_end(ap);
  write_result(text);
}

/* to the end of the frame's records: the hole after them is the
 * linker's (memmap_rp.ld's CART_HOLE_A) */
uint8_t *md_main_window(uint32_t *size) {
  if (size) *size = MD_HOLE_A_OFFSET + MD_FRAME_MAX_BYTES - MD_VIEW_OFFSET;
  return (uint8_t *)(s_rom_base + MD_VIEW_OFFSET);
}

bool md_main_poll(void) {
  publish_counters(); /* checksum errors happen without a command */
  md_cmd_t *c = md_proto_peek();
  if (!c) return false;
  dispatch(c);
  md_proto_pop();
  return true;
}
