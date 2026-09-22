// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The examine hotspots (src\aa_spot.h).

#include "aa_spot.h"

// sub_020353D8's first twenty instructions, in order.
//
// The box is the cursor offset by the room's scroll origin, less 8 in
// each axis, and then clamped -- and the clamp is the original's own
// arithmetic rather than a clip. See the header.
void AaSpot_Box(int origin_x, int origin_y, int cursor_x, int cursor_y,
                int *x, int *y, int *w, int *h)
{
	int bx = origin_x + cursor_x - AA_SPOT_HALF;
	int by = origin_y + cursor_y - AA_SPOT_HALF;

	if (bx < 0) {
		*w = AA_SPOT_HALF - bx;         // `rsblt r1, r0, #8`
		*x = 0;
	} else {
		*w = AA_SPOT_BOX;
		*x = bx;
	}
	if (by < 0) {
		*h = AA_SPOT_HALF - by;
		*y = 0;
	} else {
		*h = AA_SPOT_BOX;
		*y = by;
	}
}

// (a - b) x (p - b), the z of the cross product. The original does this
// as two multiplies and a compare rather than a subtraction, so an
// overflow would behave differently -- but the operands are screen
// coordinates, at most 511 apart, and 511 * 511 is nowhere near a
// 32-bit edge.
static int Cross(int ax, int ay, int bx, int by, int px, int py)
{
	return (ax - bx) * (py - by) - (ay - by) * (px - bx);
}

int AaSpot_PointIn(const AaSpot *s, int px, int py)
{
	// **The four tests, in the original's order and with its own
	// comparisons.** From q0: the edge to q1 must have the point on or
	// to one side, the edge to q3 on or to the other. From q2, the
	// same pair mirrored. `blt`, `ble`, `bgt`, `bge` -- every branch
	// out is strict, so every accepted case includes equality, and a
	// point on an edge is inside.
	if (Cross(s->x[1], s->y[1], s->x[0], s->y[0], px, py) < 0)
		return 0;
	if (Cross(s->x[3], s->y[3], s->x[0], s->y[0], px, py) > 0)
		return 0;
	if (Cross(s->x[1], s->y[1], s->x[2], s->y[2], px, py) > 0)
		return 0;
	if (Cross(s->x[3], s->y[3], s->x[2], s->y[2], px, py) < 0)
		return 0;
	return 1;
}
