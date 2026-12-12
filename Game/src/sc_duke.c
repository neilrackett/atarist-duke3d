/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Duke Nukem 3D with a SidecarT running the Duke3D Accelerator: the
 * cartridge's RP2040 draws the 3D view at half the width (its renderer is
 * the engine's, sidecart/rp/src/duke), the Atari runs the game and draws
 * the rest. The transport and its lessons are ataritt-quake's (after
 * atarist-rott): commands retried with a fresh token, waits of about a
 * quarter of a second, a 68030's data cache off while the cartridge is
 * read, and the Atari's own drawing, for good, once the cartridge stops
 * answering.
 *
 * - At the start (sc_start), HELLO names the GRP, and the cartridge looks
 *   for its copy on the SD card. If it hasn't it, the GRP is copied there,
 *   the percentage on the console.
 * - Each level (sc_level): MAP sends its sectors and walls, which go to the
 *   card, then LEVEL the tiles it wants. The cartridge makes the level's
 *   pack in its flash (or finds one it made before), while the Atari
 *   waits.
 * - Each frame (sc_frame): the view, the sectors and walls that changed
 *   since they were last sent, and the sprites, after animatesprites, in
 *   the sectors the cartridge drew last frame and their neighbours. It
 *   draws while the Atari runs the next frame, then the Atari copies the
 *   view onto the screen, each pixel twice across, before it sends the
 *   next. The cartridge's sectors drawn and tiles used come back with the
 *   view, for the automap and for the game's gotpic.
 *
 * The game runs in user mode, so each touch of the cartridge is through
 * Supexec.
 */

#ifdef SIDECART

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <mint/osbind.h>

#include "duke3d.h"
#include "engine.h"
#include "display.h"
#include "tiles.h"
#include "halfview.h"
#include "stdl_bench.h"
#include "sc_duke.h"
#include "duke_md_protocol.h"
#include "console.h"
#include "names.h"
#include "stdl/stdl_video.h"
#include <SDL2/SDL_stdl_c2p.h>

typedef char sc_sector_is_40[sizeof(sectortype) == MD_SECTOR_WORDS * 2 ? 1 : -1];
typedef char sc_wall_is_32[sizeof(walltype) == MD_WALL_WORDS * 2 ? 1 : -1];
typedef char sc_sprite_is_44[sizeof(spritetype) == MD_SPRITE_WORDS * 2 ? 1 : -1];
typedef char sc_gotpic_fits[sizeof(gotpic) <= MD_GOTPIC_BYTES ? 1 : -1];
typedef char sc_gotpic_longs[sizeof(gotpic) % 4 == 0 &&
                             MD_GOTPIC_OFFSET % 4 == 0 ? 1 : -1];

/* sc_cart.S */
int sc_write(long cmd, const void *buf, long bytes, long d3, long d4, long d5);
void sc_copy_double(const void *src, void *dst, long rows, long words,
                    long srcskip, long dstskip, const unsigned short *dbl);
void sc_copy_double030(const void *src, void *dst, long rows, long words,
                       long srcskip, long dstskip, const unsigned short *dbl);
void sc_copy_planes(const void *src, void *dst, long rows, long bytes,
                    long lines);
void sc_copy_planes4(const void *src, void *dst, long rows, long bytes,
                     long lines);
/* an ST's small drawing over the view, draw_small's and merge4's */
void sc_draw_tile(const void *src, long h, void *dst, long pitch, long cols,
                  long rows, const unsigned char *pal);
uint16_t *sc_merge4(const void *src, void *dst, uint32_t groups,
                    const uint32_t *spread, uint16_t *keep,
                    const void *base);
void sc_replay4(const uint16_t *keep, long n, void *base);
/* an ST's: the first of n walls whose hash is not its sh's (n if none) */
long sc_walls_changed(const void *walls, const uint32_t *sh, long n,
                      uint32_t *h);
/* display.c: planes presents that copied none of the rest */
extern unsigned long sc_copies_left;
unsigned long sc_cacr_swap(unsigned long keep, unsigned long set);
void sc_cacr_put(unsigned long value);

/* the token wait's passes: about a second for the first contact, a quarter
 * after (ROTT's, for a 68030) */
#define TIMEOUT_DETECT	(0x00040000L << 2)
#define TIMEOUT_NORMAL	(0x0000C000L << 2)
#define RETRIES		3

long sc_timeout = TIMEOUT_DETECT;
unsigned long sc_token_salt;

int sc_disabled;
int sc_sync;
int sc_chunky;

/* engine.c's */
extern int32_t xyaspect;

#define STATUS	((volatile unsigned short *)(MD_ROM4_BASE + MD_STATUS_OFFSET))
#define ROM4B(off)	(*(volatile unsigned char *)(MD_ROM4_BASE + (off)))
#define HZ200	(*(volatile unsigned long *)0x4BA)

static int sc_present;		/* it has the GRP: it can draw */
static int sc_ready;		/* this level's pack is in its flash */
static int sc_failed;		/* it stopped answering: the Atari draws */
static int sc_cpu;		/* _CPU: 0, 10, 20, 30, ... */
static unsigned long sc_packid;
static unsigned short sc_ask;
static char sc_said[MD_RESULT_SIZE + 64];

/*
 * The cartridge
 */

#define CACR_ED	0x0100
#define CACR_CD	0x0800

static int bus_depth;
static unsigned long bus_cacr;

/* a 68030's data cache off and empty while the cartridge is read: a read
 * the cache answered would never reach it */
static void bus_begin(void)
{
	if (bus_depth++ || sc_cpu < 20)
		return;
	bus_cacr = sc_cacr_swap(~CACR_ED, CACR_CD);
}

static void bus_end(void)
{
	if (--bus_depth || sc_cpu < 20)
		return;
	sc_cacr_put(bus_cacr | CACR_CD);
}

static int command(long cmd, const void *buf, int bytes, long d3, long d4,
                   long d5)
{
	int i, rc = -1;

	bus_begin();
	for (i = 0; i < RETRIES && rc; i++)
		rc = sc_write(cmd, buf, bytes, d3, d4, d5);
	bus_end();
	return rc;
}

static unsigned long status32(int word)
{
	unsigned short lo, hi;

	do
	{
		hi = STATUS[word + 1];
		lo = STATUS[word];
	} while (hi != STATUS[word + 1]);
	return ((unsigned long)hi << 16) | lo;
}

/* a command the Atari waits on: sent with an ask word in d5, then the wait
 * until the cartridge has run it (MD_ST_ANSWER); 0, or -1 */
static int ask(long cmd, const void *buf, int bytes, long d3, long d4,
               int seconds)
{
	unsigned long t;
	int rc;

	if (!sc_ask)
		sc_ask = (unsigned short)(HZ200 * 2654435761UL >> 16) | 1;
	sc_ask += 2;
	bus_begin();
	rc = command(cmd, buf, bytes, d3, d4, sc_ask);
	if (!rc)
	{
		t = HZ200;
		while (STATUS[MD_ST_ANSWER] != sc_ask)
			if (HZ200 - t > 200UL * seconds)
			{
				rc = -1;
				break;
			}
	}
	bus_end();
	return rc;
}

static void result(char *buf, int size)
{
	int i;

	bus_begin();
	for (i = 0; i < size - 1 && i < MD_RESULT_SIZE - 1; i++)
	{
		buf[i] = ROM4B(MD_RESULT_OFFSET + i);
		if (!buf[i])
			break;
	}
	buf[i] = 0;
	bus_end();
}

/* gives up on the cartridge: the Atari draws from now on */
static void sc_fail(const char *why)
{
	if (sc_failed)
		return;
	sc_failed = 1;
	snprintf(sc_said, sizeof(sc_said), "SidecarT: %s; the Atari draws", why);
	printf("%s\n", sc_said);
}

int sc_active(void)
{
	return sc_present && sc_ready && !sc_failed;
}

int sc_draws_views(void)
{
	return sc_present && !sc_failed;
}

/*
 * Starting
 */

#define COPYBUF	16384

static unsigned short hello[MD_HELLO_WORDS];
static char grp_path[256];
static int hello_rc;		/* 1 answered, 0 no cartridge, -1 no answer */
static unsigned short hello_proto, hello_caps, hello_grpok;
static char hello_text[MD_RESULT_SIZE];

/* in supervisor mode: the CPU, from the cookie jar */
static long find_cpu(void)
{
	long *jar = *(long **)0x5A0;

	sc_cpu = 0;
	if (jar)
		for (; jar[0]; jar += 2)
			if (jar[0] == 0x5F435055L)	/* _CPU */
				sc_cpu = (int)jar[1];
	return 0;
}

/* in supervisor mode: is the Duke3D Accelerator there? */
static long sc_there(void)
{
	long there;

	bus_begin();
	there = ROM4B(MD_READY_OFFSET) == MD_READY_MAGIC &&
	        STATUS[MD_ST_MAGIC] == MD_STATUS_MAGIC;
	bus_end();
	return there;
}

/* in supervisor mode: what it says to HELLO */
static long sc_hello(void)
{
	static int settled;
	unsigned long t;

	hello_rc = 0;
	hello_text[0] = 0;
	if (!sc_there())
		return 0;
	bus_begin();
	if (!settled)
	{
		/* a freshly booted cartridge can lose the first command to the bus
		   settling (md-js, stdoom) */
		t = HZ200;
		while (HZ200 - t < 10)
			;
		settled = 1;
	}
	hello_proto = STATUS[MD_ST_PROTO];
	if (hello_proto == MD_PROTOCOL_VERSION)
	{
		sc_timeout = TIMEOUT_DETECT;
		hello_rc = ask(MD_CMD_HELLO, hello, sizeof(hello), MD_HELLO_MAGIC,
		               MD_PROTOCOL_VERSION, 10) ? -1 : 1;
		sc_timeout = TIMEOUT_NORMAL;
		hello_caps = STATUS[MD_ST_CAPS];
		hello_grpok = STATUS[MD_ST_GRP_OK];
	}
	else
		hello_rc = 1;
	result(hello_text, sizeof(hello_text));
	bus_end();
	return 0;
}

static long sc_hello_text(void)
{
	result(hello_text, sizeof(hello_text));
	return 0;
}

/* the GRP, into HELLO's buffer: its files, size and its directory's sum */
static int find_grp(const char *path, uint8_t *buf)
{
	FILE *f;
	long size, at, n, left;
	unsigned files;
	md_sum_t s = {0, 0};
	const char *name;

	f = fopen(path, "rb");
	if (f == NULL)
		return 0;
	fseek(f, 0, SEEK_END);
	size = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (fread(buf, 1, 16, f) != 16 || memcmp(buf, "KenSilverman", 12))
	{
		fclose(f);
		return 0;
	}
	files = md_le32(buf + 12);
	if (files == 0 || files > 65535 || 16 + files * 16L > size)
	{
		fclose(f);
		return 0;
	}
	for (at = 16, left = files * 16L; left; left -= n, at += n)
	{
		n = left < COPYBUF ? left : COPYBUF;
		if ((long)fread(buf, 1, n, f) != n)
		{
			fclose(f);
			return 0;
		}
		md_sum(&s, buf, (unsigned)n);
	}
	fclose(f);
	memset(hello, 0, sizeof(hello));
	hello[MD_HELLO_FILES] = (unsigned short)files;
	md_put32(hello + MD_HELLO_SIZE, (uint32_t)size);
	md_put32(hello + MD_HELLO_DIRSUM, md_sum_value(&s));
	/* the card's name, as the 68000 stores bytes: high first */
	name = strrchr(path, '\\');
	if (name == NULL)
		name = strrchr(path, '/');
	name = name ? name + 1 : path;
	strncpy((char *)(hello + MD_HELLO_NAME), "DUKE3D.GRP",
	        MD_HELLO_NAME_WORDS * 2 - 1);
	(void)name;
	return 1;
}

/* GRP_WRITE's chunk, for copy_chunk */
static const uint8_t *cp_buf;
static long cp_at, cp_len, cp_size;
static unsigned short cp_state;
static unsigned long cp_now;

#define CP_STOPPED	1	/* the copy stopped: the result says why */
#define CP_SILENT	2	/* the cartridge stopped answering */

