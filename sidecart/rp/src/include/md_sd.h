/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * File: md_sd.h
 * Description: The SD card (md_sd.c): the copy of the TT's GRP, which
 *              the packs are made from, the level's map, and the packs
 *              made before.
 */

#ifndef MD_SD_H
#define MD_SD_H

#include <stdbool.h>
#include <stdint.h>

#include "md_pack.h"
#include "duke_md_protocol.h"

/* At start: whether the card is mounted. */
void md_sd_init(bool mounted);
bool md_sd_ok(void);

/* HELLO: the TT's GRP, from its buffer, looked for on the card. The
 * MD_ERR_* bits, and *ok 1 if it is there and the same as the TT's. */
uint16_t md_sd_hello(const uint16_t *paks, uint32_t words, uint16_t *ok,
                     char *why, unsigned whysize);
bool md_sd_paks_ok(void);

/* The GRP's identity (pak 0), for the packs' keys: its files, size,
 * directory's offset and directory's sum. False past the last. */
bool md_sd_pak_ident(unsigned i, uint32_t ident[4]);

/* GRP_WRITE: a chunk of the TT's GRP (pak 0); publishes MD_ST_COPY_*. */
void md_sd_copy(uint32_t offset, uint32_t size, unsigned pak,
                const uint16_t *words, uint32_t len);

/* len bytes at pos in pak; false if they can't be read. */
bool md_sd_read(unsigned pak, uint32_t pos, void *dst, uint32_t len);
void md_sd_close(void);

/* MAP: a part of the level's sectors and walls (first, of total words),
 * into a file on the card; the first
 * part starts it. md_sd_map_ok: whether all of it came, and is this
 * map's; md_sd_map_read: len of its bytes at pos. */
void md_sd_map_write(uint32_t first, uint32_t total, const uint16_t *words,
                     uint32_t n);
bool md_sd_map_ok(uint32_t numsectors, uint32_t numwalls, uint32_t sum);
bool md_sd_map_read(uint32_t pos, void *dst, uint32_t len);

/* The packs on the card go if they were made under another stamp: by
 * another firmware, or from other paks (md_build.c's key). */
void md_sd_cache_stamp(uint32_t stamp);

/* The pack made before with this id and check, from the card into the
 * flash: true if it was there, and now is in the flash. */
bool md_sd_pack_load(uint32_t id, uint32_t check, md_progress_t progress);

/* The pack in flash, to the card for next time. */
void md_sd_pack_save(md_progress_t progress);

#endif /* MD_SD_H */
