/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * File: duke_md_protocol.h
 * Description: Duke Nukem 3D <-> Duke3D Accelerator (MD/Duke) protocol: the
 *              layout of the cartridge window, the status words, the
 *              commands, the records of a frame and the level pack. One
 *              header for both sides: the game (m68k, big-endian) and the
 *              firmware (RP2040 and EmuMD, little-endian).
 *
 * After ataritt-quake's quake_md_protocol.h, whose transport (atarist-rott's)
 * this is.
 *
 * The TT runs Duke Nukem 3D: the game, the sound, the status bar, the
 * weapon, menus and messages. The Multi-device draws the 3D view with the
 * Build engine's renderer, from its own copy of the level (the TT's sectors
 * and walls as the level starts, and what changes of them each frame), the
 * art in its flash, and the sprites the TT sends each frame. The view goes
 * to the window a byte a pixel, half as wide as the screen's (the game's
 * low detail), for the TT to double across into its own frame and draw the
 * rest over.
 *
 * The Multi-device keeps a copy of the TT's DUKE3D.GRP on its microSD card
 * (/duke3d/DUKE3D.GRP), which the TT sends it the first time (GRP_WRITE),
 * and makes each level's art in its flash from that copy.
 *
 * Transport (as ROTT's and Quake's): ST -> MD by ROM3 reads ($FB0000 + word,
 * framed by sc_cart.S and decoded in an interrupt into a queue); MD -> ST by
 * the 64 KB ROM4 window ($FA0000), which the TT reads.
 *
 * Words: everything is 16-bit words; 32-bit values go low word first
 * (md_put32 / md_get32), except in the raw records (MD_REC_SECTOR,
 * MD_REC_WALL, MD_REC_SPRITE and LEVEL's sectors and walls), which are the
 * TT's structs as they are in its memory, a word at a time: big-endian,
 * unpacked on the MD (md_unpack_*). Bytes in the window that the TT reads
 * as bytes (the view, the result text, the bitmaps) are stored with each
 * word's two bytes swapped (MD_SWAP_BYTE), as the cartridge bus swaps them.
 */

#ifndef DUKE_MD_PROTOCOL_H
#define DUKE_MD_PROTOCOL_H

#ifndef __ASSEMBLER__
#include <stdint.h>
#endif

#define MD_PROTOCOL_VERSION 3

/* ------------------------------------------------------------------ */
/* ROM4 window ($FA0000), byte offsets                                  */
/* ------------------------------------------------------------------ */

#define MD_ROM4_BASE 0xFA0000
#define MD_ROM3_BASE 0xFB0000

#define MD_HEADER_SIZE 0x0400 /* cartridge header and boot stub */

/* Status block: MD_STATUS_WORDS words (MD_ST_*). */
#define MD_STATUS_OFFSET 0x0400
#define MD_STATUS_WORDS 64

/* The view, a byte a pixel: MD_ST_VIEW_H rows of MD_ST_VIEW_W pixels, each
 * row MD_VIEW_PITCH bytes on from the last. While the MD draws a frame it
 * changes, so the TT reads it only once MD_ST_READY_SEQ says the frame is
 * there, and sends the next frame only once it has copied this one.
 *
 * Or, for a frame with MD_VWF_PLANES, the screen's own eight planes:
 * MD_ST_VIEW_H rows of MD_ST_VIEW_W / 8 groups, one after another, a
 * group the 16 pixels of the screen that 8 of the view's stand for (each
 * pixel two of the screen's across and two down), as eight words, plane
 * 0 first, the leftmost pixel in each word's top bit. The TT copies them
 * to its screen as they are. At most MD_VIEW_PLANES_H rows: half of
 * MD_VIEW_BYTES is the drawing's, below. With MD_VWF_PLANES4 too, an
 * ST's four: a group four words, 8 bytes, each pixel two of the
 * screen's across through PALETTE's dither, which the ST copies to its
 * screen as they are, each row to two lines. */
#define MD_VIEW_MAX_W 160 /* each pixel two of the screen's across */
#define MD_VIEW_MAX_H 200
#define MD_VIEW_PITCH MD_VIEW_MAX_W
#define MD_VIEW_OFFSET 0x0480
#define MD_VIEW_BYTES (MD_VIEW_PITCH * MD_VIEW_MAX_H) /* 32,000 */
#define MD_VIEW_END (MD_VIEW_OFFSET + MD_VIEW_BYTES)  /* $8180 */
#define MD_VIEW_PLANES_H 100 /* a planes frame's rows, at most */
#define MD_VIEW_GROUP_BYTES 16 /* a group: 8 planes, a word each */
#define MD_VIEW_GROUP4_BYTES 8 /* an ST's: 4 planes */

/* The frame's sectors drawn, a bit each (MD_MAX_SECTORS), as the engine's
 * gotsector: the TT takes the sprites of these and their neighbours for the
 * next frame, and sends what changed of them. */
#define MD_SEEN_OFFSET MD_VIEW_END /* $8180 */
#define MD_SEEN_BYTES 128
/* The frame's tiles drawn, a bit each (MD_MAX_TILES), as the engine's
 * gotpic, which the game reads (mirrors, the camera's screen). */
#define MD_GOTPIC_OFFSET (MD_SEEN_OFFSET + MD_SEEN_BYTES) /* $8200 */
#define MD_GOTPIC_BYTES 1152
#define MD_SHARED_END (MD_GOTPIC_OFFSET + MD_GOTPIC_BYTES) /* $8680 */

/* $8680 to $F000 the TT never reads: the MD's own (MD_HOLE_A). */
#define MD_HOLE_A_OFFSET MD_SHARED_END
#define MD_HOLE_A_END 0xF000

#define MD_TOKEN_OFFSET 0xF000 /* the MD writes the ST's token here    */
#define MD_SEED_OFFSET 0xF004  /* the next token's seed                */
#define MD_CMD_MAGIC 0xABCD    /* the first word of every command      */
#define MD_READY_OFFSET 0xF00A /* both bytes MD_READY_MAGIC when up     */
#define MD_READY_MAGIC 0x44    /* 'D'                                   */

/* Result text: the version after HELLO, or why something failed. Bytes
 * in ST order (read with move.b). A failure's begins with MD_NAME ": ". */
#define MD_RESULT_OFFSET 0xF100
#define MD_RESULT_SIZE 256
#define MD_NAME "Duke3D Accelerator"

/* $F200 to the end the TT never reads: the MD's own (MD_HOLE_B). */
#define MD_HOLE_B_OFFSET 0xF200
#define MD_HOLE_B_END 0x10000

#if (MD_SHARED_END > MD_TOKEN_OFFSET)
#error "the view overlaps the protocol block"
#endif

/* ------------------------------------------------------------------ */
/* Status words                                                         */
/* ------------------------------------------------------------------ */

#define MD_ST_MAGIC 0      /* MD_STATUS_MAGIC once the firmware is up  */
#define MD_ST_PROTO 1      /* MD_PROTOCOL_VERSION                      */
#define MD_ST_READY_SEQ 3  /* seq of the newest finished frame         */
#define MD_ST_VIEW_W 4     /* its pixels a row                         */
#define MD_ST_VIEW_H 5     /* its rows                                 */
#define MD_ST_ERRORS 6     /* sticky MD_ERR_* bits                     */
#define MD_ST_CMDS 7       /* commands taken (low 16 bits)             */
#define MD_ST_CHKERRS 8    /* checksum errors the decoder saw          */
#define MD_ST_DROPS 9      /* commands dropped, the queue full         */
#define MD_ST_CAPS 10      /* MD_CAP_*                                 */
#define MD_ST_FRAMES 12    /* frames drawn (low 16 bits)               */
#define MD_ST_PACK_STATE 13 /* MD_PACK_*                               */
#define MD_ST_PACK_ID 14   /* 2 words: the pack in flash, or 0         */
#define MD_ST_PACK_MAX_KB 18 /* the flash a pack may have, KB          */
#define MD_ST_RENDER_US 20 /* the last frame: drawing it, us           */
#define MD_ST_ROOMS_US 21  /* of which drawrooms, us                   */
#define MD_ST_WALLS 22     /* the last frame's counts: walls drawn     */
#define MD_ST_SPRITES 23   /* sprites drawn                            */
#define MD_ST_SECTORS 24   /* sectors drawn                            */
#define MD_ST_OVERLAY 25   /* walls changed since the level started    */
#define MD_ST_MISSING 26   /* tiles drawn that the pack hasn't         */
#define MD_ST_OVERFLOWS 30 /* MD_OVF_* this frame                      */
#define MD_ST_ANSWER 32    /* the ask word of the last HELLO or LEVEL
                              run, once it has run                      */
#define MD_ST_PACK_STEP 33 /* MAKING: what it is doing (MD_PS_*)       */
#define MD_ST_PACK_BAR 34  /* MAKING: how far, of 256                  */
#define MD_ST_GRP_OK 35    /* 1: HELLO's GRP is on the card            */
#define MD_ST_COPY_STATE 36 /* GRP_WRITE: MD_CS_*                      */
#define MD_ST_COPY_DONE 37 /* 2 words: its bytes on the card so far    */
#define MD_ST_HALVED 39    /* tiles the pack has at half size          */
#define MD_ST_DROPPED 40   /* tiles the pack left out                  */
#define MD_ST_VIEW_PLANES 41 /* the ready view's planes, 8 or 4; 0: a
                              byte a pixel                            */
#define MD_ST_ROTATES 42   /* the last frame's rotatesprites drawn     */
#define MD_ST_COLOURS 48   /* 16 words: an MD_VWF_PLANES4 frame's colours,
                              a bit each, word i's bit b colour 16 i + b,
                              for the ST's choice of its 16             */
#define MD_ST_COLOUR_WORDS 16

#define MD_STATUS_MAGIC 0x4D44 /* 'MD' */

#define MD_CAP_LEVEL 0x0002    /* takes LEVEL: makes packs from the GRP  */
#define MD_CAP_GRP_COPY 0x0004 /* takes GRP_WRITE: it has an SD card     */

#define MD_PACK_NONE 0      /* no pack, or not one it can use          */
#define MD_PACK_MAKING 1    /* LEVEL: making it (MD_ST_PACK_STEP)      */
#define MD_PACK_READY 3     /* the pack MD_ST_PACK_ID is in use        */
#define MD_PACK_ERROR 4     /* see MD_ST_ERRORS and the result text    */

/* MD_ST_PACK_STEP, while MAKING */
#define MD_PS_LOOKING 0 /* for a pack made before: in flash, on the card */
#define MD_PS_READING 1 /* reading the GRP's art                       */
#define MD_PS_ERASING 2 /* making room in the flash                    */
#define MD_PS_PACKING 3 /* making the pack, into the flash             */
#define MD_PS_LOADING 4 /* a pack made before, from the card           */
#define MD_PS_SAVING 5  /* the pack to the card, for next time         */

/* MD_ST_COPY_STATE */
#define MD_CS_IDLE 0
#define MD_CS_COPYING 1
#define MD_CS_DONE 2  /* in place under HELLO's name: send HELLO again */
#define MD_CS_ERROR 3 /* stopped: why is in the result text           */

#define MD_ERR_BAD_CMD 0x0001  /* unknown command or bad record        */
#define MD_ERR_PACK_SIZE 0x0002 /* the level is larger than the flash  */
#define MD_ERR_ORDER 0x0004    /* LEVEL or GRP_WRITE out of order      */
#define MD_ERR_PACK_CRC 0x0008 /* the pack didn't go into flash whole  */
#define MD_ERR_PACK_BAD 0x0010 /* the pack's contents make no sense    */
#define MD_ERR_NO_PACK 0x0020  /* FRAME without the pack it names      */
#define MD_ERR_FRAME 0x0040    /* a FRAME's parts out of order         */
#define MD_ERR_NO_SD 0x0080    /* no SD card                           */
#define MD_ERR_NO_GRP 0x0100   /* the GRP HELLO names isn't on the card */
#define MD_ERR_GRP_DIFF 0x0200 /* or is, but not the same as the TT's  */
#define MD_ERR_LEVEL 0x0400    /* it couldn't make the level: why is in
                                  the result text                       */

/* Something the MD ran out of and did without, this frame. */
#define MD_OVF_WALLS 0x0001   /* changed walls past MD_MAX_OVERLAY       */
#define MD_OVF_BUNCH 0x0002   /* the walls in view past its tables       */
#define MD_OVF_SPRITES 0x0004 /* sprites past MD_MAX_TSPRITES            */
#define MD_OVF_TILES 0x0008   /* a tile the pack hasn't, drawn as nothing */

/* ------------------------------------------------------------------ */
/* Commands                                                             */
/* ------------------------------------------------------------------ */
/* As ROTT's: write commands carry three longwords (d3, d4, d5) and a
 * buffer of at most MD_CMD_MAX_BYTES. */

#define MD_CMD_MAX_BYTES 2048

/* Commands the TT waits on carry an ask word in d5, which the MD puts in
 * MD_ST_ANSWER once it has run the command. */

/* HELLO (write). d3 = MD_HELLO_MAGIC, d4 = MD_PROTOCOL_VERSION, d5 = ask.
 * Buffer: the TT's GRP (MD_HELLO_*). Fills the status block, looks for the
 * GRP on the card, and puts the firmware's name and version in the result,
 * or what the card lacks. */
#define MD_CMD_HELLO 0x0040
#define MD_HELLO_MAGIC 0x44554B45UL /* 'DUKE' */

#define MD_HELLO_FILES 0   /* files in the GRP                          */
#define MD_HELLO_SIZE 1    /* 2 words: its bytes                        */
#define MD_HELLO_DIRSUM 3  /* 2 words: md_sum_value of its directory    */
#define MD_HELLO_NAME 5    /* "DUKE3D.GRP", bytes, 0-terminated         */
#define MD_HELLO_NAME_WORDS 8
#define MD_HELLO_WORDS (MD_HELLO_NAME + MD_HELLO_NAME_WORDS)

/* GRP_WRITE (write, MD_CAP_GRP_COPY). d3 = offset, d4 = the GRP's size,
 * d5 = bytes in this chunk (at most MD_CMD_MAX_BYTES). Buffer: those bytes
 * of the GRP, in order; offset 0 starts a copy. The MD writes them to a
 * file of its own and, after the last, checks it against what HELLO said of
 * the GRP and puts it in place, replacing what was there; MD_ST_COPY_* say
 * how far it has got. The TT sends a chunk only while MD_ST_COPY_DONE is at
 * most MD_COPY_AHEAD chunks behind it. */
#define MD_CMD_GRP_WRITE 0x0047
#define MD_COPY_AHEAD 2

/* LEVEL (write). d3 = this part's first word of the request, d4 = the
 * request's words, d5 = ask, on the part that ends it. Buffer: the request
 * (MD_LV_*), cut into parts of at most MD_CMD_MAX_BYTES, sent in order.
 * The request is gathered in the window's hole. With the last part the MD
 * answers, then makes the level's pack (MAKING) unless its flash holds it
 * already, and goes READY with the pack in MD_ST_PACK_ID and a line for the
 * TT's console in the result, or ERROR, with why in the result.
 *
 * The sectors and walls are the level's as the game starts it; they are
 * sent before LEVEL with MAP (below), as they are too large for the
 * request. */
#define MD_CMD_LEVEL 0x0048

/* MAP (write). d3 = the first word of this part, d4 = all the words,
 * d5 = ask. Buffer: the sectors (MD_SECTOR_WORDS each) then the walls
 * (MD_WALL_WORDS each), raw, in parts of at most MD_CMD_MAX_BYTES. The MD
 * keeps them in a file on its card until LEVEL, which says how many of
 * each, and answers each part once it is written, so the TT sends the
 * next only then: the MD's queue holds four commands. */
#define MD_CMD_MAP 0x0049

#define MD_LV_NUMSECTORS 0
#define MD_LV_NUMWALLS 1
#define MD_LV_MAPSUM 2      /* 2 words: md_sum_value of MAP's words       */
#define MD_LV_FLAGS 4       /* MD_LVF_*                                   */
#define MD_LV_PARALLAX 5    /* parallaxtype                               */
#define MD_LV_PSKYBITS 6    /* pskybits                                   */
#define MD_LV_PSKYOFF 7     /* pskyoff[0..MD_PSKY_MAX-1]                  */
#define MD_PSKY_MAX 16
#define MD_LV_TILES (MD_LV_PSKYOFF + MD_PSKY_MAX) /* the tiles wanted, a
                                  bit each (MD_MAX_TILES), word i's bit b
                                  tile 16 i + b; then the same again for
                                  the tiles wanted first */
#define MD_LV_TILE_WORDS (MD_MAX_TILES / 16)
#define MD_LV_WORDS (MD_LV_TILES + 2 * MD_LV_TILE_WORDS)

#define MD_LVF_PALS_FIXED 0x0001 /* reserved */

/* FRAME (write). d3 = frame seq (1-65535), d4 = (part << 8) | parts,
 * d5 = pack id. A frame's records (MD_REC_*), cut into parts of at most
 * MD_CMD_MAX_BYTES and sent in order; the MD draws the frame once it has
 * the last, into MD_VIEW_OFFSET, then sets MD_ST_READY_SEQ. */
#define MD_CMD_FRAME 0x0046
#define MD_FRAME_MAX_BYTES (16 * 1024) /* all of a frame's parts */

/* PALETTE (write). d3, d4 and d5 = 0. Buffer: MD_PAL_BYTES, for each of
 * the 256 colours how an ST shows it in its 16, a word, as
 * atarist-rott's MD_PAL_PENS: ((a << 4 | b) << 8) | k. Of a 4 x 4 Bayer
 * cell's 16 thresholds (MD_BAYER_ROWS), those below 16 - k are pen a's and
 * the rest pen b's (k = 0: a alone). MD_VWF_PLANES4 frames' pixels go
 * through it, from the first frame drawn after it; until one comes, each
 * colour is pen colour & 15. */
#define MD_CMD_PALETTE 0x004A
#define MD_PAL_BYTES 512

/* A frame's records: a word of type << 8 | words that follow, then those
 * words. MD_REC_END ends them. */
#define MD_REC_END 0x00
#define MD_REC_VIEW 0x01   /* MD_VW_* words                            */
#define MD_REC_SECTOR 0x02 /* the sector's number, then MD_SECTOR_WORDS */
#define MD_REC_WALL 0x03   /* the wall's number, then MD_WALL_WORDS     */
#define MD_REC_SPRITE 0x04 /* a tsprite: MD_SPRITE_WORDS, as animatesprites
                              left it, its owner the sprite's number    */
#define MD_REC_ROTATE 0x05 /* a rotatesprite over the view: MD_RT_* words,
                              in the order the TT drew them; with
                              MD_VWF_PLANES only                         */

#define MD_SECTOR_WORDS 20 /* sectortype, 40 bytes                      */
#define MD_WALL_WORDS 16   /* walltype, 32 bytes                         */
#define MD_SPRITE_WORDS 22 /* spritetype, 44 bytes                       */

/* MD_REC_VIEW */
#define MD_VW_X 0          /* 2 words each, low first                   */
#define MD_VW_Y 2
#define MD_VW_Z 4
#define MD_VW_ANG 6
#define MD_VW_HORIZ 7      /* 2 words                                   */
#define MD_VW_SECT 9       /* updatesector's, which the TT has run      */
#define MD_VW_W 10         /* the view's pixels a row (at most 160)     */
#define MD_VW_H 11         /* its rows (at most 200)                    */
#define MD_VW_RANGE 12     /* 2 words: viewingrange                     */
#define MD_VW_YXASPECT 14  /* 2 words: yxaspect                         */
#define MD_VW_VIS 16       /* 2 words: visibility                       */
#define MD_VW_PARAVIS 18   /* 2 words: parallaxvisibility               */
#define MD_VW_PARAYOFFS 20 /* 2 words: parallaxyoffs                    */
#define MD_VW_PARAYSCALE 22 /* 2 words: parallaxyscale                  */
#define MD_VW_CLOCK 24     /* 2 words: totalclock, for animated tiles   */
#define MD_VW_FLAGS 26     /* MD_VWF_*                                  */
#define MD_VW_PSKYBITS 27  /* pskybits now                              */
#define MD_VW_YDIM 28      /* the TT's screen's rows: horizlookup's     */
#define MD_VW_PARALLAX 29  /* parallaxtype now                          */
/* With MD_VWF_PLANES: the view's window on the TT's 320 x 200 screen, its
   first and last pixel each way (windowx1, windowy1, windowx2, windowy2),
   the first x and the last + 1 multiples of 16; W is half its width, H
   half its height, rounded up. */
#define MD_VW_SX1 30
#define MD_VW_SY1 31
#define MD_VW_SX2 32
#define MD_VW_SY2 33
/* With MD_VWF_TILT too: the TT's tile for the tilted view (setviewtotile's
   xsiz and ysiz, its tile's width and height), which drawrooms draws into
   at W = ysiz by H = xsiz, a row of the drawing a column of the tile. The
   MD draws it smaller if it must (R_TILT_BYTES), and puts it on the view
   with the frame's MD_RTF_VIEWTILE rotatesprite. */
#define MD_VW_TILEW 34
#define MD_VW_TILEH 35
#define MD_VW_WORDS 36

#define MD_VWF_NOSPRITES 0x0001 /* draw no sprites (a test)            */
#define MD_VWF_PLANES 0x0002    /* the view as the screen's planes, the
                                   frame's rotatesprites over it        */
#define MD_VWF_TILT 0x0004      /* the view drawn into a tile, turned onto
                                   the screen by a rotatesprite          */
#define MD_VWF_PLANES4 0x0008   /* with MD_VWF_PLANES: an ST's four planes,
                                   through PALETTE's dither              */

/* The dither's thresholds: MD_BAYER_ROWS[y & 3][x & 3] for the screen's pixel
   (x, y), x on the screen and y a row of the view's (both of the
   screen's lines it is copied to). */
#define MD_BAYER_ROWS {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, \
                       {15, 7, 13, 5}}