/* in supervisor mode: waits until the card has the GRP to MD_COPY_AHEAD
 * chunks before cp_at, then sends cp_len bytes of it at cp_at; with cp_len
 * 0, waits for the end of the copy. 0, or CP_*. */
static long copy_chunk(void)
{
	unsigned long done, last = 0, t;
	long need, rc = 0;

	need = cp_len ? cp_at - MD_COPY_AHEAD * MD_CMD_MAX_BYTES : cp_size + 1;
	bus_begin();
	t = HZ200;
	for (;;)
	{
		cp_state = STATUS[MD_ST_COPY_STATE];
		done = status32(MD_ST_COPY_DONE);
		if (cp_state == MD_CS_ERROR)
		{
			rc = CP_STOPPED;
			break;
		}
		if (cp_state == MD_CS_DONE || (long)done >= need)
			break;
		if (done != last)
		{
			last = done;
			t = HZ200;
		}
		else if (HZ200 - t > 30 * 200)
		{
			rc = CP_SILENT;
			break;
		}
	}
	if (!rc && cp_len && command(MD_CMD_GRP_WRITE, cp_buf, cp_len, cp_at,
	                             cp_size, cp_len))
		rc = CP_SILENT;
	cp_now = HZ200;
	bus_end();
	return rc;
}

/* the GRP to the card, the percentage on the console: 1 once it is there */
static int copy_grp(uint8_t *buf)
{
	unsigned long t0 = 0;
	long offset, got, k, rc = 0;
	int percent, shown = -1;
	FILE *f = fopen(grp_path, "rb");

	if (f == NULL)
	{
		printf("Can't open %s\n", grp_path);
		return 0;
	}
	while (Cconis())
		Cnecin();
	cp_size = md_get32(hello + MD_HELLO_SIZE);
	for (offset = 0; offset < cp_size && !rc; offset += got)
	{
		got = cp_size - offset < COPYBUF ? cp_size - offset : COPYBUF;
		if ((long)fread(buf, 1, got, f) != got)
		{
			printf("\nCan't read %s\n", grp_path);
			fclose(f);
			return 0;
		}
		for (k = 0; k < got && !rc; k += MD_CMD_MAX_BYTES)
		{
			cp_buf = buf + k;
			cp_at = offset + k;
			cp_len = got - k < MD_CMD_MAX_BYTES ? got - k : MD_CMD_MAX_BYTES;
			rc = Supexec(copy_chunk);
			if (!t0)
				t0 = cp_now;
		}
		percent = (int)(((offset + got) >> 10) * 100 / ((cp_size >> 10) + 1));
		if (percent != shown && !rc)
		{
			printf("\rCopying DUKE3D.GRP to your SD card (Esc to cancel): %i%%",
			       percent);
			fflush(stdout);
			shown = percent;
		}
		if (Cconis() && (Cnecin() & 0xFF) == 27)
		{
			printf("\nCancelled\n");
			fclose(f);
			return 0;
		}
	}
	fclose(f);
	if (!rc)
	{
		cp_len = 0;	/* the last chunks written, and the copy checked */
		rc = Supexec(copy_chunk);
	}
	if (!rc && cp_state == MD_CS_DONE)
	{
		printf("\rCopied DUKE3D.GRP to your SD card in %lu s%20s\n",
		       (cp_now - t0 + 100) / 200, "");
		return 1;
	}
	if (rc == CP_SILENT)
		printf("\nThe Duke3D Accelerator stopped answering\n");
	else
	{
		Supexec(sc_hello_text);
		printf("\n%s\n", hello_text);
	}
	return 0;
}

void sc_start(const char *grppath)
{
	uint8_t *buf;

	if (sc_disabled)
	{
		strcpy(sc_said, "SidecarT: not looked for (+nosidecart)");
		return;
	}
	Supexec(find_cpu);
	if (sc_cpu >= 40)
	{
		/* a 68040's or 68060's data cache wants pushing, not turning off */
		strcpy(sc_said, "SidecarT: not looked for on a 68040 or 68060");
		return;
	}
	if (!Supexec(sc_there))
	{
		strcpy(sc_said, "SidecarT: none");
		return;
	}
	strncpy(grp_path, grppath, sizeof(grp_path) - 1);
	buf = malloc(COPYBUF);
	if (buf == NULL)
	{
		strcpy(sc_said, "SidecarT: not looked for: no memory");
		return;
	}
	if (!find_grp(grp_path, buf))
	{
		snprintf(sc_said, sizeof(sc_said), "SidecarT: can't read %s",
		         grp_path);
		free(buf);
		return;
	}
	Supexec(sc_hello);
	if (!hello_rc)
		strcpy(sc_said, "SidecarT: none");
	else if (hello_rc < 0)
		strcpy(sc_said, "SidecarT: no answer to HELLO");
	else if (hello_proto != MD_PROTOCOL_VERSION ||
	         !(hello_caps & MD_CAP_LEVEL))
		snprintf(sc_said, sizeof(sc_said),
		         "SidecarT: %s speaks protocol %i, not %i", hello_text,
		         hello_proto, MD_PROTOCOL_VERSION);
	else
	{
		if (!hello_grpok)
		{
			printf("%s\n", hello_text);
			if ((hello_caps & MD_CAP_GRP_COPY) && copy_grp(buf))
				Supexec(sc_hello);	/* the card looked at again */
			else
				Supexec(sc_hello);	/* a copy cut short goes */
		}
		if (hello_rc == 1 && hello_grpok)
		{
			snprintf(sc_said, sizeof(sc_said), "SidecarT: %s draws the view",
			         hello_text);
			sc_present = 1;
		}
		else if (hello_rc == 1)
			snprintf(sc_said, sizeof(sc_said),
			         "SidecarT: %s; the Atari draws the view", hello_text);
		else
			strcpy(sc_said, "SidecarT: no answer to HELLO");
	}
	free(buf);
	printf("%s\n", sc_said);
}

/*
 * The level
 */

/* this frame's records, or at a level's start, LEVEL's request */
static uint16_t rec[MD_FRAME_MAX_BYTES / 2];
static int recn;

/* the sectors and walls as last sent */
/* the sectors and walls as last sent, a hash each: a copy of the walls
   would want 256K, which an ST's build has not to spare */
static uint32_t sh_sector[MAXSECTORS];
static uint32_t sh_wall[MAXWALLS];

static inline uint32_t hash_words(const void *p, int longs)
{
	const uint32_t *l = p;
	uint32_t h = 0x9E3779B9UL;

#ifdef M68K_020
	while (longs--)
		h = ((h << 5) | (h >> 27)) ^ (*l++ * 0x01000193UL);
#else
	/* a 68000 multiplies 32 bits in a call (about 230 cycles), eight a
	   wall, and gcc rotates by 5 as a ror by 27 from a register: a rol by
	   5 and the word added, four at a time, sees any one word changed as
	   well, and small changes to two words each at its own bits.
	   sc_walls_changed (sc_cart.S) hashes walls the same way */
#define HASH_STEP() \
	do { \
		__asm__("rol.l #5,%0" : "+d"(h)); \
		h += *l++; \
	} while (0)
	for (; longs >= 4; longs -= 4)
	{
		HASH_STEP();
		HASH_STEP();
		HASH_STEP();
		HASH_STEP();
	}
	while (longs--)
		HASH_STEP();
#undef HASH_STEP
#endif
	return h;
}

#define SECTOR_HASH(s)	hash_words(&sector[s], sizeof(sectortype) / 4)
#define WALL_HASH(w)	hash_words(&wall[w], sizeof(walltype) / 4)
static int sweep_sector, sweep_wall;

/* the last frame's sectors drawn, from the cartridge */
static uint8_t sc_seen[MD_SEEN_BYTES];

/* the frame the cartridge is drawing */
static unsigned short sc_seq, sc_inflight;
static uint8_t *if_dst;
static int32_t if_pitch, if_w, if_h;
static int if_twice;
static int if_planes;		/* it is planes, for this window: */
static int32_t if_x1, if_y1, if_x2, if_y2;

/* a planes frame (sc_planes_frame): its window on the screen, then its
   records being made from sc_frame to the present */
static int pl_on, pl_tilt;
int sc_pl_open;	/* sc_duke.h */
#define pl_open sc_pl_open
static int32_t pl_x1, pl_y1, pl_x2, pl_y2;

/* the stats: frames, the wait for the cartridge (in HZ200 ticks), its
   drawing time, the words sent, the most sprites */
static unsigned long st_frames, st_wait, st_render, st_words, st_sprites;
static unsigned short st_ovf;
/* and of those as planes, the rotatesprites sent, the most in a frame and
   those there was no room for */
static unsigned long st_planes, st_rotates, st_rtmost, st_rtlost;
/* and the planes frames tilted, and the small rotatesprites the TT drew */
static unsigned long st_tilts;
unsigned long sc_st_small;	/* sc_duke.h */
#define st_small sc_st_small
/* and the time (stdl_bench_now's ticks) of the planes' copy, the marking
   and the merging */
static unsigned long st_tearly, st_tunpack, st_trepack;
static unsigned long pl_rotates;

static long lv_words;
static uint16_t lv_part[MD_CMD_MAX_BYTES / 2];

/* the map's words, the sectors then the walls, as MAP sends them */
static void map_words(uint16_t *dst, long first, long n)
{
	const long sw = numsectors * (long)MD_SECTOR_WORDS;
	long k;

	for (k = 0; k < n; k++, first++)
		dst[k] = first < sw ? ((const uint16_t *)sector)[first]
		                    : ((const uint16_t *)wall)[first - sw];
}
static int lv_state;

#define SET_BIT(b, i)	((b)[(i) >> 4] |= (uint16_t)(1u << ((i) & 15)))

/* in supervisor mode: MAP, a part at a time, each answered once on the
   card; then LEVEL, and the wait while the pack is made. lv_state: the
   pack's MD_PACK_* at the end, or -1 for no answer. */
static long send_level(void)
{
	unsigned long t, now, last = 0;
	long first, n;
	int rc = 0, state;

	bus_begin();
	for (first = 0; first < lv_words && !rc; first += n)
	{
		n = lv_words - first;
		if (n > MD_CMD_MAX_BYTES / 2)
			n = MD_CMD_MAX_BYTES / 2;
		map_words(lv_part, first, n);
		rc = ask(MD_CMD_MAP, lv_part, n * 2, first, lv_words, 5);
	}
	for (first = 0; first < MD_LV_WORDS && !rc; first += n)
	{
		n = MD_LV_WORDS - first;
		if (n > MD_CMD_MAX_BYTES / 2)
			n = MD_CMD_MAX_BYTES / 2;
		if (first + n < MD_LV_WORDS)
			rc = command(MD_CMD_LEVEL, rec + first, n * 2, first,
			             MD_LV_WORDS, 0);
		else
			rc = ask(MD_CMD_LEVEL, rec + first, n * 2, first, MD_LV_WORDS,
			         5);
	}
	t = HZ200;
	while (!rc && (state = STATUS[MD_ST_PACK_STATE]) == MD_PACK_MAKING)
	{
		now = ((unsigned long)STATUS[MD_ST_PACK_STEP] << 16) |
		      STATUS[MD_ST_PACK_BAR];
		if (now != last)
		{
			last = now;
			t = HZ200;
		}
		else if (HZ200 - t > 60 * 200)
			rc = -1;	/* a minute without a step */
	}
	lv_state = rc ? -1 : STATUS[MD_ST_PACK_STATE];
	sc_packid = status32(MD_ST_PACK_ID);
	bus_end();
	return 0;
}

/* the screen's planes, if the cartridge's can go onto it: 8 on a TT's or
   a Falcon's 256 colours, 4 on an ST's 16 (the 68000's build); else 0 */
static int planes_screen(const STDL_Surface *s)
{
	if (s == NULL)
		return 0;
	if (s->planes == 8 && (s->stride == 320 || s->stride == 640))
		return 8;
#ifndef M68K_020
	if (s->planes == 4 && s->stride == 160)
		return 4;
#endif
	return 0;
}

static int screen_planes(void)
{
	return planes_screen(STDL_GetVideoSurface());
}

