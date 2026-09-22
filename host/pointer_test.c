// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The pad's stand-in for a pointer (decision D16, src\aa_pointer.c).
//
// What is worth falsifying here is not "does it move" but the four
// things the decision actually rests on: that a direction picks the
// **nearest** live target that way and not one behind it; that a list
// which has shrunk cannot leave the cursor on a slot that has gone; that
// the phases are the original's three and the press position is taken on
// the down frame; and that the pan runs only at an edge, only in a room
// wider than the view, and stops at each of the two rest positions.

#include <string.h>

#include "aa_pointer.h"
#include "aa_vm.h"
#include "aa_screen.h"

#include "check.h"

// A column of three, the shape a court-record list or a Move menu has.
static const AaPointerTarget column[3] = {
	{ 0, 0, 256, 32 },
	{ 0, 64, 256, 32 },
	{ 0, 128, 256, 32 },
};

// For "nearest, not merely in that direction". The near one is **off the
// line** and the far one is dead level, so a rule that scored only the
// sideways distance would pick the far one -- which is the mistake this
// is here to catch, and the first version of this table could not,
// because both were level and the tie fell the right way by luck.
static const AaPointerTarget row[3] = {
	{ 0, 80, 32, 32 },
	{ 64, 96, 32, 32 },
	{ 200, 80, 32, 32 },
};

static void Step(AaPointerState *p, const AaPointerTarget *t, unsigned n,
                 unsigned held, unsigned pressed, AaPointer *out)
{
	AaPointer_Step(p, t, n, held, pressed, AA_KEY_A, 0, 0, out);
}

