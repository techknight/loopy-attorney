// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The Move screen's core (notes\docs\frame.md).
//
//     // 0x02057968, the list
//     p = globals + 0x108 + room * 8 + 4;
//     for (n = 0; n < 4; n++, p++) {
//             d = *p;
//             if (d == 0xFF) { list[n] = 0;  continue; }
//             list[n] = (d < 0x15) ? d : d - 1;
//             if (globals[0x28C + list[n]] == 2) globals[0x28C + list[n]] = 1;
//     }
//     *(u8 *)(0x020CDF24 + 4) = 0;
//
//     // 0x0205783C, the choice
//     sel = *(u8 *)(0x020CDF24 + 4);
//     globals[0x68] = *(u8 *)(globals + 0x108 + room * 8 + 4 + sel);
//     sub_020256B8(0x14);                     // the music fades out
//     globals[8] = 0x504;                     // **state 4, sub-state 5**
//     v = *(s16 *)(0x0231473C + sel * 2);
//     if (globals[0x28C + v] == 0) globals[0x28C + v] = 2;
//
// Two things the port keeps rather than copies.
//
// **The fold's hole.** `(d < 0x15) ? d : d - 1` closes a gap at room 21,
// which is an unused slot in every one of the game's room tables --
// tools/aa_room_gen.py asserts that from the ROM rather than trusting
// it, so 27 locations, not 28. AaRoom_Location is the same expression.
//
// **The empty slot.** The original writes 0 into the list for a 0xFF
// exit and relies on a count kept elsewhere to know it is not a real
// place 0. The port keeps the count itself, in AaMove, because a list
// whose empty entries look exactly like location 0 is the sort of thing
// that reads correctly and draws wrongly.
//
// The count is a **count**, not the last index plus one: that would only
// be right if a room's exits were packed to the front. They are, in
// every table in the ROM -- tools/aa_room_gen.py refuses one where they
// are not -- but counting costs nothing and does not depend on it.

#include "aa_move.h"
#include "aa_pointer.h"
#include "aa_slots.h"
#include "aa_sound.h"
#include "aa_gen/aa_room_gen.h"

#define MOVE_MUSIC_FADE 0x14u           // sub_020256B8(0x14)
#define MOVE_ENTER_ROOM 0x504u          // game state 4, sub-state 5

// globals + 0x28C, three values: 0 a place never offered, 2 one just
// chosen, 1 one seen. The list walks 2 back to 1 and choosing walks 0
// up to 2 (docs\frame.md).
#define PLACE_UNSEEN 0u
#define PLACE_SEEN   1u
#define PLACE_NEW    2u

static unsigned ExitOf(const AaGlobals *g, unsigned slot)
{
	return g->room[g->room_index][4 + slot];
}

void AaMove_List(AaGlobals *g, AaMove *m)
{
	unsigned n;

	m->count = 0;
	m->cursor = 0;
	for (n = 0; n < AA_MOVE_SLOTS; ++n) {
		unsigned d = ExitOf(g, n);
		unsigned id;

		if (d == AA_ROOM_NONE) {
			m->place[n] = AA_MOVE_NONE;
			continue;
		}
		id = AaRoom_Location(d);
		m->place[n] = (uint8_t) id;
		m->count++;
		if (id < AA_PLACES && g->place[id] == PLACE_NEW)
			g->place[id] = PLACE_SEEN;
	}
}

// sub_020569FC's thumbnail loop, 0x02056C04-0x02056DE0, as the screen
// opens. For each live exit it picks the picture by the exit's raw room
// byte d, and three of the rooms are marked seen on the spot:
//
//     switch (d) {
//     case 0:  globals[0x28C + 0] = 1;                    // 0x02056CE8
//              pic = (sub_0201A144(0, 0x2F) || globals[0x69] > 1) ? 6 : 0;
//              break;
//     case 1: case 6:
//              globals[0x28C + d] = 1; pic = d; break;   // 0x02056D28
//     case 3:  pic = globals[0x69] >= 3 ? 0x1B : 3; break;
//     case 0x11: pic = globals[0x69] >= 0xB ? 0x1C : 0x11; break;
//     case 0x16 ... 0x1B: pic = d - 1; break;
//     default: pic = d;
//     }
//
// So the office, the detention centre and place 6 never show static once
// they are offered, however the player first got there. Case 3's
// investigation opens in the office without the Move screen choosing it.
#define MOVE_FLAG_GROUP     0u          // sub_0201A144(0, 0x2F)
#define MOVE_FLAG_OFFICE    0x2Fu