/* the tiles the TT can draw over the view in play, first and last of each
   run: the weapons, the HUD of the screen sizes without the status bar,
   the text, and what the main loop draws */
static const short overlay[] = {
	ARROW, ARROW, HEALTHBOX, AMMOBOX, INVENTORYBOX, INVENTORYBOX,
	SHIELD, SHIELD, LOOGIE, LOOGIE, FIST, FIST,
	CRACKKNUCKLES, CRACKKNUCKLES + 3, BETAVERSION, BETAVERSION,
	GROWSPARK, GROWSPARK + 3, KILLSICON, CAMLIGHT,
	DEVISTATOR, SPACEMASK + 5, SHOTGUN, SHOTGUN + 16,
	SPINNINGNUKEICON, SPINNINGNUKEICON + 7,
	STARTALPHANUM, ENDALPHANUM, BIGALPHANUM, BLANK,
	MINIFONT, MINIFONT + 91
};

/* the tiles play spawns that cacheit leaves out, first and last of each
   run, with the frames the game picks itself (animatesprites): scraps,
   gibs, blood, sparks, shots and their splashes, shells, money, the
   rotating gun's turns, and the last frames that cacheit's own runs stop
   short of */
static const short spawned[] = {
	SCRAP6, SCRAP5 + 3, JIBS6, OOZ, BLOOD, FIRELASER + 4,
	BLOODPOOL, BLOODPOOL, SHOTSPARK1, RPG + 6, RAT, RAT + 4,
	SHELL, SHOTGUNSHELL + 1, TRANSPORTERSTAR, SPIT,
	TRANSPORTERBEAM, TRANSPORTERBEAM + 5, COOLEXPLOSION1, WATERSPLASH2 + 9,
	FREEZEBLAST, FREEZEBLAST, SHRINKSPARK, SHRINKSPARK + 3,
	FORCERIPPLE, FORCERIPPLE + 8, MONEY, MONEY + 2, PAPER, PAPER + 3,
	LASERLINE, LASERLINE, WATERBUBBLE, WATERBUBBLE + 1,
	FOOTPRINTS2, FOOTPRINTS4, HEADJIB1, LEGJIB1 + 3, RECON, RECON + 13,
	ROTATEGUN, ROTATEGUN + 4
};

static void want_tile(int first, int t)
{
	if (t < 0 || t >= MD_MAX_TILES)
		return;
	SET_BIT(rec + MD_LV_TILES, t);
	if (first)
		SET_BIT(rec + MD_LV_TILES + MD_LV_TILE_WORDS, t);
}

#ifndef M68K_020
/* An ST's 16, below */
static int st_mixsent;		/* the cartridge has st_mix */
static uint16_t st_cart[MD_ST_COLOUR_WORDS]; /* its last frame's colours */
static unsigned long st_makes;	/* maps made */
#endif

void sc_level(void)
{
	char text[MD_RESULT_SIZE];
	md_sum_t s = {0, 0};
	long words;
	int i, j;

	sc_ready = 0;
	sc_inflight = 0;
	pl_on = pl_open = 0;
#ifndef M68K_020
	st_mixsent = 0;		/* a cartridge started again has none */
#endif
	memset(sc_seen, 0, sizeof(sc_seen));
	if (!sc_present || sc_failed)
		return;

	/* the map as it is now, which the shadows start as */
	words = numsectors * (long)MD_SECTOR_WORDS + numwalls * (long)MD_WALL_WORDS;
	for (i = 0; i < numsectors; i++)
		sh_sector[i] = SECTOR_HASH(i);
	for (i = 0; i < numwalls; i++)
		sh_wall[i] = WALL_HASH(i);
	md_sum_words(&s, (const uint16_t *)sector,
	             numsectors * (unsigned)MD_SECTOR_WORDS);
	md_sum_words(&s, (const uint16_t *)wall, numwalls * (unsigned)MD_WALL_WORDS);
	sweep_sector = sweep_wall = 0;

	/* the request: the map's tiles first, then the rest it can show */
	memset(rec, 0, MD_LV_WORDS * 2);
	rec[MD_LV_NUMSECTORS] = numsectors;
	rec[MD_LV_NUMWALLS] = numwalls;
	md_put32(rec + MD_LV_MAPSUM, md_sum_value(&s));
	rec[MD_LV_FLAGS] = 0;
	rec[MD_LV_PARALLAX] = parallaxtype;
	rec[MD_LV_PSKYBITS] = pskybits;
	for (i = 0; i < MD_PSKY_MAX && i < MAXPSKYTILES; i++)
		rec[MD_LV_PSKYOFF + i] = pskyoff[i];
	for (i = 0; i < numwalls; i++)
	{
		want_tile(1, wall[i].picnum);
		want_tile(1, wall[i].overpicnum);
	}
	for (i = 0; i < numsectors; i++)
	{
		want_tile(1, sector[i].floorpicnum);
		want_tile(1, sector[i].ceilingpicnum);
		if (sector[i].ceilingstat & 1)
			for (j = 0; j < (1 << pskybits) && j < MAXPSKYTILES; j++)
				want_tile(1, sector[i].ceilingpicnum + pskyoff[j]);
		if (sector[i].floorstat & 1)
			for (j = 0; j < (1 << pskybits) && j < MAXPSKYTILES; j++)
				want_tile(1, sector[i].floorpicnum + pskyoff[j]);
	}
	for (i = 0; i < MAXSPRITES; i++)
		if (sprite[i].statnum < MAXSTATUS)
			want_tile(1, sprite[i].picnum);
	/* and what its sprites can show: their animations, their pieces */
	sc_mark_tiles();
	for (i = 0; i < MAXTILES && i < MD_MAX_TILES; i++)
		if (gotpic[i >> 3] & (1 << (i & 7)))
			want_tile(0, i);
	memset(gotpic, 0, sizeof(gotpic));
	/* and what play spawns, which nothing loads ahead */
	for (i = 0; i < (int)(sizeof(spawned) / sizeof(spawned[0])); i += 2)
		for (j = spawned[i]; j <= spawned[i + 1]; j++)
			want_tile(0, j);
	/* and on a screen of planes, what the TT draws over the view, which
	   the cartridge draws there (sc_rotate): the weapons, the HUD and the
	   text. Those are wanted less, so halved first: the view is drawn at
	   half the screen's size each way, so a half-size tile loses little */
	if (screen_planes() && !sc_chunky)
		for (i = 0; i < (int)(sizeof(overlay) / sizeof(overlay[0])); i += 2)
			for (j = overlay[i]; j <= overlay[i + 1]; j++)
				if (j != BOTTOMSTATUSBAR && j != FRAGBAR)
					want_tile(0, j);

	lv_words = words;
	Supexec(send_level);

	if (lv_state == MD_PACK_READY && sc_packid)
	{
		sc_ready = 1;
		Supexec(sc_hello_text);
		snprintf(sc_said, sizeof(sc_said), "SidecarT: %s", hello_text);
	}
	else if (lv_state < 0)
		sc_fail("no answer to LEVEL");
	else
	{
		/* this level drawn by the Atari; the next tried again */
		Supexec(sc_hello_text);
		snprintf(sc_said, sizeof(sc_said), "SidecarT: %s", hello_text);
	}
	printf("%s\n", sc_said);
}

/*
 * A frame
 */

static void put_rec(int type, const void *p, int n, int pre, int number)
{
	rec[recn++] = (uint16_t)((type << 8) | (n + pre));
	if (pre)
		rec[recn++] = (uint16_t)number;
	memcpy(rec + recn, p, n * 2);
	recn += n;
}

/* the sectors to look at: the last frame's drawn, then their neighbours */
static short gset[MAXSECTORS];
static uint8_t gmark[(MAXSECTORS + 7) >> 3];
static int gn;

static inline void gadd(int s)
{
	if (s < 0 || s >= numsectors || (gmark[s >> 3] & (1 << (s & 7))))
		return;
	gmark[s >> 3] |= 1 << (s & 7);
	gset[gn++] = s;
}

static void gather_sectors(short sect)
{
	int i, n, w, e;

	memset(gmark, 0, (numsectors + 7) >> 3);
	gn = 0;
	gadd(sect);
	/* a byte at a time: few of the sectors were drawn */
	for (i = 0; i < (numsectors + 7) >> 3; i++)
		if (sc_seen[i])
			for (n = 0; n < 8; n++)
				if (sc_seen[i] & (1 << n))
					gadd((i << 3) + n);
	n = gn;
	for (i = 0; i < n; i++)
	{
		w = sector[gset[i]].wallptr;
		e = w + sector[gset[i]].wallnum;
		for (; w < e; w++)
			gadd(wall[w].nextsector);
	}
}

/* the room left for records, from recn, keeping some for the sprites */
#define REC_WORDS	(MD_FRAME_MAX_BYTES / 2 - 1)
#define DIFF_WORDS	2200
#define SWEEP_SECTORS	16
#define SWEEP_WALLS	64

static void send_sector(int s)
{
	uint32_t h = SECTOR_HASH(s);

	if (h != sh_sector[s] && recn + 2 + MD_SECTOR_WORDS <= DIFF_WORDS)
	{
		put_rec(MD_REC_SECTOR, &sector[s], MD_SECTOR_WORDS, 1, s);
		sh_sector[s] = h;
	}
}

static void send_wall(int w)
{
	uint32_t h = WALL_HASH(w);

	if (h != sh_wall[w] && recn + 2 + MD_WALL_WORDS <= DIFF_WORDS)
	{
		put_rec(MD_REC_WALL, &wall[w], MD_WALL_WORDS, 1, w);
		sh_wall[w] = h;
	}
}

/* walls k to e - 1, those that changed */
static void send_walls(int k, int e)
{
#ifdef M68K_020
	for (; k < e; k++)
		send_wall(k);
#else
	/* a 68000 calls once for the run, not once a wall */
	uint32_t h;

	while ((k += sc_walls_changed(&wall[k], &sh_wall[k], e - k, &h)) < e)
	{
		if (recn + 2 + MD_WALL_WORDS <= DIFF_WORDS)
		{
			put_rec(MD_REC_WALL, &wall[k], MD_WALL_WORDS, 1, k);
			sh_wall[k] = h;
		}
		k++;
	}
#endif
}

/* words kept back from the sprites, for a planes frame's rotatesprites */
static int mk_keep;
#define RT_KEEP		(60 * (1 + MD_RT_WORDS))