/* MD_REC_ROTATE: a rotatesprite, worked out on the TT as far as where its
   tile lands on the screen (the 320 x 200 screen's pixels, 16.16): texel
   (u, v) of the tile, column u and row v, at (X0 + u UX + v VX,
   Y0 + u UY + v VY). 2 words each, low first. */
#define MD_RT_X0 0
#define MD_RT_Y0 2
#define MD_RT_UX 4
#define MD_RT_UY 6
#define MD_RT_VX 8
#define MD_RT_VY 10
#define MD_RT_PIC 12      /* the tile, animated already                */
#define MD_RT_SHADE 13    /* shade (signed) in the low byte, pal high   */
#define MD_RT_STAT 14     /* rotatesprite's dastat, and MD_RTF_*        */
#define MD_RT_CX1 15      /* its clip, inclusive, on the screen         */
#define MD_RT_CY1 16
#define MD_RT_CX2 17
#define MD_RT_CY2 18
#define MD_RT_WORDS 19

#define MD_RTF_VIEWTILE 0x0100 /* the tile is the tilted view's        */

/* ------------------------------------------------------------------ */
/* Limits                                                               */
/* ------------------------------------------------------------------ */

#define MD_MAX_SECTORS 1024  /* MAXSECTORS                               */
#define MD_MAX_WALLS 8192    /* MAXWALLS                                 */
#define MD_MAX_TILES 9216    /* MAXTILES                                 */
#define MD_MAX_PALS 256      /* MAXPALOOKUPS                             */
#define MD_MAX_OVERLAY 1024  /* walls that differ from the pack's, at once */
#define MD_MAX_TSPRITES 256  /* sprites in a frame                       */