void AaMove_MarkFixed(AaGlobals *g, const AaMove *m)
{
	unsigned n;

	for (n = 0; n < AA_MOVE_SLOTS; ++n) {
		unsigned d;

		if (m->place[n] == AA_MOVE_NONE)
			continue;
		d = ExitOf(g, n);
		if (d == AA_ROOM_NONE)
			continue;
		if ((d == 0u || d == 1u || d == 6u) && d < AA_PLACES)
			g->place[d] = PLACE_SEEN;
	}
}

unsigned AaMove_Picture(const AaGlobals *g, unsigned place)
{
	// The fold's inverse: no table uses room 0x15 (tools/aa_room_gen.py
	// asserts it), so a place from 0x15 up is room place + 1.
	unsigned d = place < 0x15u ? place : place + 1u;

	switch (d) {
	case 0u:
		return (AaGlobals_Flag(g, MOVE_FLAG_GROUP, MOVE_FLAG_OFFICE)
		        || g->section > 1u) ? 6u : 0u;
	case 3u:
		return g->section >= 3u ? 0x1Bu : 3u;
	case 0x11u:
		return g->section >= 0xBu ? 0x1Cu : 0x11u;
	default:
		return (d >= 0x16u && d <= 0x1Bu) ? d - 1u : d;
	}
}

int AaMove_Choose(AaGlobals *g, const AaMove *m)
{
	unsigned sel = m->cursor;
	unsigned d, id;

	if (sel >= AA_MOVE_SLOTS || m->place[sel] == AA_MOVE_NONE)
		return 0;
	d = ExitOf(g, sel);
	if (d == AA_ROOM_NONE)          // the two agree, or the list is stale
		return 0;
	g->room_index = (uint8_t) d;
	AaSound_MusicFadeOut(g->sound, MOVE_MUSIC_FADE);
	g->state = (uint8_t) (MOVE_ENTER_ROOM & 0xFFu);
	g->sub_state = (uint8_t) ((MOVE_ENTER_ROOM >> 8) & 0xFFu);
	g->state_b2 = 0;
	g->state_b3 = 0;
	id = m->place[sel];
	if (id < AA_PLACES && g->place[id] == PLACE_UNSEEN)
		g->place[id] = PLACE_NEW;
	return 1;
}

// -- the cursor's half (D16) --------------------------------------------

unsigned AaMove_Targets(const AaMove *m, struct AaPointerTarget *out,
                        unsigned cap)
{
	AaPointerTarget *t = (AaPointerTarget *) out;
	unsigned n = 0, i;

	// **Only the real entries.** The list's `count` is what the
	// original's layout table is indexed by, and a slot past it has no
	// rectangle in the ROM at all -- the records past each group's
	// count are zero (src\aa_slots.h). A cursor that could land on one
	// would be sitting on something the DS cannot tap.
	for (i = 0; i < AA_MOVE_SLOTS && n < cap; ++i) {
		int16_t x, y, w, h;

		if (m->place[i] == AA_MOVE_NONE)
			continue;
		if (!AaSlots_Rect(AA_SLOT_MOVE_X, m->count, n, &x, &y, &w,
		                  &h))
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

void AaMove_Point(AaMove *m, const struct AaPointerTarget *targets,
                  unsigned count, int on)
{
	const AaPointerTarget *t = (const AaPointerTarget *) targets;

	if (on < 0 || (unsigned) on >= count)
		return;                 // on nothing: the list is left alone
	if (t[on].id < 0 || t[on].id >= AA_MOVE_SLOTS)
		return;
	m->cursor = (uint8_t) t[on].id;
}