static void make_frame(int32_t x, int32_t y, int32_t z, short ang,
                       int32_t horiz, short sect, int32_t smoothratio,
                       int32_t w, int32_t h)
{
	uint16_t vw[MD_VW_WORDS];
	int32_t cosang = sintable[(ang + 512) & 2047], sinang = sintable[ang & 2047];
	int i, k, s, e, n;

	recn = 0;
	memset(vw, 0, sizeof(vw));
	md_put32(vw + MD_VW_X, x);
	md_put32(vw + MD_VW_Y, y);
	md_put32(vw + MD_VW_Z, z);
	vw[MD_VW_ANG] = ang;
	md_put32(vw + MD_VW_HORIZ, horiz);
	vw[MD_VW_SECT] = sect;
	vw[MD_VW_W] = w;
	vw[MD_VW_H] = h;
	md_put32(vw + MD_VW_RANGE, viewingrange);
	md_put32(vw + MD_VW_YXASPECT, yxaspect);
	md_put32(vw + MD_VW_VIS, visibility);
	md_put32(vw + MD_VW_PARAVIS, parallaxvisibility);
	md_put32(vw + MD_VW_PARAYOFFS, parallaxyoffs);
	md_put32(vw + MD_VW_PARAYSCALE, parallaxyscale);
	md_put32(vw + MD_VW_CLOCK, totalclock);
	vw[MD_VW_FLAGS] = 0;
	vw[MD_VW_PSKYBITS] = pskybits;
	vw[MD_VW_YDIM] = ydim;
	vw[MD_VW_PARALLAX] = parallaxtype;
	rec[recn++] = (MD_REC_VIEW << 8) | MD_VW_WORDS;
	memcpy(rec + recn, vw, sizeof(vw));
	recn += MD_VW_WORDS;

	/* what changed of the sectors in sight and beside it, and a sweep of
	   the rest */
	gather_sectors(sect);
	for (i = 0; i < gn; i++)
	{
		s = gset[i];
		send_sector(s);
		send_walls(sector[s].wallptr, sector[s].wallptr + sector[s].wallnum);
	}
	for (i = 0; i < SWEEP_SECTORS && numsectors; i++)
	{
		send_sector(sweep_sector);
		if (++sweep_sector >= numsectors)
			sweep_sector = 0;
	}
	for (i = SWEEP_WALLS; i > 0 && numwalls; i -= k)
	{
		k = numwalls - sweep_wall;
		if (k > i)
			k = i;
		send_walls(sweep_wall, sweep_wall + k);
		if ((sweep_wall += k) >= numwalls)
			sweep_wall = 0;
	}

	/* the sprites, as scansector would take them, then animatesprites */
	n = (REC_WORDS - mk_keep - recn) / (1 + MD_SPRITE_WORDS);
	if (n > MD_MAX_TSPRITES)
		n = MD_MAX_TSPRITES;
	spritesortcnt = 0;
	for (i = 0; i < gn && spritesortcnt < n - 16; i++)
		for (k = headspritesect[gset[i]]; k >= 0 && spritesortcnt < n - 16;
		     k = nextspritesect[k])
		{
			spritetype *spr = &sprite[k];
			if (((spr->cstat & 0x8000) == 0 || showinvisibility) &&
			    spr->xrepeat > 0 && spr->yrepeat > 0)
			{
				int32_t xs = spr->x - x, ys = spr->y - y;
				if ((spr->cstat & 48) || xs * cosang + ys * sinang > 0)
				{
					tsprite[spritesortcnt] = *spr;
					tsprite[spritesortcnt++].owner = k;
				}
			}
		}
	animatesprites(x, y, ang, smoothratio);
	if (spritesortcnt > n)
		spritesortcnt = n;
	for (i = 0; i < spritesortcnt; i++)
		put_rec(MD_REC_SPRITE, &tsprite[i], MD_SPRITE_WORDS, 0, 0);
	if (spritesortcnt > (int)st_sprites)
		st_sprites = spritesortcnt;
	spritesortcnt = 0;
	rec[recn++] = MD_REC_END << 8;
}

static unsigned short dbl[256];
static int fr_ok;
static uint8_t *fr_dst;
static int32_t fr_pitch, fr_w, fr_h;
static int fr_twice; /* doubled across (the half view), or as it is */
static unsigned short fr_wait_seq;
/* or planes (8, or an ST's 4): fr_rows of the screen's rows, each
   fr_lines lines, from fr_dst and from fr_also if not NULL */
static int fr_planes, fr_lines;
static int32_t fr_rows;
static uint8_t *fr_also;

/* in supervisor mode, the cache on: the window's planes onto the screen */
static void copy_planes(const uint8_t *src, uint8_t *dst)
{
	/* a group, 8 of the view's pixels, is the screen's 16 */
	const long bytes = fr_w * fr_planes / 4, rows = fr_rows >> 1;
	const long line = 40L * fr_planes;

#ifndef M68K_020
	if (fr_planes == 4)
	{
		sc_copy_planes4(src, dst, rows, bytes, fr_lines);
		if (fr_rows & 1)
			sc_copy_planes4(src + rows * bytes, dst + rows * fr_lines * line,
			                1, bytes, fr_lines >> 1);
		return;
	}
#endif
	sc_copy_planes(src, dst, rows, bytes, fr_lines);
	if (fr_rows & 1)
		sc_copy_planes(src + rows * bytes, dst + rows * fr_lines * line, 1,
		               bytes, fr_lines >> 1);
}

/* in supervisor mode: this frame's records, in parts */
static long send_frame(void)
{
	int parts, part, first, n;

	if (++sc_seq == 0)
		sc_seq = 1;
	parts = (recn + MD_CMD_MAX_BYTES / 2 - 1) / (MD_CMD_MAX_BYTES / 2);
	fr_ok = 1;
	bus_begin();
	for (part = 0, first = 0; part < parts; part++, first += n)
	{
		n = recn - first;
		if (n > MD_CMD_MAX_BYTES / 2)
			n = MD_CMD_MAX_BYTES / 2;
		if (command(MD_CMD_FRAME, rec + first, n * 2, sc_seq,
		            (part << 8) | parts, sc_packid))
		{
			fr_ok = 0;
			break;
		}
	}
	bus_end();
	st_words += recn;
	return 0;
}

/* in supervisor mode: the wait for frame fr_wait_seq, then (fr_dst not
   NULL) its view onto the screen or into the tile, and its sectors drawn
   and tiles used */
static long collect_frame(void)
{
	unsigned long t;
	const uint8_t *src = (const uint8_t *)(MD_ROM4_BASE + MD_VIEW_OFFSET);
	int32_t words, y;

	fr_ok = 0;
	bus_begin();
	t = HZ200;
	while (STATUS[MD_ST_READY_SEQ] != fr_wait_seq)
		if (HZ200 - t > 400)
		{
			bus_end();
			return 0;
		}
	st_wait += HZ200 - t;
	st_render += STATUS[MD_ST_RENDER_US];
	st_ovf |= STATUS[MD_ST_OVERFLOWS];
	st_frames++;
	if (fr_dst != NULL && fr_planes)
	{
		if (STATUS[MD_ST_VIEW_PLANES] == fr_planes &&
		    STATUS[MD_ST_VIEW_W] == fr_w &&
		    STATUS[MD_ST_VIEW_H] == fr_h)
		{
			/* the data cache on for the copy, as below */
			if (sc_cpu >= 20)
				sc_cacr_put(bus_cacr | CACR_CD);
			copy_planes(src, fr_dst);
			if (fr_also != NULL)
				copy_planes(src, fr_also);
			if (sc_cpu >= 20)
				sc_cacr_swap(~CACR_ED, CACR_CD);
#ifndef M68K_020
			if (fr_planes == 4)
				for (y = 0; y < MD_ST_COLOUR_WORDS; y++)
					st_cart[y] = STATUS[MD_ST_COLOURS + y];
#endif
		}
	}
	else if (fr_dst != NULL && STATUS[MD_ST_VIEW_PLANES] == 0 &&
	         STATUS[MD_ST_VIEW_W] == fr_w && STATUS[MD_ST_VIEW_H] == fr_h)
	{
		words = fr_w >> 1;
		/* the data cache on for the copy, emptied first: each of the
		   view's words is read once, so none can be stale, and the
		   table is read from the cache. Off again for the polling. */
		if (sc_cpu >= 20)
			sc_cacr_put(bus_cacr | CACR_CD);
		if (!fr_twice)
			/* as it is: each word's bytes the other way round */
			for (y = 0; y < fr_h; y++)
			{
				const uint16_t *s =
					(const uint16_t *)(src + y * MD_VIEW_PITCH);
				uint8_t *d = fr_dst + y * fr_pitch;
				int32_t x;
				for (x = 0; x < words; x++)
				{
					const uint16_t v = s[x];
					d[2 * x] = (uint8_t)v;
					d[2 * x + 1] = (uint8_t)(v >> 8);
				}
				if (fr_w & 1)
					d[fr_w - 1] = src[y * MD_VIEW_PITCH + ((fr_w - 1) ^ 1)];
			}
		else if (((uintptr_t)fr_dst & 1) == 0 && sc_cpu >= 20)
			sc_copy_double030(src, fr_dst, fr_h, words,
			                  MD_VIEW_PITCH - words * 2,
			                  fr_pitch - words * 4, dbl);
		else if (((uintptr_t)fr_dst & 1) == 0)
			sc_copy_double(src, fr_dst, fr_h, words,
			               MD_VIEW_PITCH - words * 2, fr_pitch - words * 4,
			               dbl);
		else
			for (y = 0; y < fr_h; y++)
			{
				int32_t x;
				for (x = 0; x < words * 2; x++)
					fr_dst[y * fr_pitch + 2 * x] =
					fr_dst[y * fr_pitch + 2 * x + 1] =
						src[y * MD_VIEW_PITCH + (x ^ 1)];
			}
		if ((fr_w & 1) && fr_twice)
			for (y = 0; y < fr_h; y++)
				fr_dst[y * fr_pitch + 2 * (fr_w - 1)] =
				fr_dst[y * fr_pitch + 2 * (fr_w - 1) + 1] =
					src[y * MD_VIEW_PITCH + ((fr_w - 1) ^ 1)];
		if (sc_cpu >= 20)
			sc_cacr_swap(~CACR_ED, CACR_CD);
	}
	memcpy(sc_seen, (const void *)(MD_ROM4_BASE + MD_SEEN_OFFSET),
	       sizeof(sc_seen));
	{
		/* the tiles drawn, a long at a time: the cartridge's bytes are in
		   the 68000's order, and few are set, so most longs are only read
		   (a byte at a time, read and or'd, was 5.6 ms on a Mega STE) */
		const volatile uint32_t *r =
			(const volatile uint32_t *)(MD_ROM4_BASE + MD_GOTPIC_OFFSET);
		uint32_t *g = (uint32_t *)gotpic;
		for (y = 0; y < (int32_t)(sizeof(gotpic) / 4); y++)
		{
			const uint32_t v = r[y];
			if (v)
				g[y] |= v;
		}
	}
	fr_ok = 1;
	bus_end();
	return 0;
}

static int collect(unsigned short seq, uint8_t *dst, int32_t pitch,
                   int32_t w, int32_t h, int twice)
{
	fr_wait_seq = seq;
	fr_planes = 0;
	fr_twice = twice;
	fr_dst = dst;
	fr_pitch = pitch;
	fr_w = w;
	fr_h = h;
	Supexec(collect_frame);
	if (!fr_ok)
	{
		sc_fail("no frame from the cartridge");
		return 0;
	}
	if (automapping)
		for (w = 0; w < (numsectors + 7) >> 3; w++)
			show2dsector[w] |= sc_seen[w];
	return 1;
}

/* where the view goes: doubled across onto the screen in the half view
   (halfview.c), or as it is into the tile setviewtotile drawrooms into
   (the tilted view) */
static int view_dest(uint8_t **dst, int32_t *pitch, int32_t *w, int32_t *h,
                     int *twice)
{
	if (halfview_dest(dst, pitch, w, h))
	{
		*twice = 1;
		return 1;
	}
	if (setviewcnt == 0)
		return 0;
	*dst = frameplace + ylookup[windowy1] + windowx1;
	*pitch = ylookup[1];
	*w = windowx2 - windowx1 + 1;
	*h = windowy2 - windowy1 + 1;
	*twice = 0;
	return 1;
}

#ifndef M68K_020
static void rp_begin(void);
#endif

static int frame_planes(int32_t x, int32_t y, int32_t z, short ang,
                        int32_t horiz, short sect, int32_t smoothratio);

int sc_frame(int32_t x, int32_t y, int32_t z, short ang, int32_t horiz,
             short sect, int32_t smoothratio)
{
	uint8_t *dst;
	int32_t pitch, w, h;
	int i, twice;

	if (pl_on)
	{
		pl_on = 0;
		if (!sc_active())
			return 0;
		updatesector(x, y, &sect);
		if (sect < 0 || sect >= numsectors)
			return 0;
		return frame_planes(x, y, z, ang, horiz, sect, smoothratio);
	}
	if (!sc_active() || !view_dest(&dst, &pitch, &w, &h, &twice) ||
	    w < 2 || w > MD_VIEW_MAX_W || h < 1 || h > MD_VIEW_MAX_H)
		return 0;
	updatesector(x, y, &sect);
	if (sect < 0 || sect >= numsectors)
		return 0;
	if (dbl[1] == 0)
		for (i = 0; i < 256; i++)
			dbl[i] = (unsigned short)(i * 0x101);

	if (sc_inflight && !sc_sync && dst == if_dst && pitch == if_pitch &&
	    w == if_w && h == if_h && twice == if_twice)
	{
		/* the last frame onto the screen, then this one sent, for the
		   cartridge to draw while the Atari runs the next */
		if (!collect(sc_inflight, dst, pitch, w, h, twice))
			return 0;
		make_frame(x, y, z, ang, horiz, sect, smoothratio, w, h);
		Supexec(send_frame);
		if (!fr_ok)
		{
			sc_fail("no answer to FRAME");
			return 0;
		}
		sc_inflight = sc_seq;
	}
	else
	{
		/* the first frame, or the view moved: this one drawn and waited for */
		if (sc_inflight && !collect(sc_inflight, NULL, 0, 0, 0, 0))
			return 0;
		make_frame(x, y, z, ang, horiz, sect, smoothratio, w, h);
		Supexec(send_frame);
		if (!fr_ok)
		{
			sc_fail("no answer to FRAME");
			return 0;
		}
		sc_inflight = 0;
		if (!collect(sc_seq, dst, pitch, w, h, twice))
			return 0;
		if (!sc_sync)
		{
			/* and again, to have one in flight from now on */
			make_frame(x, y, z, ang, horiz, sect, smoothratio, w, h);
			Supexec(send_frame);
			if (!fr_ok)
			{
				sc_fail("no answer to FRAME");
				return 0;
			}
			sc_inflight = sc_seq;
		}
	}
	if_dst = dst;
	if_pitch = pitch;
	if_w = w;
	if_h = h;
	if_twice = twice;
	if_planes = 0;
	if (twice)
		halfview_filled();
	return 1;
}

