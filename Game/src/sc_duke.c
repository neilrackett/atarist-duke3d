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
#include "tiles.h"
#include "halfview.h"
#include "sc_duke.h"
#include "duke_md_protocol.h"

typedef char sc_sector_is_40[sizeof(sectortype) == MD_SECTOR_WORDS * 2 ? 1 : -1];
typedef char sc_wall_is_32[sizeof(walltype) == MD_WALL_WORDS * 2 ? 1 : -1];
typedef char sc_sprite_is_44[sizeof(spritetype) == MD_SPRITE_WORDS * 2 ? 1 : -1];
typedef char sc_gotpic_fits[sizeof(gotpic) <= MD_GOTPIC_BYTES ? 1 : -1];

/* sc_cart.S */
int sc_write(long cmd, const void *buf, long bytes, long d3, long d4, long d5);
void sc_copy_double(const void *src, void *dst, long rows, long words,
                    long srcskip, long dstskip, const unsigned short *dbl);
void sc_copy_double030(const void *src, void *dst, long rows, long words,
                       long srcskip, long dstskip, const unsigned short *dbl);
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

static uint32_t hash_words(const void *p, int longs)
{
	const uint32_t *l = p;
	uint32_t h = 0x9E3779B9UL;

	while (longs--)
		h = ((h << 5) | (h >> 27)) ^ (*l++ * 0x01000193UL);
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

/* the stats: frames, the wait for the cartridge (in HZ200 ticks), its
   drawing time, the words sent, the most sprites */
static unsigned long st_frames, st_wait, st_render, st_words, st_sprites;
static unsigned short st_ovf;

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

static void want_tile(int first, int t)
{
	if (t < 0 || t >= MD_MAX_TILES)
		return;
	SET_BIT(rec + MD_LV_TILES, t);
	if (first)
		SET_BIT(rec + MD_LV_TILES + MD_LV_TILE_WORDS, t);
}

void sc_level(void)
{
	char text[MD_RESULT_SIZE];
	md_sum_t s = {0, 0};
	long words;
	int i, j;

	sc_ready = 0;
	sc_inflight = 0;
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

static void gadd(int s)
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
	for (i = 0; i < numsectors; i++)
		if (sc_seen[i >> 3] & (1 << (i & 7)))
			gadd(i);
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
		for (k = sector[s].wallptr, e = k + sector[s].wallnum; k < e; k++)
			send_wall(k);
	}
	for (i = 0; i < SWEEP_SECTORS && numsectors; i++)
	{
		send_sector(sweep_sector);
		if (++sweep_sector >= numsectors)
			sweep_sector = 0;
	}
	for (i = 0; i < SWEEP_WALLS && numwalls; i++)
	{
		send_wall(sweep_wall);
		if (++sweep_wall >= numwalls)
			sweep_wall = 0;
	}

	/* the sprites, as scansector would take them, then animatesprites */
	n = (REC_WORDS - recn) / (1 + MD_SPRITE_WORDS);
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
	if (fr_dst != NULL && STATUS[MD_ST_VIEW_W] == fr_w &&
	    STATUS[MD_ST_VIEW_H] == fr_h)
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
	for (y = 0; y < (int32_t)sizeof(gotpic); y++)
		gotpic[y] |= ROM4B(MD_GOTPIC_OFFSET + y);
	fr_ok = 1;
	bus_end();
	return 0;
}

static int collect(unsigned short seq, uint8_t *dst, int32_t pitch,
                   int32_t w, int32_t h, int twice)
{
	fr_wait_seq = seq;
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

int sc_frame(int32_t x, int32_t y, int32_t z, short ang, int32_t horiz,
             short sect, int32_t smoothratio)
{
	uint8_t *dst;
	int32_t pitch, w, h;
	int i, twice;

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
	if (twice)
		halfview_filled();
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
	         "%lu for a camera, %lu tilted, %lu others",
	         sc_said, st_frames, st_wait * 5 / st_frames,
	         st_render / st_frames, st_words / st_frames, st_sprites, st_ovf,
	         st_missed[SC_MISS_CAMERA], st_missed[SC_MISS_TILT],
	         st_missed[SC_MISS_VIEW]);
}

#endif /* SIDECART */
