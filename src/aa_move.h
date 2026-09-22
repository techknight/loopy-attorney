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
// "seen" marks and the move itself. Where the cursor goes and how it is
// drawn belong to the screen, which waits on D16.

#ifndef __AA_MOVE_H__
#define __AA_MOVE_H__

#include <stdint.h>

#include "aa_vm.h"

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

// 0x0205783C: take the entry the cursor is on. Sets the room, fades the
// music out over 20 frames and hands to **game state 4's sub-state 5**,
// "enter a room" -- which is how the reading of that sub-state and the
// reading of this screen met.
//
// Answers 0 and does nothing when the cursor is not on a real entry.
int AaMove_Choose(AaGlobals *g, const AaMove *m);

#endif
