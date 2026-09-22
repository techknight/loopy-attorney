// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The Talk screen's record search**: which of the section's talk
// records is in force, and the four topics it offers. Touch-screen
// state 8 in the table at 0x020B48E0 (notes\docs\input.md); the search
// is the first thing sub_0205548C does, at 0x020554BC.
//
// The table itself is AaScene.talk -- 0x14-byte records at
// scene + 0x5A8 = 0x020CE608, copied in by the section's entry routine
// beside the room table (tools/aa_room_gen.py's docstring).

#ifndef __AA_TALK_H__
#define __AA_TALK_H__

#include <stdint.h>

#include "aa_vm.h"

// Bytes 4..7 of a record.
#define AA_TALK_TOPICS 4
#define AA_TALK_NONE 0xFFu      // a record's byte 0, ending the table
#define AA_TALK_LIVE 1u         // byte 3, which opcode 37 sets

// A record's fields, by the search that reads them:
//
//     +0  the **room** it belongs to; 0xFF ends the table
//     +1  a second key, matched against *(u8 *)(0x020D2C54 + 0x66) --
//         **not identified**; the caller passes it in rather than this
//         file pretending to know
//     +3  the flag: 1 while the record is live
//     +4..+7  four topic numbers
#define AA_TALK_ROOM  0
#define AA_TALK_KEY   1
#define AA_TALK_FLAG  3
#define AA_TALK_FIRST 4

// 0x020554BC: the first live record for the room the player is in whose
// key matches. -1 when the table runs out, which is what the original's
// loop leaves behind.
int AaTalk_Find(const AaGlobals *g, unsigned key);

#endif
