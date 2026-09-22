// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The four-slot layout the Move and Talk screens share.**
//
// Both screens offer at most four choices -- Move the room's exits, Talk
// the topics -- and both read their hit rectangle out of a table of
// 8-byte records: `x` at `+0` (signed), `y` at `+2`, `w` at `+4`, `h` at
// `+6`. Talk's is at `0x020BC6F4` and Move's at `0x020BC674`, and
// **they are the same table but for x**: `0x01` for Talk, `0x66` for
// Move, so the topics sit at the left of the touch screen and the places
// at the right, beside their thumbnails.
//
// The index is `item + 4 * (count - 1)` -- sixteen records, four groups
// of four -- so the list is **centred by how many entries it has**:
//
//     one    y 0x50
//     two    y 0x34 0x6C
//     three  y 0x28 0x50 0x78
//     four   y 0x20 0x40 0x60 0x80
//
// which is `0x50` for one and then spread evenly either side of it. All
// sixteen are 0x90 x 0x20 -- 144 x 32.
//
// **And x has 8 added at the call**, `add r0, r0, #8` right before
// `sub_02036C18`, in both screens. Transcribed rather than folded into
// the table, because the table is the ROM's and the 8 is the code's.
//
// Read 2026-09-22 from `sub_0205548C`'s and `sub_020569FC`'s hit tests
// (`0x02055C74` and `0x020574E4`); `notes\docs\input.md`.

#ifndef __AA_SLOTS_H__
#define __AA_SLOTS_H__

#include <stdint.h>

#define AA_SLOTS_MAX    4
#define AA_SLOT_W    0x90       // 144, every one of the sixteen
#define AA_SLOT_H    0x20       // 32
#define AA_SLOT_TALK_X 0x01
#define AA_SLOT_MOVE_X 0x66
// The `add r0, r0, #8` both screens do to the table's x before testing.
#define AA_SLOT_X_BIAS 8

// Where slot `item` of a list of `count` sits. 0 when the pair is out of
// range -- the original indexes its table without checking, and the port
// refuses instead, the way opcode 32's room guard does.
//
// `x` is the screen's own (AA_SLOT_TALK_X or AA_SLOT_MOVE_X); the bias
// is added here, so what comes back is what the rectangle test sees.
int AaSlots_Rect(unsigned x, unsigned count, unsigned item,
                 int16_t *rx, int16_t *ry, int16_t *rw, int16_t *rh);

#endif
