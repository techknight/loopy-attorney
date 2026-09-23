// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The investigation's per-section code** (notes\docs\frame.md, "Game
// state 4"). Game state 4 hands each section three routines from three
// tables at 0x020B421C, 0x020B444C and 0x020B44D8:
//
//   A  enter the investigation: copy the section's room table and its
//      Talk table in, and name the room it starts in;
//   B  enter a room: clear the hotspot list, then a tree of story-flag
//      tests per room choosing the first-visit message, the character
//      standing there, the music, and **which hotspot table to install**;
//   C  once a frame: two rooms in the whole game do anything here.
//
// A is data and tools/aa_room_gen.py bakes it. B and C are code -- eight
// routines of 1.1 to 2.4 KB -- but code with a vocabulary of seven calls
// and plain flag tests, so tools/aa_section_gen.py walks them
// symbolically, forks at every flag, and bakes each room's decision tree
// as the bytecode below; this file interprets it, calling the same
// helpers the routines call:
//
//     sub_02028878(msg, flag)   MSG      sub_0202884C   MSGQ
//     sub_02025874(track)       MUSIC    sub_020288A8   CHAR
//     sub_02022328(id)          OBJECT   sub_0201A170   SETFLAG
//     sub_02007498(t, list, n)  SPOTS    sub_0200744C   CLEAR
//     sub_0201A144(group, n)    TEST
//
// The list the original copies a table into (0x020CE888, 0x280 bytes) is
// not a buffer here: the port keeps **which** table is installed and
// src/aa_spot.c reads the baked one.

#ifndef __AA_SECTION_H__
#define __AA_SECTION_H__

#include <stdint.h>

#include "aa_vm.h"

// The bytecode. TEST is followed by the then-branch, which ends with its
// own END, and the else-branch follows that; the 16-bit length skips the
// then-branch.
#define AA_SEC_END     0
#define AA_SEC_TEST    1        // group, bit, len lo, len hi
#define AA_SEC_CLEAR   2
#define AA_SEC_SPOTS   3        // table lo, hi
#define AA_SEC_MSG     4        // message lo, hi, flag
#define AA_SEC_MSGQ    5        // the same, no music stop
#define AA_SEC_MUSIC   6        // track
#define AA_SEC_CHAR    7        // who lo, hi, talk lo, hi, idle lo, hi
#define AA_SEC_OBJECT  8        // id
#define AA_SEC_SETFLAG 9        // group, bit, value

// A (sec01_a and its siblings): the section's rooms into globals + 0x108,
// its Talk records into scene + 0x5A8, and globals[0x68] the start room.
// 0 when the section has no investigation (cases 1-4: every even one).
int AaSection_Enter(AaGlobals *g, unsigned section);

// B (sec01_b ...): "enter a room", from game state 4's [0] and [5].
// 0 when there is no tree for the room -- a section outside cases 1-4,
// or a room past its table -- which the caller treats as a trap.
int AaSection_Room(AaCtx *ctx, AaGlobals *g, unsigned section, unsigned room);

// C (sec03_c, sec09_c): once a frame, from game state 4 in every
// sub-state but 5. Most rooms have nothing here and answer 1 anyway.
int AaSection_Frame(AaCtx *ctx, AaGlobals *g, unsigned section, unsigned room);
// The game state a part begins in, 3 or 4, from the table game state
// 10's sub-state 5 (0x02027198) indexes by the part; 0 past the table.
unsigned AaSection_PartState(unsigned part);

// Run one tree at `code`; exposed so a test can hand it a tree of its
// own. Returns 0 on a byte the interpreter does not know.
int AaSection_Run(AaCtx *ctx, AaGlobals *g, const uint8_t *code);

#endif
