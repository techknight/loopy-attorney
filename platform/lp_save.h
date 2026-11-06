// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// Battery-backed save RAM.
//

#ifndef __LP_SAVE_H__
#define __LP_SAVE_H__

#include <stdint.h>

// The cartridge's save RAM the header declares (the Makefile's SRAMSIZE,
// 32 KB: what the blocks below need, and the Floopy Drive programs a
// smaller one faster). Every block's end is checked against it when the
// game is built (platform/lp_port.c, platform/lp_game.c).
#ifndef LP_SRAM_BYTES
#define LP_SRAM_BYTES (32 * 1024)
#endif

// Fixed block offsets within SRAM: one block, the port's save record
// (platform/lp_port.c: the part, the progress and the places a
// section-end save keeps; notes\docs\save.md, decision D24).
#define LP_SAVE_OFF_RECORD 0x0000
// The suspended game's image (platform/lp_game.c, decision D24 B): its
// blocks one after another from here, about 15 KB.
#define LP_SAVE_OFF_SUSPEND 0x0100
// Scratch for what Start takes that the image is written from later (the
// sprites' state): its own place, so a Start answered No leaves a saved
// image whole. RAM has not got the room. Past the image's end, before the
// settings. (It was at 0x8000 while the header declared 128 KB; nothing
// stays in it between one Start and the next.)
#define LP_SAVE_OFF_STAGING 0x7000
// The port's settings (the title's Settings, platform/lp_port.c), the
// last block.
#define LP_SAVE_OFF_SETTINGS 0x7F00

// Each block's own header in front of its bytes (the magic and the
// length, padded): a block of n bytes takes LP_SAVE_BLOCK_HEAD + n.
#define LP_SAVE_BLOCK_HEAD 8u

// Returns 0 (dst untouched) unless a block of exactly this length was
// previously written at this offset.
int LP_SaveRead(uint32_t offset, void *dst, uint16_t len);
// Whether a block of exactly this length is there, without reading it.
int LP_SaveHas(uint32_t offset, uint16_t len);
// A block copied whole, header and all, from one place to another in the
// save RAM; 0 when there is no such block at `from`.
int LP_SaveCopy(uint32_t to, uint32_t from, uint16_t len);
void LP_SaveWrite(uint32_t offset, const void *src, uint16_t len);

#endif
