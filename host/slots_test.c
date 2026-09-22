// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The four-slot layout Move and Talk share (src\aa_slots.c), against the
// ROM's own table at 0x020BC674 and 0x020BC6F4.

#include "aa_slots.h"
#include "aa_pointer.h"

#include "check.h"

void test_slots(void)
{
	int16_t x, y, w, h;

	// **The ROM's sixteen records**, group by group. A list of one is
	// centred; the rest spread either side of the same 0x50.
	static const uint8_t want[4][4] = {
		{ 0x50, 0, 0, 0 },
		{ 0x34, 0x6C, 0, 0 },
		{ 0x28, 0x50, 0x78, 0 },
		{ 0x20, 0x40, 0x60, 0x80 },
	};
	for (unsigned count = 1; count <= AA_SLOTS_MAX; ++count)
		for (unsigned i = 0; i < count; ++i) {
			CHECK(AaSlots_Rect(AA_SLOT_TALK_X, count, i,
			                   &x, &y, &w, &h) == 1);
			CHECK(y == want[count - 1][i]);
			CHECK(w == AA_SLOT_W && h == AA_SLOT_H);
		}

	// **The two screens differ by x and by nothing else**, which is the
	// whole reason this table is shared.
	CHECK(AaSlots_Rect(AA_SLOT_TALK_X, 3, 1, &x, &y, &w, &h) == 1);
	CHECK(x == AA_SLOT_TALK_X + AA_SLOT_X_BIAS && y == 0x50);
	CHECK(AaSlots_Rect(AA_SLOT_MOVE_X, 3, 1, &x, &y, &w, &h) == 1);
	CHECK(x == AA_SLOT_MOVE_X + AA_SLOT_X_BIAS && y == 0x50);
	// The bias is the code's `add r0, r0, #8`, not the table's, so it
	// lands on both screens alike: Talk at 9, Move at 110.
	CHECK(AA_SLOT_TALK_X + AA_SLOT_X_BIAS == 9);
	CHECK(AA_SLOT_MOVE_X + AA_SLOT_X_BIAS == 110);
	// And a slot is 144 wide, so Move's runs to 254 -- inside the
	// screen, which is the check that the bias goes on rather than off.
	CHECK(AA_SLOT_MOVE_X + AA_SLOT_X_BIAS + AA_SLOT_W == 254);

	// The guard the original has not got: a count or an item out of
	// range is refused rather than read past the table.
	CHECK(AaSlots_Rect(AA_SLOT_TALK_X, 0, 0, &x, &y, &w, &h) == 0);
	CHECK(AaSlots_Rect(AA_SLOT_TALK_X, 5, 0, &x, &y, &w, &h) == 0);
	CHECK(AaSlots_Rect(AA_SLOT_TALK_X, 2, 2, &x, &y, &w, &h) == 0);
	CHECK(AaSlots_Rect(AA_SLOT_TALK_X, 1, 1, &x, &y, &w, &h) == 0);

	// **A list's slots never overlap**, which is what makes them four
	// separate targets: each is 32 tall and the closest pair is 32
	// apart.
	for (unsigned count = 2; count <= AA_SLOTS_MAX; ++count) {
		int16_t py = 0;

		for (unsigned i = 0; i < count; ++i) {
			int16_t yy;

			AaSlots_Rect(AA_SLOT_TALK_X, count, i, &x, &yy, &w,
			             &h);
			if (i)
				CHECK(yy - py >= AA_SLOT_H);
			py = yy;
		}
	}

	// And they fit the touch screen the DS reads them on: 192 tall.
	CHECK(0x80 + AA_SLOT_H == 160);
}