/* ------------------------------------------------------------------ */
/* The level pack                                                       */
/* ------------------------------------------------------------------ */
/* Made by the MD from LEVEL's request, MAP's sectors and walls, and the GRP
 * on its card, written to its flash and read there in place.
 * Little-endian; every offset is in bytes from the pack's start and a
 * multiple of 4. The header is the first MD_PACK_HEADER_BYTES. */

#define MD_PACK_MAGIC 0x314B5044UL /* "DPK1" */
#define MD_PACK_VERSION 1
#define MD_PACK_HEADER_BYTES 256

#ifndef __ASSEMBLER__

typedef struct {
  uint32_t magic;
  uint32_t version;
  uint32_t id;
  uint32_t size;       /* bytes in the pack, header included          */
  uint32_t check;      /* a second hash of what it was made from      */
  uint32_t sum;        /* md_sum_value of its bytes after the header  */
  uint32_t numsectors;
  uint32_t numwalls;
  uint32_t sectors;    /* offset: sectortype[numsectors], unpacked     */
  uint32_t walls;      /* offset: walltype[numwalls], unpacked         */
  uint32_t numtiles;   /* the art's tiles: the last ART's end + 1     */
  uint32_t tiles;      /* offset: md_ptile_t[numtiles]                 */
  uint32_t picsiz;     /* offset: uint8_t[numtiles], as the engine's  */
  uint32_t numpalookups; /* shades: PALETTE.DAT's                     */
  uint32_t palookup;   /* offset: pal 0's, numpalookups * 256 bytes   */
  uint32_t remaps;     /* offset: uint8_t[MD_MAX_PALS], each pal's remap
                          + 1 or 0 for none, then the remaps, 256 bytes
                          each: LOOKUP.DAT's, makepalookup's (pal p's
                          shade s, colour c is pal 0's shade s, colour
                          remap[c]) */
  uint32_t numremaps;
  uint32_t transluc;   /* offset: the 65,536-byte translucency table  */
  uint32_t tables;     /* offset: sintable[2048] (int16), then
                          radarang[640] (int16) as TABLES.DAT has them */
  uint32_t parallaxtype;
  uint32_t pskybits;
  int16_t pskyoff[MD_PSKY_MAX];
  uint32_t halved;     /* tiles at half size                          */
  uint32_t dropped;    /* tiles wanted and left out                   */
  uint32_t tilebytes;  /* the art's bytes                             */
  uint32_t wanted;     /* tiles the TT asked for                      */
  uint32_t reserved[31];
} md_pack_header_t;