/*
 * The view as the screen's planes
 *
 * The cartridge draws the view at half the window's size each way, draws
 * over it what the TT would that is large (the weapon: each of the TT's
 * rotatesprites over the view, sent as where its tile lands), and turns
 * it into the screen's 8 planes, each of its pixels a group's two
 * across; the TT copies each row to two of the screen's (four lines on a
 * TT, two on a Falcon). So the TT neither draws nor converts the view:
 * STDL's present leaves the view's box alone (display.c), and converts
 * only the rest that changed. The window must start and end on whole
 * groups, as the screen sizes with no border do.
 *
 * What is small and solid (the text, the HUD's figures) the TT draws
 * itself, at the screen's size, where the cartridge's half size would
 * leave it unreadable: into its own pixels, the groups under it filled
 * with 255 first (a tile's see-through colour, which nothing drawn
 * gives), and at the present the pixels it drew go onto the planes, by
 * STDL's conversion (SDL_stdl_c2p.h) under a mask, not its renderer's,
 * which would have the other pages owe them. What is small and
 * see-through (a quote fading, the crosshair) the cartridge draws, as it
 * needs the view under it.
 *
 * The frame is made in sc_frame, its rotatesprites added as the TT draws
 * the rest, and it goes at the present, once the last frame's planes are
 * on the page about to be shown.
 */

/* a rotatesprite of at most this many of the screen's pixels the TT
   draws itself (+scsmall=N) */
int32_t sc_small = 2400;

/* display.c: STDL's page on show, or NULL */
const uint8_t *display_shown_page(void);

/* the screen's planes this frame: 8, or an ST's 4 */
static int pl_planes = 8;

/* the planes last put on the screen, and the pages that may owe the
   view's groups from a frame STDL converted */
static int pb_on;
static int32_t pb_x1, pb_y1, pb_x2, pb_y2;
static int pl_dirty = 2;
/* an ST's: pb_x1 to pb_y2 is the game's own box on STDL's pages, which
   STDL neither converts, clears nor catches up */
static int pl_owned;

/* this frame: the groups of each of the screen's rows the TT drew small
   into, filled with 255 first, and the rows they are in */
static uint32_t pl_marked[200];
static int32_t pl_my1, pl_my2;

/* a page's row 0 of the game's screen: STDL centres it */
static uint8_t *page_origin(uint8_t *page, const STDL_Surface *scr)
{
	return page + (long)((scr->h - ydim) / 2) * scr->stride +
	       ((((scr->w - xdim) / 2) & ~15) * scr->planes >> 3);
}

int sc_planes_frame(void)
{
	int planes;

	pl_on = 0;
	if (sc_chunky || !sc_active() || !(planes = screen_planes()))
		return 0;
	if ((ps[myconnectindex].gm & (MODE_MENU | MODE_TYPE)) || ud.show_help ||
	    ud.overhead_on || ud.camerasprite >= 0 || ud.coords ||
	    CONSOLE_IsActive())
		return 0;
	if ((windowx1 & 15) || ((windowx2 + 1) & 15) || windowx1 < 0 ||
	    windowx2 >= 320 || windowx2 <= windowx1 || windowy1 < 0 ||
	    windowy2 < windowy1 || windowy2 >= 200 || xdim != 320 || ydim != 200)
		return 0;
	pl_x1 = windowx1;
	pl_y1 = windowy1;
	pl_x2 = windowx2;
	pl_y2 = windowy2;
	pl_planes = planes;
	pl_on = 1;
	return 1;
}

static int frame_planes(int32_t x, int32_t y, int32_t z, short ang,
                        int32_t horiz, short sect, int32_t smoothratio)
{
	uint16_t *vw = rec + 1;
	const int32_t w = (pl_x2 - pl_x1 + 1) >> 1, h = (pl_y2 - pl_y1 + 2) >> 1;
	int32_t tw = 0, th = 0;

	pl_tilt = setviewcnt > 0;
	if (pl_tilt)
	{
		/* setviewtotile's tile, MAXTILES - 2 (displayrooms) */
		tw = tiles[MAXTILES - 2].dim.width;
		th = tiles[MAXTILES - 2].dim.height;
		if (setviewcnt != 1 || tw < 1 || tw > 320 || th < 1 || th > 320)
			return 0;
	}
	mk_keep = RT_KEEP;
	make_frame(x, y, z, ang, horiz, sect, smoothratio, w, h);
	mk_keep = 0;
	recn--;			/* its END, put back at the present */
	vw[MD_VW_FLAGS] = MD_VWF_PLANES | (pl_tilt ? MD_VWF_TILT : 0) |
	                  (pl_planes == 4 ? MD_VWF_PLANES4 : 0);
	vw[MD_VW_SX1] = pl_x1;
	vw[MD_VW_SY1] = pl_y1;
	vw[MD_VW_SX2] = pl_x2;
	vw[MD_VW_SY2] = pl_y2;
	vw[MD_VW_TILEW] = tw;
	vw[MD_VW_TILEH] = th;
	pl_rotates = 0;
	pl_my1 = 200;
	pl_my2 = -1;
	if (pl_tilt)
		st_tilts++;
	pl_open = 1;
#ifndef M68K_020
	rp_begin();
#endif
	return 1;
}

static int collect_planes(unsigned short seq, uint8_t *dst, uint8_t *also,
                          long stride)
{
	fr_wait_seq = seq;
	fr_planes = pl_planes;
	fr_dst = dst;
	fr_also = also;
	fr_w = (pl_x2 - pl_x1 + 1) >> 1;
	fr_h = (pl_y2 - pl_y1 + 2) >> 1;
	fr_rows = pl_y2 - pl_y1 + 1;
	/* each of the screen's rows two lines of a TT's, one of a Falcon's or
	   an ST's: 40 bytes a plane */
	fr_lines = (int)(stride / (40 * pl_planes)) * 2;
	Supexec(collect_frame);
	fr_planes = 0;
	if (!fr_ok)
	{
		sc_fail("no frame from the cartridge");
		return 0;
	}
	if (automapping)
	{
		int i;
		for (i = 0; i < (numsectors + 7) >> 3; i++)
			show2dsector[i] |= sc_seen[i];
	}
	return 1;
}

/* frame seq's planes onto the page about to be shown, and onto the one
   on show while it may owe the view's groups */
static int planes_onto_page(unsigned short seq)
{
	STDL_Surface *scr = STDL_GetVideoSurface();
	const uint8_t *shown = display_shown_page();
	const long x = pl_x1 * pl_planes >> 3;
	uint8_t *dst, *also = NULL;

	dst = page_origin(scr->pixels, scr) + pl_y1 * (long)scr->stride + x;
	if (pl_dirty > 0 && !pl_owned && shown != NULL && shown != scr->pixels)
	{
		also = page_origin((uint8_t *)shown, scr) +
		       pl_y1 * (long)scr->stride + x;
		pl_dirty--;
	}
	return collect_planes(seq, dst, also, scr->stride);
}

/* the groups under the box filled with 255 for the TT to draw into,
   where they haven't been this frame */
static void mark(int32_t x1, int32_t y1, int32_t x2, int32_t y2)
{
	const uint32_t want = (uint32_t)(((2UL << (x2 >> 4)) - 1) &
	                                 ~((1UL << (x1 >> 4)) - 1));
	int32_t y, g;

	if (y1 < pl_my1)
		pl_my1 = y1;
	if (y2 > pl_my2)
		pl_my2 = y2;
	for (y = y1; y <= y2; y++)
	{
		uint32_t m = want & ~pl_marked[y];
		uint32_t *d = (uint32_t *)(frameplace + ylookup[y]);

		pl_marked[y] |= m;
		for (g = x1 >> 4, m >>= g; m; g++, m >>= 1)
			if (m & 1)
				d[g * 4] = d[g * 4 + 1] = d[g * 4 + 2] = d[g * 4 + 3] =
					0xFFFFFFFFUL;
	}
}

/* what the TT drew into the marked groups onto the page's planes, under
   the mask of its pixels not 255; none marked after */
static void merge(void)
{
	STDL_Surface *scr = STDL_GetVideoSurface();
	uint8_t *page = page_origin(scr->pixels, scr);
	const long two = scr->stride == 640 ? 320 : 0;
	static uint16_t conv[20 * 8];
	int32_t y, g, e, k, p;

	for (y = pl_my1; y <= pl_my2; y++)
	{
		uint32_t m = pl_marked[y];
		const uint8_t *row = frameplace + ylookup[y];
		uint8_t *prow = page + y * (long)scr->stride;

		pl_marked[y] = 0;
		for (g = 0; m; )
		{
			if (!(m & 1))
			{
				m >>= 1;
				g++;
				continue;
			}
			for (e = g; m & 1; m >>= 1)
				e++;
			/* the run's groups converted, then each merged */
			STDL_SDL2_ConvertBox(row + g * 16, xdim, (uint8_t *)conv, 320,
			                     e - g, 1, 0, 0);
			for (k = g; k < e; k++)
			{
				const uint8_t *c = row + k * 16;
				const uint32_t *cl = (const uint32_t *)(conv + (k - g) * 8);
				uint32_t *dl = (uint32_t *)(prow + k * 16);
				uint32_t m2, v0, v1, v2, v3;
				uint16_t mask = 0;
				for (p = 0; p < 16; p++)
					mask = (uint16_t)((mask << 1) | (c[p] != 255));
				if (!mask)
					continue;
				/* two planes a long, spelt out: gcc 13 makes the copy
				   to the second line a call to memcpy when it is a loop */
				m2 = mask * 0x10001UL;
				v0 = (dl[0] & ~m2) | (cl[0] & m2);
				v1 = (dl[1] & ~m2) | (cl[1] & m2);
				v2 = (dl[2] & ~m2) | (cl[2] & m2);
				v3 = (dl[3] & ~m2) | (cl[3] & m2);
				dl[0] = v0;
				dl[1] = v1;
				dl[2] = v2;
				dl[3] = v3;
				if (two)
				{
					uint32_t *d2 = (uint32_t *)((uint8_t *)dl + two);
					d2[0] = v0;
					d2[1] = v1;
					d2[2] = v2;
					d2[3] = v3;
				}
			}
			g = e;
		}
	}
	pl_my1 = 200;
	pl_my2 = -1;
}

/* a tile at its own size and the right way up (x0, y0 its top left, 16.16)
   into the TT's pixels, as dorotatesprite draws it: screen pixel (X, Y)
   is texel (((X << 16) + 65535 - x0) >> 16, the same for Y), columns from
   x0's and rows from y0's, in the clip */
