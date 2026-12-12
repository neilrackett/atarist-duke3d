/*
 * Copyright (C) 2026 Neil Rackett
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * File: md_arena.h
 * Description: Where the firmware's largest buffers go. The arena is one
 *              block that md_build.c makes a level's pack in, and that
 *              the renderer (r_main.c) carves into the level's sectors,
 *              its walls' overlay and the palookups while frames are
 *              drawn. Some of the renderer's tables live outside .bss,
 *              in RAM that would otherwise go unused.
 *
 * EmuMD has no linker script: there the placements are ordinary .bss, but
 * the arena is the same size, so a level that is made and drawn there is
 * made and drawn on the cartridge too.
 */

#ifndef MD_ARENA_H
#define MD_ARENA_H

#include <stdint.h>

/* The arena's size: md_build.c's table of the art's tiles takes 13 bytes
 * a tile (7,561 tiles at most), the renderer at least 64 KB for the
 * largest level Build allows (r_main.c). */
#define MD_ARENA_BYTES (96u * 1024u)

/* The arena's start, and its size in *size. */
uint8_t *md_arena(uint32_t *size);

/* Placements (memmap_rp.ld): the two holes in the cartridge window the
 * TT never reads (CART_HOLE_A, CART_HOLE_B), and what core 1's stack
 * leaves of SCRATCH_X. The holes are not zeroed at start, so only a
 * buffer that is written before it is read may be in one. */
#ifdef MDFW_VERSION
#define MD_HOLE_A(name)
#define MD_HOLE_B(name)
#define MD_SCRATCH_X(name)
#else
#define MD_HOLE_A(name) __attribute__((section(".cart_hole_a." #name)))
#define MD_HOLE_B(name) __attribute__((section(".cart_hole_b." #name)))
#define MD_SCRATCH_X(name) __attribute__((section(".scratch_x." #name)))
#endif

#endif /* MD_ARENA_H */