typedef char md_pack_header_is_256[sizeof(md_pack_header_t) == MD_PACK_HEADER_BYTES ? 1 : -1];

/* A tile: its size, its animation (picanm) and where its columns are:
 * data is their offset in the pack, a multiple of 4, with MD_PT_HALF in
 * its low bits for a tile at half size, which has (w + 1) / 2 columns of
 * (h + 1) / 2, each texel standing for two by two (only tiles of at least
 * 4 by 4 are halved). data 0: the pack hasn't it. */
typedef struct {
  int16_t w, h;
  int32_t anm;   /* picanm                                         */
  uint32_t data;
} md_ptile_t;

#define MD_PT_HALF 0x0001

typedef char md_ptile_is_12[sizeof(md_ptile_t) == 12 ? 1 : -1];

/* ------------------------------------------------------------------ */
/* Value helpers (both endians)                                         */
/* ------------------------------------------------------------------ */

static inline void md_put32(uint16_t *p, uint32_t v) {
  p[0] = (uint16_t)(v & 0xFFFFu);
  p[1] = (uint16_t)(v >> 16);
}

static inline uint32_t md_get32(const uint16_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 16);
}

/* A big-endian long of a raw record: its high word first. */
static inline uint32_t md_get32be(const uint16_t *p) {
  return ((uint32_t)p[0] << 16) | (uint32_t)p[1];
}