static void draw_small(int32_t x0, int32_t y0, short picnum, int32_t w,
                       int32_t h, int8_t dashade, uint8_t dapalnum,
                       uint8_t dastat, int32_t cx1, int32_t cy1, int32_t cx2,
                       int32_t cy2)
{
	const uint8_t *tile, *pal, *col;
	int32_t X1 = x0 >> 16, X2 = (x0 + (w << 16)) >> 16, v0;
	int32_t Y1 = y0 >> 16, Y2 = (y0 + (h << 16)) >> 16;
	const int32_t pitch = ylookup[1];
	int32_t X, Y, sh = dashade;

	if (X1 < cx1) X1 = cx1;
	if (X2 > cx2 + 1) X2 = cx2 + 1;
	if (Y1 < cy1) Y1 = cy1;
	if (Y2 > cy2 + 1) Y2 = cy2 + 1;
	if (X1 >= X2 || Y1 >= Y2)
		return;
	TILE_MakeAvailable(picnum);
	setgotpic(picnum);
	tile = tiles[picnum].data;
	if (sh < 0)
		sh = 0;
	if (sh > numpalookups - 1)
		sh = numpalookups - 1;
	pal = palookup[dapalnum] + (sh << 8);
	/* screen column X + 1 is texel column u + 1, a multiply saved each */
	col = tile + (((X1 << 16) + 65535 - x0) >> 16) * h;
	v0 = ((Y1 << 16) + 65535 - y0) >> 16;
#ifndef M68K_020
	if (!(dastat & (4 | 64)))
	{
		sc_draw_tile(col + v0, h, frameplace + ylookup[Y1] + X1, pitch,
		             X2 - X1, Y2 - Y1, pal);
		return;
	}
#endif
	for (X = X1; X < X2; X++, col += h)
	{
		uint8_t *d = frameplace + ylookup[Y1] + X;
		int32_t v = v0;
		if (dastat & 4)
		{
			for (Y = Y1; Y < Y2; Y++, v++, d += pitch)
			{
				const uint8_t c = col[h - 1 - v];
				if (c != 255 || (dastat & 64))
					*d = pal[c];
			}
		}
		else
		{
			const uint8_t *cp = col + v;
			for (Y = Y1; Y < Y2; Y++, d += pitch)
			{
				const uint8_t c = *cp++;
				if (c != 255 || (dastat & 64))
					*d = pal[c];
			}
		}
	}
}

#ifndef M68K_020
/*
 * The small draws again
 *
 * Text, the quotes at the top and the like, is the same from frame to
 * frame for seconds at a time, and on a 68000 each of its characters
 * costs about a millisecond to place, draw and merge. A frame's small
 * draws at their own size (draw_small's) are kept, and what merge4 made
 * of them, each group's mask and planes: a frame whose draws are the last
 * frame's, in the same order, has those put onto its page (sc_replay4) in
 * their place. Its draws are held back while they match; at the first
 * that doesn't, or that is small but not at its own size, those held are
 * drawn and the frame goes on as it would have.
 */
typedef sc_rp_draw rp_draw;	/* sc_duke.h */

#define RP_DRAWS 96
#define RP_GROUPS 1200		/* sc_merge4's, 6 words each */
sc_rp_draw sc_rp_draws[RP_DRAWS];
int sc_rp_n;
int sc_rp_last = -1;
int sc_rp_held;
#define rp_draws sc_rp_draws
#define rp_n sc_rp_n
#define rp_last sc_rp_last
#define rp_held sc_rp_held
static int rp_lost;		/* this frame's aren't all in rp_draws */
static uint16_t rp_groups[RP_GROUPS * 6];
static long rp_ngroups;
static unsigned long rp_makes;	/* st_makes they were kept at */
static int32_t rp_was[12];	/* what else they depend on (rp_begin) */

/* a planes frame begins: its draws held back while they match the last
   frame's, if all they depend on is as it was */
static void rp_begin(void)
{
	const int32_t now[12] = {pl_x1, pl_y1, pl_x2, pl_y2, pl_tilt, xdim,
	                         ydim, xdimen, xdimenscale, yxaspect, xyaspect,
	                         setviewcnt};

	rp_held = rp_last >= 0 && !memcmp(now, rp_was, sizeof(now));
	if (!rp_held)
		rp_last = -1;
	memcpy(rp_was, now, sizeof(now));
	rp_n = 0;
	rp_lost = 0;
}

/* those held drawn after all */
static void rp_unhold(void)
{
	int i;

	rp_held = 0;
	for (i = 0; i < rp_n; i++)
	{
		const rp_draw *d = &rp_draws[i];
		mark(d->mx1, d->my1, d->mx2, d->my2);
		draw_small(d->x0, d->y0, d->picnum, tiles[d->picnum].dim.width,
		           tiles[d->picnum].dim.height, d->shade, d->pal, d->stat,
		           d->cx1, d->cy1, d->cx2, d->cy2);
	}
}

/* a small draw at its own size, not the last frame's next */
static void rp_keep(int32_t sx, int32_t sy, int32_t z, short a, short picnum,
                    int8_t shade, uint8_t pal, uint8_t stat, int32_t cx1,
                    int32_t cy1, int32_t cx2, int32_t cy2, int32_t x0,
                    int32_t y0, int32_t mx1, int32_t my1, int32_t mx2,
                    int32_t my2)
{
	rp_draw *d;

	if (rp_held)
		rp_unhold();
	if (rp_n == RP_DRAWS)
	{
		rp_lost = 1;
		return;
	}
	d = &rp_draws[rp_n++];
	d->sx = sx, d->sy = sy, d->z = z, d->a = a, d->picnum = picnum;
	d->cx1 = (int16_t)cx1, d->cy1 = (int16_t)cy1;
	d->cx2 = (int16_t)cx2, d->cy2 = (int16_t)cy2;
	d->shade = shade, d->pal = pal, d->stat = stat;
	d->x0 = x0, d->y0 = y0;
	d->mx1 = (int16_t)mx1, d->my1 = (int16_t)my1;
	d->mx2 = (int16_t)mx2, d->my2 = (int16_t)my2;
	/* a clip past 16 bits: never the same as kept */
	if (d->cx1 != cx1 || d->cy1 != cy1 || d->cx2 != cx2 || d->cy2 != cy2)
		rp_lost = 1;
}

/* a small draw not at its own size: dorotatesprite's, after any held */
static void rp_drop(void)
{
	if (rp_held)
		rp_unhold();
	rp_lost = 1;
}
#endif

/* sc_rotate's scale and mulscales: on a 68000 each a call of some 300
   cycles and a 64-bit divide, where text at its own size on a 320x200
   screen asks only the cases that give a back exactly */
static inline int32_t rt_scale320(int32_t a, int32_t d)
{
#ifndef M68K_020
	if (d == 320)
		return a;
#endif
	return scale(a, d, 320);
}

static inline int32_t rt_mul16(int32_t a, int32_t b)
{
#ifndef M68K_020
	if (b == 65536)
		return a;
#endif
	return mulscale16(a, b);
}

static inline int32_t rt_mul14(int32_t a, int32_t b)
{
#ifndef M68K_020
	if (a == 16384)
		return b;
	if (a == 0)
		return 0;
#endif
	return mulscale14(a, b);
}

/* v * n for sc_rotate's corners: a call on a 68000, where a tile at its
   own size, as text is, has each v 65536 or 0 */
static inline int32_t mul_fix(int32_t v, int32_t n)
{
#ifndef M68K_020
	if (v == 65536)
		return n << 16;
	if (v == 0)
		return 0;
#endif
	return v * n;
}

int sc_rotate(int32_t sx, int32_t sy, int32_t z, short a, short picnum,
              int8_t dashade, uint8_t dapalnum, uint8_t dastat, int32_t cx1,
              int32_t cy1, int32_t cx2, int32_t cy2)
{
	int32_t w, h, xoff, yoff, cosang, sinang, x, xv, yv, xv2, yv2, x0, y0;
	int32_t px[4], py[4], bx1, by1, bx2, by2, i;
	uint16_t *r;
	int viewtile;

	if (!pl_open)
		return 0;
#ifndef M68K_020
	const int32_t sx0 = sx, sy0 = sy, z0 = z;	/* as given, for rp_keep */

	if (sc_held(sx, sy, z, a, picnum, dashade, dapalnum, dastat, cx1, cy1,
	            cx2, cy2))
		return 1;
#endif
	viewtile = pl_tilt && picnum == MAXTILES - 2;

	/* where the tile lands, as dorotatesprite (engine.c) has it */
	w = tiles[picnum].dim.width;
	h = tiles[picnum].dim.height;
	if (dastat & 16)
		xoff = yoff = 0;
	else
	{
		xoff = (int32_t)((int8_t)((tiles[picnum].animFlags >> 8) & 255)) +
		       (w >> 1);
		yoff = (int32_t)((int8_t)((tiles[picnum].animFlags >> 16) & 255)) +
		       (h >> 1);
	}
	if (dastat & 4)
		yoff = h - yoff;
	cosang = sintable[(a + 512) & 2047];
	sinang = sintable[a & 2047];
	if (dastat & 2)
	{
		if ((dastat & 8) == 0)
		{
			x = xdimenscale;
			sx = ((cx1 + cx2 + 2) << 15) + rt_scale320(sx - (320 << 15), xdimen);
			sy = ((cy1 + cy2 + 2) << 15) + rt_mul16(sy - (200 << 15), x);
		}
		else
		{
			x = rt_scale320(yxaspect, xdim);
			sx = (xdim << 15) + 32768 + rt_scale320(sx - (320 << 15), xdim);
			sy = (ydim << 15) + 32768 + rt_mul16(sy - (200 << 15), x);
		}
		z = rt_mul16(z, x);
	}
	xv = rt_mul14(cosang, z);
	yv = rt_mul14(sinang, z);
	if ((dastat & 2) || (dastat & 8) == 0)
	{
		xv2 = rt_mul16(xv, xyaspect);
		yv2 = rt_mul16(yv, xyaspect);
	}
	else
	{
		xv2 = xv;
		yv2 = yv;
	}
	/* texel (u, v) at (x0 + u xv2 - v yv2, y0 + u yv + v xv) */
	x0 = sx - (mul_fix(xv2, xoff) - mul_fix(yv2, yoff));
	y0 = sy - (mul_fix(yv, xoff) + mul_fix(xv, yoff));

	/* its box, cut to its clip */
	px[0] = x0;
	py[0] = y0;
	px[1] = x0 + mul_fix(xv2, w);
	py[1] = y0 + mul_fix(yv, w);
	px[3] = x0 - mul_fix(yv2, h);
	py[3] = y0 + mul_fix(xv, h);
	px[2] = px[1] + px[3] - x0;
	py[2] = py[1] + py[3] - y0;
	bx1 = bx2 = px[0];
	by1 = by2 = py[0];
	for (i = 1; i < 4; i++)
	{
		if (px[i] < bx1) bx1 = px[i];
		if (px[i] > bx2) bx2 = px[i];
		if (py[i] < by1) by1 = py[i];
		if (py[i] > by2) by2 = py[i];
	}
	bx1 >>= 16;
	by1 >>= 16;
	bx2 >>= 16;
	by2 >>= 16;
	if (bx1 < cx1) bx1 = cx1;
	if (by1 < cy1) by1 = cy1;
	if (bx2 > cx2) bx2 = cx2;
	if (by2 > cy2) by2 = cy2;
	if (bx1 > bx2 || by1 > by2 || bx2 < pl_x1 || bx1 > pl_x2 ||
	    by2 < pl_y1 || by1 > pl_y2)
		return viewtile;	/* not over the view: the TT's */

	if (!viewtile && !(dastat & 1) && setviewcnt == 0 &&
	    (int32_t)(int16_t)(bx2 - bx1 + 1) * (int16_t)(by2 - by1 + 1) <=
	    sc_small)
	{
		/* small and solid: the TT's, into groups of 255. At the tile's
		   own size, the right way up and all on the view, as text is:
		   drawn here, as dorotatesprite would, without its columns'
		   set-up */
		const int own = xv2 == 65536 && xv == 65536 && yv == 0 &&
		                yv2 == 0 && z == 65536 && yxaspect == 65536 &&
		                bx1 >= pl_x1 && bx2 <= pl_x2 && by1 >= pl_y1 &&
		                by2 <= pl_y2;
		const int32_t mx1 = bx1 > pl_x1 ? bx1 : pl_x1;
		const int32_t my1 = by1 > pl_y1 ? by1 : pl_y1;
		const int32_t mx2 = bx2 < pl_x2 ? bx2 : pl_x2;
		const int32_t my2 = by2 < pl_y2 ? by2 : pl_y2;
		uint32_t t;
#ifndef M68K_020
		if (own)
			rp_keep(sx0, sy0, z0, a, picnum, dashade, dapalnum, dastat, cx1,
			        cy1, cx2, cy2, x0, y0, mx1, my1, mx2, my2);
		else
			rp_drop();
#endif
		t = stdl_bench_now();
		mark(mx1, my1, mx2, my2);
		st_tunpack += stdl_bench_now() - t;
		st_small++;
		if (own)
		{
			draw_small(x0, y0, picnum, w, h, dashade, dapalnum, dastat, cx1,
			           cy1, cx2, cy2);
			return 1;
		}
		return 0;
	}

	if (recn + 1 + MD_RT_WORDS > REC_WORDS - 1)
	{
		st_rtlost++;
		return viewtile;	/* no room: lost under the view */
	}
	r = rec + recn;
	*r++ = (MD_REC_ROTATE << 8) | MD_RT_WORDS;
	md_put32(r + MD_RT_X0, x0);
	md_put32(r + MD_RT_Y0, y0);
	md_put32(r + MD_RT_UX, xv2);
	md_put32(r + MD_RT_UY, yv);
	md_put32(r + MD_RT_VX, -yv2);
	md_put32(r + MD_RT_VY, xv);
	r[MD_RT_PIC] = picnum;
	r[MD_RT_SHADE] = (uint16_t)((uint8_t)dashade | (dapalnum << 8));
	r[MD_RT_STAT] = dastat | (viewtile ? MD_RTF_VIEWTILE : 0);
	r[MD_RT_CX1] = cx1 > pl_x1 ? cx1 : pl_x1;
	r[MD_RT_CY1] = cy1 > pl_y1 ? cy1 : pl_y1;
	r[MD_RT_CX2] = cx2 < pl_x2 ? cx2 : pl_x2;
	r[MD_RT_CY2] = cy2 < pl_y2 ? cy2 : pl_y2;
	recn += 1 + MD_RT_WORDS;
	pl_rotates++;

	/* all of it on the view: none of it the TT's */
	return viewtile || (bx1 >= pl_x1 && bx2 <= pl_x2 && by1 >= pl_y1 &&
	                    by2 <= pl_y2);
}

