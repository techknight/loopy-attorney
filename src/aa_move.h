// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The Move screen's core**: which places the room you are in offers,
// and what choosing one does. Touch-screen state 7 in the table at
// 0x020B48E0 (notes\docs\input.md); the list is built at 0x02057968 and
// a choice taken at 0x0205783C.
//
// What is here is everything that does not need a pointer: the list, the
// "seen" marks and the move itself.
//
// **And now the cursor's half too** (D16, 2026-09-22). The Move screen
// makes no pool elements: its hit rectangle is one direct
// `sub_02036C18` at `0x020574E4`, reading a table indexed by how many
// entries the list has (`src\aa_slots.h`). So the targets a cursor snaps
// between are four rectangles from that table, and nothing about this
// screen has to be designed.

#ifndef __AA_MOVE_H__
#define __AA_MOVE_H__

#include <stdint.h>

#include "aa_vm.h"

// src\aa_pointer.h is the cursor's; only the target is needed here.
struct AaPointerTarget;

// Bytes 4..7 of a room record, so four at most.
#define AA_MOVE_SLOTS 4
// An empty slot's id, as the list holds it: the original stores 0 for a
// 0xFF exit and keeps the count elsewhere, so the port keeps the count.
#define AA_MOVE_NONE 0xFFu

// The original's own scratch at 0x0231473C, four halfwords, plus the
// cursor the screen keeps at 0x020CDF24 + 4.
typedef struct AaMove {
	uint8_t place[AA_MOVE_SLOTS];   // the folded location ids
	uint8_t count;                  // how many of them are real
	uint8_t cursor;                 // 0x020CDF24 + 4
} AaMove;

// 0x02057968: build the list from the room you are in, mark anything it
// finds at 2 back down to 1, and put the cursor on the first entry.
void AaMove_List(AaGlobals *g, AaMove *m);

// sub_020569FC's thumbnail loop, as the screen opens: an exit to room 0,
// 1 or 6 marks that place seen, so it shows its picture, not static.
void AaMove_MarkFixed(AaGlobals *g, const AaMove *m);

// The thumbnail sub_020569FC draws for a place: its own, or a later one
// by story progress (place 0 -> 6, 3 -> 0x1B, 0x11 -> 0x1C).
unsigned AaMove_Picture(const AaGlobals *g, unsigned place);

// 0x0205783C: take the entry the cursor is on. Sets the room, fades the
// music out over 20 frames and hands to **game state 4's sub-state 5**,
// "enter a room" -- which is how the reading of that sub-state and the
// reading of this screen met.
//
// Answers 0 and does nothing when the cursor is not on a real entry.
int AaMove_Choose(AaGlobals *g, const AaMove *m);

// The list's own rectangles, for a cursor to snap between: one per real
// entry, from the table Move and Talk share, each carrying its slot as
// its `id`. Answers how many were filled, which is the list's count
// clamped to `cap`.
//
// **The x is Move's** (`AA_SLOT_MOVE_X`), so the places sit at the right
// of the screen beside their thumbnails, which is where the DS puts
// them.
unsigned AaMove_Targets(const AaMove *m, struct AaPointerTarget *out,
                        unsigned cap);

// Put the cursor on the entry the pointer landed on. `on` is
// AaPointer_On's answer -- an index into the targets, not a slot -- so
// this maps it back through their `id`. Ignores -1 and anything out of
// range, so a frame where the cursor is on nothing leaves the list
// alone.
void AaMove_Point(AaMove *m, const struct AaPointerTarget *targets,
                  unsigned count, int on);

#endif