/* 4 bytes of Ken's files, little-endian, from any address. */
static inline uint32_t md_le32(const uint8_t *p) {
  return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
         ((uint32_t)p[3] << 24);
}

static inline uint16_t md_le16(const uint8_t *p) {
  return (uint16_t)(p[0] | (p[1] << 8));
}

/* Unpack n bytes carried ST-style (high byte first in each word). */
static inline void md_get_bytes(uint8_t *dst, const uint16_t *src,
                                unsigned n) {
  unsigned i;
  for (i = 0; i + 1u < n; i += 2u) {
    const uint16_t w = src[i >> 1];
    dst[i] = (uint8_t)(w >> 8);
    dst[i + 1u] = (uint8_t)(w & 0xFFu);
  }
  if (i < n) dst[i] = (uint8_t)(src[i >> 1] >> 8);
}

/* The byte a TT reads at offset i of the window is the MD's at i ^ 1. */
#define MD_SWAP_BYTE(i) ((i) ^ 1u)

/* Fletcher's sums over bytes as little-endian 16-bit words (n even):
 * the GRP's directory, and a pack's bytes. Start both at 0; md_sum_value()
 * gives the word. */
typedef struct {
  uint32_t a, b;
} md_sum_t;

static inline void md_sum(md_sum_t *s, const uint8_t *p, unsigned n) {
  uint32_t a = s->a, b = s->b;
  for (; n >= 2u; n -= 2u, p += 2) {
    a += (uint32_t)p[0] | ((uint32_t)p[1] << 8);
    b += a;
  }
  s->a = a;
  s->b = b;
}

/* The same over words, as the TT sums a buffer of them. */
static inline void md_sum_words(md_sum_t *s, const uint16_t *p, unsigned n) {
  uint32_t a = s->a, b = s->b;
  for (; n; n--, p++) {
    a += *p;
    b += a;
  }
  s->a = a;
  s->b = b;
}

static inline uint32_t md_sum_value(const md_sum_t *s) {
  return s->a ^ (s->b << 16) ^ (s->b >> 16);
}

#endif /* __ASSEMBLER__ */

#endif /* DUKE_MD_PROTOCOL_H */