#ifndef M68K_020
/*
 * An ST's 16 colours
 *
 * On an ST's screen the cartridge's planes are in its 16 colours, which
 * the Atari chooses: STDL is given them (STDL_SDL2_SetSTColours) for what
 * it converts, the status bar and the rest, and the cartridge each
 * colour's dither over them (PALETTE), as atarist-rott's does.
 * - They are made as STDL makes its own (its st.c says why), from the
 *   colours on the screen: those the cartridge's frames have drawn
 *   (MD_ST_COLOURS) and those of the rest, the status bar, since the
 *   game's palette was last another. Pen 0 is black, the border's, and
 *   takes the palette's blacks; the rest are cut into up to 15 boxes, the
 *   widest in a channel cut in two at its middle, each box's mean a pen.
 *   A colour's nearest pen is its map, for STDL and merge4, and its
 *   nearest two, mixed by how near each is, its dither on the cartridge
 *   (atarist-rott's build_weights).
 * - The colours are those of the game's palette before brightness and
 *   flashes (the player's, which palto blends). At each palette change
 *   each pen is its box's mean of the palette as it is now: palto's
 *   blend of each colour is the blend of the means, so a flash or a fade
 *   moves the 16 registers and the map stays. A new map has STDL convert
 *   a whole screen again, and so is made only when the colours on the
 *   screen no longer fit the one there is, as STDL judges it: their error
 *   past a quarter more than it was when it was made.
 * They are STDL's while the frames are planes; otherwise (menus, the
 * ANM player's palettes) STDL makes its own.
 */

/* display.c: the 16 (rgb, 0-255) and the map onto them to STDL, or with
   map NULL STDL's own again; a clear of the screen; and the box the
   planes go into, STDL's no more (none with x1 > x2) */
int display_st_colours(const uint8_t *map, const uint8_t *rgb);
void display_clear(void);
int display_own_box(int x1, int y1, int x2, int y2);

static const uint8_t *st_basep;	/* the palette the map is made from */
static uint8_t st_base[768];	/* and as it was then, 0-63 */
static int st_made;
static uint8_t st_seen[32];	/* the colours on the screen since */
static int st_rest;		/* the rest's in st_seen */
static uint8_t st_box[256];	/* each colour's box, its pen, or 16 */
static uint8_t st_pen[16][3];	/* the pens, the base's, in half-steps */
static uint8_t st_map[256];	/* each colour's nearest pen */
static uint16_t st_mix[256];	/* PALETTE's words */
static uint32_t st_err, st_size, st_made_err; /* the fit (st_fit) */
static uint8_t st_now[768];	/* the palette now, 0-63 */
static int st_nowok;
static int st_given;		/* STDL has them */
static int st_whole;		/* the map is the whole palette's */

#define ST_SEEN(c)	(st_seen[(c) >> 3] & (1 << ((c) & 7)))

/* squares, for distances in half-steps of the palette's 0-63: d's at
   ST_SQ(d), -126 to 126 */
static uint16_t st_sqd[253];
#define ST_SQ(d)	st_sqd[(d) + 126]
/* each colour's pen a bit a plane, plane p's at bit 8 p, for sc_merge4 */
static uint32_t st_spread[256];

static unsigned st_dist(int c, int k)
{
	const uint8_t *v = st_base + c * 3, *p = st_pen[k];

	return ST_SQ(v[0] * 2 - p[0]) + ST_SQ(v[1] * 2 - p[1]) +
	       ST_SQ(v[2] * 2 - p[2]);
}

/* the pens st_place weighs: pen 0 and those with a box, in order */
static int st_npen;
static uint8_t st_pk[16];
static short st_pc[16][3];

static void st_pens_list(void)
{
	int k;

	st_npen = 0;
	for (k = 0; k < 16; k++)
		if (!k || st_pen[k][0] != 255)
		{
			st_pk[st_npen] = (uint8_t)k;
			st_pc[st_npen][0] = st_pen[k][0];
			st_pc[st_npen][1] = st_pen[k][1];
			st_pc[st_npen][2] = st_pen[k][2];
			st_npen++;
		}
}

/* colour c's nearest pen and next, and its map and dither. A pen whose
   red alone, or red and green, is already as far as the next nearest
   can be neither, so its sum stops there: the same pens */
static unsigned st_place(int c)
{
	const uint8_t *v = st_base + c * 3;
	const uint16_t *sq = st_sqd + 126;
	const short r = (short)(v[0] * 2), g = (short)(v[1] * 2),
	            bl = (short)(v[2] * 2);
	const short *p = st_pc[0];
	unsigned bd = 0xFFFF, sd = 0xFFFF, kk, d;
	int b = 0, sec = 0, i;

	for (i = 0; i < st_npen; i++, p += 3)
	{
		d = sq[r - p[0]];
		if (d >= sd)
			continue;
		d += sq[g - p[1]];
		if (d >= sd)
			continue;
		d += sq[bl - p[2]];
		if (d < bd)
			sd = bd, sec = b, bd = d, b = st_pk[i];
		else if (d < sd)
			sd = d, sec = st_pk[i];
	}
	kk = bd == 0 || sd == 0xFFFF ? 0 : (16 * bd + (bd + sd) / 2) / (bd + sd);
	st_map[c] = (uint8_t)b;
	st_mix[c] = (uint16_t)((((b << 4) | (kk ? sec : b)) << 8) | kk);
	return bd;
}

/* colour c into the fit: its distance from its pen, and its size */
static void st_fit(int c)
{
	const uint8_t *v = st_base + c * 3;

	st_err += st_dist(c, st_map[c]);
	st_size += v[0] + v[1] + v[2];
}

/* the fit as a share of the colours' size, as STDL's error */
static uint32_t st_error(void)
{
	return (st_err << 4) / ((st_size >> 4) + 1);
}

/* the box of list[start] on, count colours: each channel's least and most */
static void st_bounds(const uint8_t *list, int start, int count, uint8_t *mn,
                      uint8_t *mx)
{
	int i, c;

	for (c = 0; c < 3; c++)
		mn[c] = 63, mx[c] = 0;
	for (i = start; i < start + count; i++)
	{
		const uint8_t *v = st_base + list[i] * 3;
		for (c = 0; c < 3; c++)
		{
			if (v[c] < mn[c]) mn[c] = v[c];
			if (v[c] > mx[c]) mx[c] = v[c];
		}
	}
}

/* st_base's map from the colours seen (all, if none) */
static void st_make(void)
{
	uint8_t list[256], mn[16][3], mx[16][3];
	short start[16], count[16];
	long sum[16][3];
	int n = 0, nbox = 0, i, k, c, any = 0;

	if (!st_sqd[0])
		for (i = 0; i < 253; i++)
			st_sqd[i] = (uint16_t)((i - 126) * (i - 126));
	for (i = 0; i < MD_ST_COLOUR_WORDS && !any; i++)
		any = st_cart[i] != 0;
	st_whole = !any;
	memset(st_box, 16, sizeof(st_box));
	for (i = 0; i < 255; i++)
	{
		const uint8_t *v = st_base + i * 3;
		if (any && !ST_SEEN(i) && i)
			continue;
		if (!(v[0] | v[1] | v[2]))
			st_box[i] = 0;		/* black: pen 0's */
		else
			list[n++] = (uint8_t)i;
	}
	if (n)
	{
		start[0] = 0;
		count[0] = (short)n;
		nbox = 1;
		st_bounds(list, start[0], count[0], mn[0], mx[0]);
	}
	/* the box widest in a channel cut at that channel's middle */
	while (nbox < 15)
	{
		int best = -1, range = 0, ch = 0, lo, hi, mid, b;
		for (k = 0; k < nbox; k++)
			for (c = 0; c < 3; c++)
				if (mx[k][c] - mn[k][c] > range)
				{
					range = mx[k][c] - mn[k][c];
					best = k;
					ch = c;
				}
		if (best < 0)
			break;
		mid = (mn[best][ch] + mx[best][ch] + 1) >> 1;
		lo = start[best];
		hi = start[best] + count[best] - 1;
		while (lo <= hi)
		{
			if (st_base[list[lo] * 3 + ch] < mid)
				lo++;
			else
			{
				const uint8_t t = list[lo];
				list[lo] = list[hi];
				list[hi--] = t;
			}
		}
		b = nbox++;
		start[b] = (short)lo;
		count[b] = (short)(start[best] + count[best] - lo);
		count[best] = (short)(lo - start[best]);
		st_bounds(list, start[best], count[best], mn[best], mx[best]);
		st_bounds(list, start[b], count[b], mn[b], mx[b]);
	}

	/* the pens, the boxes' means; then every colour placed */
	memset(sum, 0, sizeof(sum));
	for (k = 0; k < nbox; k++)
		for (i = start[k]; i < start[k] + count[k]; i++)
		{
			st_box[list[i]] = (uint8_t)(k + 1);
			for (c = 0; c < 3; c++)
				sum[k + 1][c] += st_base[list[i] * 3 + c];
		}
	memset(st_pen, 255, sizeof(st_pen));
	st_pen[0][0] = st_pen[0][1] = st_pen[0][2] = 0;
	for (k = 0; k < nbox; k++)
		for (c = 0; c < 3; c++)
			st_pen[k + 1][c] = (uint8_t)((sum[k + 1][c] * 2 + count[k] / 2) /
			                             count[k]);
	st_err = st_size = 0;
	st_pens_list();
	for (i = 0; i < 256; i++)
	{
		uint32_t pen;
		st_place(i);
		pen = st_map[i];
		st_spread[i] = (pen & 1) | (pen >> 1 & 1) << 8 |
		               (pen >> 2 & 1) << 16 | (pen >> 3 & 1) << 24;
		if (!any || ST_SEEN(i))
			st_fit(i);
	}
	st_made_err = st_error();
	st_made = 1;
}