void test_pointer(void)
{
	AaPointerState p;
	AaPointer out;

	// -- the snap picks the nearest in the direction, and nothing behind
	{
		AaPointer_Reset(&p, AA_POINTER_SNAP);
		Step(&p, column, 3, 0, 0, &out);
		CHECK(p.on == 0);               // no target yet -> the first

		Step(&p, column, 3, 0, AA_KEY_DOWN, &out);
		CHECK(p.on == 1);
		Step(&p, column, 3, 0, AA_KEY_DOWN, &out);
		CHECK(p.on == 2);
		// **Nothing below the last one**, so it stays rather than
		// wrapping: the original's lists do not wrap either, they
		// page (src\aa_list.c).
		Step(&p, column, 3, 0, AA_KEY_DOWN, &out);
		CHECK(p.on == 2);
		Step(&p, column, 3, 0, AA_KEY_UP, &out);
		CHECK(p.on == 1);

		// And the cursor is on the target's centre, which is what
		// makes the next direction mean anything.
		CHECK(p.x == 128 && p.y == 80);
	}

	// -- nearest, not merely "in that direction"
	{
		AaPointer_Reset(&p, AA_POINTER_SNAP);
		Step(&p, row, 3, 0, 0, &out);
		CHECK(p.on == 0);
		Step(&p, row, 3, 0, AA_KEY_RIGHT, &out);
		CHECK(p.on == 1);               // not the far one at x 200
	}

	// -- a shrinking list cannot leave the cursor on a slot that has gone
	{
		AaPointer_Reset(&p, AA_POINTER_SNAP);
		Step(&p, column, 3, 0, 0, &out);
		Step(&p, column, 3, 0, AA_KEY_DOWN, &out);
		Step(&p, column, 3, 0, AA_KEY_DOWN, &out);
		CHECK(p.on == 2);
		// The screen frees an element and hands two.
		Step(&p, column, 2, 0, 0, &out);
		CHECK(p.on >= 0 && p.on < 2);
		// ...and a press then lands on a live one.
		Step(&p, column, 2, AA_KEY_A, AA_KEY_A, &out);
		CHECK(out.phase == AA_POINTER_PRESS && p.on < 2);
	}

	// -- the three phases, and the press position taken on the down frame
	{
		AaPointer_Reset(&p, AA_POINTER_SNAP);
		Step(&p, column, 3, 0, 0, &out);
		CHECK(out.phase == AA_POINTER_UP);

		Step(&p, column, 3, AA_KEY_A, AA_KEY_A, &out);
		CHECK(out.phase == AA_POINTER_PRESS);
		CHECK(out.press_x == 128 && out.press_y == 16);

		// Held: the phase changes and **the press position does
		// not**, which is what the two phase-4/1 tests compare
		// against (src\aa_element.h).
		Step(&p, column, 3, AA_KEY_A | AA_KEY_DOWN, AA_KEY_DOWN, &out);
		CHECK(out.phase == AA_POINTER_HELD);
		CHECK(out.press_x == 128 && out.press_y == 16);
		CHECK(p.on == 1);               // it can still move while held

		Step(&p, column, 3, 0, 0, &out);
		CHECK(out.phase == AA_POINTER_RELEASE);
		// Exactly one frame of release, not two.
		Step(&p, column, 3, 0, 0, &out);
		CHECK(out.phase == AA_POINTER_UP);
	}

	// -- free mode travels, clamps, and reports what it is over
	{
		AaPointer_Reset(&p, AA_POINTER_FREE);
		Step(&p, 0, 0, AA_KEY_LEFT, AA_KEY_LEFT, &out);
		CHECK(p.x == AA_VIEW_W / 2 - AA_POINTER_STEP);
		for (int i = 0; i < 200; ++i)
			Step(&p, 0, 0, AA_KEY_LEFT, 0, &out);
		CHECK(p.x == 0);                // clamped, not wrapped
		for (int i = 0; i < 300; ++i)
			Step(&p, 0, 0, AA_KEY_RIGHT, 0, &out);
		CHECK(p.x == AA_VIEW_W - 1);

		AaPointer_Reset(&p, AA_POINTER_FREE);
		Step(&p, column, 3, 0, 0, &out);
		CHECK(p.on == -1);              // 128,96 is between the rows
		for (int i = 0; i < 10; ++i)
			Step(&p, column, 3, AA_KEY_UP, 0, &out);
		CHECK(p.y == AA_VIEW_H / 2 - 10 * AA_POINTER_STEP);
	}

	// -- the pan: only at an edge, only in a wide room, and it rests
	{
		AaPointer_Reset(&p, AA_POINTER_FREE);
		AaPointer_Room(&p, AA_VIEW_W);          // a room that fits
		for (int i = 0; i < 300; ++i)
			Step(&p, 0, 0, AA_KEY_RIGHT, 0, &out);
		CHECK(p.x == AA_VIEW_W - 1 && p.pan == 0);

		// 512 wide: the DS's own far rest is 0x100, which is
		// width - 256 (docs\frame.md, game state 4's [1] and [3]).
		AaPointer_Reset(&p, AA_POINTER_FREE);
		AaPointer_Room(&p, 512);
		CHECK(p.pan_rest == 0x100);
		// Away from the edge it does not pan at all.
		Step(&p, 0, 0, AA_KEY_RIGHT, 0, &out);
		CHECK(p.pan == 0);
		for (int i = 0; i < 300; ++i)
			Step(&p, 0, 0, AA_KEY_RIGHT, 0, &out);
		CHECK(p.x == AA_VIEW_W - 1 && p.pan == 0x100);
		// And the pointer the elements see is in the room's
		// coordinates, which is the pan plus the cursor.
		CHECK(out.x == AA_VIEW_W - 1 + 0x100);
		for (int i = 0; i < 300; ++i)
			Step(&p, 0, 0, AA_KEY_LEFT, 0, &out);
		CHECK(p.x == 0 && p.pan == 0);

		// 384 wide rests at 0x80, the original's other case.
		AaPointer_Reset(&p, AA_POINTER_FREE);
		AaPointer_Room(&p, 384);
		CHECK(p.pan_rest == 0x80);
		for (int i = 0; i < 300; ++i)
			Step(&p, 0, 0, AA_KEY_RIGHT, 0, &out);
		CHECK(p.pan == 0x80);
	}

	// -- a mouse moves the cursor without the pad, which is D1's path
	{
		AaPointer_Reset(&p, AA_POINTER_FREE);
		AaPointer_Step(&p, 0, 0, 0, 0, AA_KEY_A, 20, -10, &out);
		CHECK(p.x == AA_VIEW_W / 2 + 20 && p.y == AA_VIEW_H / 2 - 10);
		AaPointer_Step(&p, 0, 0, AA_KEY_A, AA_KEY_A, AA_KEY_A, 0, 0,
		               &out);
		CHECK(out.phase == AA_POINTER_PRESS);
	}
}
