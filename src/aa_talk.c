// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Talk screen's record search (notes\docs\input.md).
//
//     p = 0x020CE608;
//     while (p[0] != 0xFF) {
//             if (globals[0x68] == p[0]                     // the room
//                 && *(u8 *)(0x020D2C54 + 0x66) == p[1]     // the key
//                 && p[3] == 1)                             // live
//                     break;
//             p += 0x14;
//     }
//
// Three things about it worth keeping.
//
// **It is a linear search from the front**, so the *first* live record
// for a room wins and the order in the table is meaningful. The port
// searches the same way rather than indexing.
//
// **The loop falls out of the bottom on 0xFF with `p` pointing at the
// terminator**, and the original then goes on to use `p` -- so a table
// with no match leaves it reading the terminator's own bytes. The port
// answers -1 instead and makes the caller say what to do, because
// reading a record that is not there is not a behaviour worth
// reproducing faithfully; it is a place the original never reaches.
// If a caller is ever found that does reach it, this is where to look.
//
// **The second key is not identified.** It is a byte at
// 0x020D2C54 + 0x66, and rather than guess, the caller passes it.

#include "aa_talk.h"
#include "aa_pointer.h"
#include "aa_slots.h"

int AaTalk_Find(const AaGlobals *g, unsigned key)
{
	unsigned i;

	for (i = 0; i < AA_TALK_RECORDS; ++i) {
		const uint8_t *p = g->scene->talk[i];

		if (p[AA_TALK_ROOM] == AA_TALK_NONE)
			return -1;              // the table's own end
		if (p[AA_TALK_ROOM] != g->room_index)
			continue;
		if (p[AA_TALK_KEY] != (uint8_t) key)
			continue;
		if (p[AA_TALK_FLAG] != AA_TALK_LIVE)
			continue;
		return (int) i;
	}
	// Unreachable with the tables cases 1-4 use: every one of the eight
	// has its 0xFF inside AA_TALK_RECORDS -- section 1's at record 13
	// of 14, section 11's at 23 of 24 -- so the loop always stops on
	// it. tools/aa_room_gen.py checks that from the ROM rather than
	// leaving it here as a claim.
	//
	// It is worth saying what that check first asked for and had to give
	// up: that the terminator be the table's *last* record. True of all
	// eight, and **false of section 17's**, which ends at record 20 of
	// 32 -- case 5's sections allocate more than they fill. The tidier
	// property was not the one the port leans on.
	return -1;
}

// -- the four topics, and the cursor's half (D16) ------------------------

unsigned AaTalk_Count(const AaGlobals *g, unsigned record)
{
	const uint8_t *p;
	unsigned i, n = 0;

	if (record >= AA_TALK_RECORDS)
		return 0;
	p = g->scene->talk[record];
	for (i = 0; i < AA_TALK_TOPICS; ++i)
		if (p[AA_TALK_FIRST + i] != AA_TALK_NONE)
			++n;
	return n;
}

int AaTalk_Live(const AaGlobals *g, unsigned record, unsigned i)
{
	if (record >= AA_TALK_RECORDS || i >= AA_TALK_TOPICS)
		return 0;
	return g->scene->talk[record][AA_TALK_FIRST + i] != AA_TALK_NONE;
}

unsigned AaTalk_Message(const AaGlobals *g, unsigned record, unsigned i)
{
	const uint8_t *p;

	if (record >= AA_TALK_RECORDS || i >= AA_TALK_TOPICS)
		return 0;
	p = g->scene->talk[record] + AA_TALK_MESSAGE + 2 * i;
	return p[0] | (unsigned) p[1] << 8;     /* the ROM's own byte order */
}

unsigned AaTalk_Targets(const AaGlobals *g, unsigned record,
                        struct AaPointerTarget *out, unsigned cap)
{
	AaPointerTarget *t = (AaPointerTarget *) out;
	unsigned count = AaTalk_Count(g, record);
	const uint8_t *p;
	unsigned i, n = 0;

	if (count == 0)
		return 0;
	p = g->scene->talk[record];
	// **The live ones, in the record's own order.** The layout table is
	// indexed by how many there are, and the screen's own loop walks
	// all four marking each live or dead at `+0x10 + i` -- so a dead
	// topic takes no row and the ones after it move up.
	for (i = 0; i < AA_TALK_TOPICS && n < cap; ++i) {
		int16_t x, y, w, h;

		if (p[AA_TALK_FIRST + i] == AA_TALK_NONE)
			continue;
		if (!AaSlots_Rect(AA_SLOT_TALK_X, count, n, &x, &y, &w, &h))
			break;
		t[n].x = x;
		t[n].y = y;
		t[n].w = w;
		t[n].h = h;
		t[n].id = (int16_t) i;
		++n;
	}
	return n;
}