/* the 16 now, each its box's mean of the palette as it is now */
static void st_pens(uint8_t *rgb)
{
	const uint8_t *pal = st_nowok ? st_now : st_base;
	unsigned short sum[17][3], cnt[17];
	int i, k, c;

	memset(sum, 0, sizeof(sum));
	memset(cnt, 0, sizeof(cnt));
	for (i = 0; i < 256; i++)
	{
		const int b = st_box[i];
		cnt[b]++;
		sum[b][0] += pal[i * 3];
		sum[b][1] += pal[i * 3 + 1];
		sum[b][2] += pal[i * 3 + 2];
	}
	for (k = 0; k < 16; k++)
		for (c = 0; c < 3; c++)
			rgb[k * 3 + c] = cnt[k] ? (uint8_t)(((unsigned long)sum[k][c] *
			                                     255 + cnt[k] * 63 / 2) /
			                                    (cnt[k] * 63))
			                        : 0;
}

static void st_give(void)
{
	uint8_t rgb[48];

	st_pens(rgb);
	display_st_colours(st_map, rgb);
}

void sc_palette(const uint8_t *bgrx)
{
	int i;

	for (i = 0; i < 256; i++, bgrx += 4)
	{
		st_now[i * 3] = bgrx[2];
		st_now[i * 3 + 1] = bgrx[1];
		st_now[i * 3 + 2] = bgrx[0];
	}
	st_nowok = 1;
	if (st_given)
		st_give();
}

/* in supervisor mode: the dither to the cartridge */
static long send_palette(void)
{
	fr_ok = !command(MD_CMD_PALETTE, st_mix, MD_PAL_BYTES, 0, 0, 0);
	return 0;
}

/* the colours of the screen outside the view, the Atari's, into st_seen */
static void st_seen_rest(void)
{
	int32_t y, x;

	for (y = 0; y < ydim; y++)
	{
		const uint8_t *row = frameplace + ylookup[y];
		for (x = 0; x < xdim; x++)
		{
			if (y >= pl_y1 && y <= pl_y2 && x == pl_x1)
				x = pl_x2 + 1;
			if (x < xdim)
				st_seen[row[x] >> 3] |= (uint8_t)(1 << (row[x] & 7));
		}
	}
	st_rest = 1;
}

/* a planes frame on an ST's screen: the map made again if the game's
   palette is another, or if the colours on the screen don't fit it; the
   16 given to STDL, and the dither to the cartridge. 0 if the cartridge
   didn't answer */
static int st_colours(void)
{
	const uint8_t *base = ps[myconnectindex].palette;
	int i, make = 0, came = 0;

	if (base != NULL && (!st_made || base != st_basep))
	{
		if (!st_made || memcmp(base, st_base, sizeof(st_base)))
		{
			memcpy(st_base, base, sizeof(st_base));
			memset(st_seen, 0, sizeof(st_seen));
			st_rest = 0;
			make = 1;
		}
		st_basep = base;
	}
	if (!st_made && !make)
		return 1;
	if (!st_rest)
		st_seen_rest();
	/* the colours the cartridge's last frame drew that are new: until
	   some have come the map is the whole palette's */
	for (i = 0; i < 256; i += 16)
	{
		unsigned w = st_cart[i >> 4], c;
		for (c = i; w; c++, w >>= 1)
			if ((w & 1) && !ST_SEEN(c))
			{
				st_seen[c >> 3] |= (uint8_t)(1 << (c & 7));
				if (st_made && !st_whole)
					st_fit(c);
				came = 1;
			}
	}
	if (st_whole && came)
		make = 1;
	if (make || st_error() > st_made_err + (st_made_err >> 2) + 2)
	{
		st_make();
		st_mixsent = 0;
		st_given = 0;
		st_makes++;
	}
	if (!st_given)
	{
		/* a new map: STDL converts the page drawn on again whole, the view
		   too, which the other pages then owe: the planes go onto the page
		   on show as well until they have caught up */
		st_give();
		st_given = 1;
		pl_dirty = 2;
	}
	if (!st_mixsent)
	{
		Supexec(send_palette);
		if (!fr_ok)
		{
			sc_fail("no answer to PALETTE");
			return 0;
		}
		st_mixsent = 1;
	}
	return 1;
}

/* merge(), on an ST's four planes: the TT's pixels each its nearest pen,
   a row's marked groups at a time (sc_merge4, through st_spread) */
static void merge4(void)
{
	STDL_Surface *scr = STDL_GetVideoSurface();
	uint8_t *page = page_origin(scr->pixels, scr);
	uint16_t *keep = rp_groups;
	int32_t y;

	if (rp_held && rp_n == rp_last && rp_makes == st_makes &&
	    pl_my1 > pl_my2)
	{
		/* the last frame's small draws: what they made, again */
		sc_replay4(rp_groups, rp_ngroups, page);
		rp_held = 0;
		return;
	}
	if (rp_held)
		rp_unhold();
	for (y = pl_my1; y <= pl_my2; y++)
	{
		if (pl_marked[y])
		{
			/* a row's 20 groups at most */
			if (keep != NULL && keep + 20 * 6 > rp_groups + RP_GROUPS * 6)
				keep = NULL;
			keep = sc_merge4(frameplace + ylookup[y],
			                 page + y * (long)scr->stride, pl_marked[y],
			                 st_spread, keep, page);
		}
		pl_marked[y] = 0;
	}
	pl_my1 = 200;
	pl_my2 = -1;
	rp_last = keep != NULL && !rp_lost ? rp_n : -1;
	rp_ngroups = keep != NULL ? (keep - rp_groups) / 6 : 0;
	rp_makes = st_makes;
}
#endif

static int send(void)
{
	Supexec(send_frame);
	if (!fr_ok)
	{
		sc_fail("no answer to FRAME");
		return 0;
	}
	return 1;
}

static int present_planes(int *fresh);

/* display.c's present: 1 if the view went onto the page as planes, or 0
   for STDL to convert the screen, the view's box STDL's again then (its
   groups converted at their next copy) */
int sc_present_planes(int *fresh)
{
	const int r = present_planes(fresh);

#ifndef M68K_020
	if (!r && pl_owned)
	{
		display_own_box(1, 0, 0, 0);
		pl_owned = 0;
	}
#endif
	return r;
}

static int present_planes(int *fresh)
{
	STDL_Surface *scr = STDL_GetVideoSurface();
	int32_t x1, y1, x2, y2;
	int pl = pl_open;

	pl_open = 0;
	pl_on = 0;
	if (pl && planes_screen(scr) != pl_planes)
		pl = 0;		/* not the screen sc_planes_frame saw */

	/* the view's box this frame; the planes last put on the screen that
	   it doesn't cover STDL is to convert again, as its copy of the
	   screen there is what it had before them */
	if (pl)
	{
		x1 = pl_x1, y1 = pl_y1, x2 = pl_x2, y2 = pl_y2;
	}
	else
	{
		x1 = windowx1 & ~15, y1 = windowy1;
		x2 = ((windowx2 + 16) & ~15) - 1, y2 = windowy2;
	}
	*fresh = pb_on && (pb_x1 < x1 || pb_y1 < y1 || pb_x2 > x2 || pb_y2 > y2);
#ifndef M68K_020
	if (!pl && st_given)
	{
		/* STDL's own colours again, for a screen it converts whole */
		display_st_colours(NULL, NULL);
		st_given = 0;
	}
	if (pl && pl_planes == 4)
	{
		/* the view's box the game's own on every page, before the planes
		   go in: STDL leaves it, so no page owes it, and converts the
		   groups a smaller box gives back at their next copy */
		if (!pl_owned || pb_x1 != x1 || pb_y1 != y1 || pb_x2 != x2 ||
		    pb_y2 != y2)
		{
			const int was = pl_owned;
			pl_owned = display_own_box(x1, y1, x2, y2) == 0;
			if (was && !pl_owned)
				display_own_box(1, 0, 0, 0);
		}
		if (!st_colours())
			return 0;
		/* without the box, an ST's screen compares every copy, with no
		   way to turn it off for the groups the planes leave: a clear
		   first, which the copies then differ from */
		if (*fresh && !pl_owned)
		{
			display_clear();
			*fresh = 0;
		}
	}
#endif
	if (!pl)
	{
#ifndef M68K_020
		/* a frame begun as planes and not shown so (each present ends
		   the holding): its held draws into the TT's pixels after all,
		   for STDL */
		if (rp_held)
			rp_unhold();
		rp_last = -1;
#endif
		pb_on = 0;
		pl_dirty = 2;
		return 0;
	}
	/* a box of its own: the pages may owe groups in it that STDL drew */
	if (!pb_on || pb_x1 != x1 || pb_y1 != y1 || pb_x2 != x2 || pb_y2 != y2)
		pl_dirty = 2;
	pb_on = 1;
	pb_x1 = x1, pb_y1 = y1, pb_x2 = x2, pb_y2 = y2;

	rec[recn++] = MD_REC_END << 8;
	st_planes++;
	st_rotates += pl_rotates;
	if (pl_rotates > st_rtmost)
		st_rtmost = pl_rotates;

	if (sc_inflight && !sc_sync && if_planes && if_x1 == pl_x1 &&
	    if_y1 == pl_y1 && if_x2 == pl_x2 && if_y2 == pl_y2)
	{
		/* the last frame onto the screen, then this one sent */
		uint32_t t = stdl_bench_now();
		if (!planes_onto_page(sc_inflight))
			return 0;
		st_tearly += stdl_bench_now() - t;
		if (!send())
			return 0;
		sc_inflight = sc_seq;
	}
	else
	{
		/* the first, or the view moved: this one drawn and waited for */
		if (sc_inflight && !collect(sc_inflight, NULL, 0, 0, 0, 0))
			return 0;
		if (!send())
			return 0;
		sc_inflight = 0;
		if (!planes_onto_page(sc_seq))
			return 0;
		if (!sc_sync)
		{
			/* and again, to have one in flight from now on */
			if (!send())
				return 0;
			sc_inflight = sc_seq;
		}
	}
	/* the TT's small drawing over them */
	{
		uint32_t t = stdl_bench_now();
#ifndef M68K_020
		if (pl_planes == 4)
			merge4();
		else
#endif
		merge();
		st_trepack += stdl_bench_now() - t;
	}
	if_dst = NULL;
	if_planes = 1;
	if_x1 = pl_x1, if_y1 = pl_y1, if_x2 = pl_x2, if_y2 = pl_y2;
	return 1;
}

static unsigned long st_missed[3];

void sc_missed(int why)
{
	if (why >= 0 && why < 3)
		st_missed[why]++;
}

void sc_stats(char *buf, int size)
{
	if (!st_frames)
	{
		snprintf(buf, size, "%s", sc_said);
		return;
	}
	snprintf(buf, size,
	         "%s\nSidecarT: %lu frames, waited %lu ms a frame, drew in %lu us, "
	         "%lu words sent, most sprites %lu, ran out of %04x; the TT drew "
	         "%lu for a camera, %lu tilted, %lu others; %lu as planes (%lu "
	         "tilted), %lu rotatesprites a frame (most %lu, %lu without "
	         "room), the TT drew %lu small; a frame %lu us copying planes, "
	         "%lu marking, %lu merging",
	         sc_said, st_frames, st_wait * 5 / st_frames,
	         st_render / st_frames, st_words / st_frames, st_sprites, st_ovf,
	         st_missed[SC_MISS_CAMERA], st_missed[SC_MISS_TILT],
	         st_missed[SC_MISS_VIEW], st_planes, st_tilts,
	         st_planes ? st_rotates / st_planes : 0, st_rtmost, st_rtlost,
	         st_small, st_planes ? st_tearly * 26 / st_planes : 0,
	         st_planes ? st_tunpack * 26 / st_planes : 0,
	         st_planes ? st_trepack * 26 / st_planes : 0);
	if (sc_copies_left)
	{
		const size_t n = strlen(buf);
		snprintf(buf + n, size - n, "; the rest of the screen not copied "
		         "in %lu", sc_copies_left);
	}
#ifndef M68K_020
	if (st_makes)
	{
		const size_t n = strlen(buf);
		snprintf(buf + n, size - n, "; an ST's 16 made %lu times", st_makes);
	}
#endif
}

#endif /* SIDECART */
