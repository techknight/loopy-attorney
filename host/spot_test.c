// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The examine hotspots (src\aa_spot.c): the cursor's box and the
// point-in-quadrilateral test, against sub_020353D8 and sub_0201A2CC.

#include <string.h>

#include "aa_spot.h"
#include "aa_gen/aa_spot_gen.h"
#include "aa_pointer.h"
#include "aa_screen.h"
#include "aa_vm.h"

#include "check.h"

// A hotspot out of the report, so the numbers are the game's:
// `(8,146)-(62,176)  and if I'm not mistaken,` -- section 1, room 3,
// scene 0x27 (tools/aa_spot_report.py). Upright, which nearly all of them
// are, so its four points are the corners in q0 q1 q2 q3 order.
static void Upright(AaSpot *s, int x0, int y0, int x1, int y1)
{
	memset(s, 0, sizeof *s);
	s->kind = AA_SPOT_PLAIN;
	s->x[0] = (int16_t) x0; s->y[0] = (int16_t) y0;
	s->x[1] = (int16_t) x1; s->y[1] = (int16_t) y0;
	s->x[2] = (int16_t) x1; s->y[2] = (int16_t) y1;
	s->x[3] = (int16_t) x0; s->y[3] = (int16_t) y1;
}

void test_spot(void)
{
	AaSpot s;
	int x, y, w, h;

	// -- the point in an upright hotspot
	Upright(&s, 8, 146, 62, 176);
	CHECK(AaSpot_PointIn(&s, 30, 160) == 1);        // well inside

	// **Every edge is inclusive**, which is the opposite of the
	// element pool's rectangle a few hundred bytes away in the same
	// ROM. All four corners and all four edges are inside.
	CHECK(AaSpot_PointIn(&s, 8, 146) == 1);
	CHECK(AaSpot_PointIn(&s, 62, 146) == 1);
	CHECK(AaSpot_PointIn(&s, 62, 176) == 1);
	CHECK(AaSpot_PointIn(&s, 8, 176) == 1);
	CHECK(AaSpot_PointIn(&s, 30, 146) == 1);        // on the top edge
	CHECK(AaSpot_PointIn(&s, 8, 160) == 1);         // on the left

	// ...and one step out on each side is not.
	CHECK(AaSpot_PointIn(&s, 7, 160) == 0);
	CHECK(AaSpot_PointIn(&s, 63, 160) == 0);
	CHECK(AaSpot_PointIn(&s, 30, 145) == 0);
	CHECK(AaSpot_PointIn(&s, 30, 177) == 0);

	// -- **a slanted quad**, which is why this is not a rectangle test.
	// A parallelogram leaning right: the top edge runs from (10,0) to
	// (50,0) and the bottom from (30,40) to (70,40).
	{
		AaSpot q;

		memset(&q, 0, sizeof q);
		q.x[0] = 10; q.y[0] = 0;
		q.x[1] = 50; q.y[1] = 0;
		q.x[2] = 70; q.y[2] = 40;
		q.x[3] = 30; q.y[3] = 40;

		// Down the middle, which leans with it.
		CHECK(AaSpot_PointIn(&q, 30, 0) == 1);
		CHECK(AaSpot_PointIn(&q, 50, 40) == 1);
		// **The corners of its bounding box are outside**, which an
		// axis-aligned test would call inside -- the point of the
		// whole exercise.
		CHECK(AaSpot_PointIn(&q, 10, 40) == 0);
		CHECK(AaSpot_PointIn(&q, 70, 0) == 0);
		// The slanted sides, on and just off.
		CHECK(AaSpot_PointIn(&q, 20, 20) == 1);         // on the left
		CHECK(AaSpot_PointIn(&q, 19, 20) == 0);
		CHECK(AaSpot_PointIn(&q, 60, 20) == 1);         // on the right
		CHECK(AaSpot_PointIn(&q, 61, 20) == 0);
	}

	// -- the cursor's box, and the clamp that is not a clip
	AaSpot_Box(0, 0, 100, 100, &x, &y, &w, &h);
	CHECK(x == 92 && y == 92 && w == AA_SPOT_BOX && h == AA_SPOT_BOX);

	// The room's scroll origin moves it, which is how a panning room's
	// hotspots are reached at their own x.
	AaSpot_Box(0x100, 0, 100, 100, &x, &y, &w, &h);
	CHECK(x == 0x100 + 92 && w == AA_SPOT_BOX);

	// **Against the left edge.** A cursor at 5 puts the box's left at
	// -3; a clip would leave it 13 wide, and the original leaves it
	// **11** -- `8 - (-3)`. Transcribed, not corrected.
	AaSpot_Box(0, 0, 5, 100, &x, &y, &w, &h);
	CHECK(x == 0 && w == 11);
	CHECK(w != 13);                 // the clip this is *not*

	// At exactly 8 the box starts at 0 and keeps its full width, so
	// the odd arm begins one pixel further in.
	AaSpot_Box(0, 0, 8, 100, &x, &y, &w, &h);
	CHECK(x == 0 && w == AA_SPOT_BOX);
	AaSpot_Box(0, 0, 7, 100, &x, &y, &w, &h);
	CHECK(x == 0 && w == 9);

	// The top edge does the same, independently of x.
	AaSpot_Box(0, 0, 100, 5, &x, &y, &w, &h);
	CHECK(y == 0 && h == 11 && x == 92 && w == AA_SPOT_BOX);

	// **And the clamp is not even monotonic**, which is the part I got
	// wrong writing this test and the code got right. `w = 8 - bx`
	// *grows* as the box goes further off the edge, so:
	//
	//     cursor 8 -> bx  0 -> w 16   (the other arm)
	//     cursor 7 -> bx -1 -> w  9   <- the narrowest it ever is
	//     cursor 4 -> bx -4 -> w 12
	//     cursor 0 -> bx -8 -> w 16   (as wide as an unclamped box)
	//
	// So the cursor's reach dips to 9 just inside the left edge and
	// comes back to 16 at the edge itself. Whatever that is, it is the
	// original's, and `tools/aa_spot_report.py`'s edge list has to be
	// judged against it rather than against a clip.
	AaSpot_Box(0, 0, 4, 100, &x, &y, &w, &h);
	CHECK(x == 0 && w == 12);
	AaSpot_Box(0, 0, 0, 0, &x, &y, &w, &h);
	CHECK(x == 0 && y == 0 && w == AA_SPOT_BOX && h == AA_SPOT_BOX);

	// -- the segments (sub_020228D0)
	// A plain crossing, and the same pair pulled apart.
	CHECK(AaSpot_SegCross(0, 0, 10, 10, 0, 10, 10, 0) == 1);
	CHECK(AaSpot_SegCross(0, 0, 4, 4, 6, 10, 10, 6) == 0);
	// **Touching at an endpoint counts**: both parameters are tested
	// inclusively.
	CHECK(AaSpot_SegCross(0, 0, 10, 10, 10, 10, 20, 0) == 1);
	CHECK(AaSpot_SegCross(0, 0, 10, 10, 5, 5, 20, 0) == 1);
	// **Parallel is never a crossing, even collinear and overlapping**
	// -- the denominator is zero and it leaves at once. This is the one
	// that matters for upright hotspots against an upright box.
	CHECK(AaSpot_SegCross(0, 0, 10, 0, 0, 5, 10, 5) == 0);
	CHECK(AaSpot_SegCross(0, 0, 10, 0, 5, 0, 20, 0) == 0);

	// -- the whole test (sub_02022748)
	Upright(&s, 8, 146, 62, 176);
	// The box's own corner inside, which is the cheap accept.
	CHECK(AaSpot_BoxIn(&s, 20, 150, 16, 16) == 1);
	// Well away.
	CHECK(AaSpot_BoxIn(&s, 100, 20, 16, 16) == 0);
	// **A box overlapping a corner without its own top-left inside**:
	// the corner test fails and the edges are what catch it.
	CHECK(AaSpot_PointIn(&s, 0, 140) == 0);
	CHECK(AaSpot_BoxIn(&s, 0, 140, 16, 16) == 1);
	// Just short of the same corner, on both axes.
	CHECK(AaSpot_BoxIn(&s, 0, 120, 16, 16) == 0);

	// **The gap the original has, kept**: a hotspot wholly inside the
	// cursor's box crosses no edge and does not hold the box's corner,
	// so it is not found. Nothing in cases 1-4 is this small, and the
	// port does not improve on it.
	{
		AaSpot tiny;

		Upright(&tiny, 20, 20, 24, 24);
		CHECK(AaSpot_PointIn(&tiny, 16, 16) == 0);
		CHECK(AaSpot_BoxIn(&tiny, 16, 16, 16, 16) == 0);
	}

	// -- the baked tables, against the ROM's own data
	{
		const AaSpot *t;
		unsigned n = 99, rooms = 0, i;

		// Nothing installed answers nothing rather than somebody
		// else's -- most rooms are like this.
		t = AaSpot_Table(AA_SPOT_NONE, &n);
		CHECK(t == 0 && n == 0);
		t = AaSpot_Table(AA_SPOT_TABLES, &n);
		CHECK(t == 0 && n == 0);

		// **Every baked table is findable and every record is a real
		// quadrilateral**: non-empty, and inside the widest room the
		// game has (512 x 192).
		for (i = 0; i < AA_SPOT_TABLES; ++i) {
			unsigned count = 0, k;

			t = AaSpot_Table(i, &count);
			CHECK(t != 0);
			CHECK(count == aa_spot_table[i].count);
			CHECK(count > 0);
			++rooms;
			for (k = 0; k < count; ++k) {
				int lo = t[k].x[0], hi = t[k].x[0];
				int j;

				for (j = 1; j < 4; ++j) {
					if (t[k].x[j] < lo) lo = t[k].x[j];
					if (t[k].x[j] > hi) hi = t[k].x[j];
				}
				CHECK(lo >= 0 && hi <= 512);
				// A quad with no width could never be hit.
				CHECK(hi > lo);
				// The kind is one the walker understands --
				// 0xFF ends a table and must never be baked.
				CHECK(t[k].kind == AA_SPOT_PLAIN
				      || t[k].kind == AA_SPOT_CONDITIONAL);
			}
		}
		CHECK(rooms == AA_SPOT_TABLES);

		// **And the cursor finds one**, which is the whole chain:
		// take the first baked table, aim at its first hotspot's
		// middle, and the walker answers a hotspot.
		{
			unsigned count = 0;
			int cx, cy, got;

			t = AaSpot_Table(0, &count);
			cx = (t[0].x[0] + t[0].x[2]) / 2;
			cy = (t[0].y[0] + t[0].y[2]) / 2;
			got = AaSpot_At(0, 0, 0, cx, cy);
			CHECK(got >= 0 && (unsigned) got < count);
			// Far outside the room finds nothing.
			CHECK(AaSpot_At(0, 0, 0, 0, 0) >= -1);
		}

		// **Examine driven from the pad**, which is the other half of
		// D16 and the second screen to run end to end:
		//
		//     AaPointer_Step (free) -> AaSpot_At
		//
		// A panning room, so the pan is exercised too: section 1
		// room 1 is scene 0x00, 512 wide, 12 hotspots
		// (tools/aa_spot_report.py).
		{
			AaPointerState p;
			AaElements el;
			unsigned count = 0;
			int wide = 0, k, found = -1;

			// The table section 1 room 1 installs whatever its
			// flags say (`tools/aa_section_gen.py --dump`: both
			// branches end in `spots 0x5`); vm_test checks that
			// the tree really names it.
			t = AaSpot_Table(5, &count);
			CHECK(t != 0 && count > 0);
			for (k = 0; (unsigned) k < count; ++k) {
				int j;

				for (j = 0; j < 4; ++j)
					if (t[k].x[j] > 256)
						wide = 1;
			}
			CHECK(wide == 1);       // it really is a panning room

			memset(&el, 0, sizeof el);
			AaPointer_Reset(&p, AA_POINTER_FREE);
			AaPointer_Room(&p, 512);
			CHECK(p.pan_rest == 0x100);

			// Hold right until the room has panned all the way.
			for (k = 0; k < 400; ++k)
				AaPointer_Step(&p, 0, 0, AA_KEY_RIGHT, 0,
				               AA_KEY_A, 0, 0, &el.pointer);
			CHECK(p.pan == 0x100);

			// The pointer the hotspots see is in the **room's**
			// coordinates, so the far half is now reachable.
			CHECK(el.pointer.x > 256);

			// Sweep the panned view and find at least one of the
			// room's hotspots, which is the whole chain working.
			for (k = 0; k < AA_VIEW_H && found < 0; ++k) {
				int c;

				for (c = 0; c < 256; ++c) {
					found = AaSpot_At(5, p.pan, 0, c, k);
					if (found >= 0)
						break;
				}
			}
			CHECK(found >= 0);
		}
	}
}
