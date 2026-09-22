// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The examine hotspots (src\aa_spot.h).

#include <stddef.h>

#include "aa_spot.h"
#include "aa_gen/aa_spot_gen.h"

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

// Is `v` between 0 and `den` inclusive, in whichever direction `den`
// points? The original writes this twice, once for each parameter, as
// two mirrored runs of compares -- `den > 0 && 0 <= v && v <= den`, or
// `den < 0 && den <= v && v <= 0`. One helper here, the same answer.
static int Between(int v, int den)
{
	if (den > 0)
		return v >= 0 && v <= den;
	return v <= 0 && v >= den;
}

int AaSpot_SegCross(int a0x, int a0y, int a1x, int a1y,
                    int b0x, int b0y, int b1x, int b1y)
{
	// The original's own differences, and its own direction: it takes
	// a0 - a1 rather than a1 - a0, which flips both the denominator
	// and the numerators together and so cancels. Transcribed the way
	// round it has them.
	int dax = a0x - a1x, day = a0y - a1y;
	int dbx = b0x - b1x, dby = b0y - b1y;
	int den = dax * dby - day * dbx;
	int ex, ey, t, u;

	// **Parallel is not a crossing**, collinear or not. `subs` then
	// `beq`: the routine leaves here with 0.
	if (den == 0)
		return 0;
	ex = a1x - b1x;
	ey = a1y - b1y;
	t = ey * dbx - ex * dby;
	u = ey * dax - ex * day;
	return Between(t, den) && Between(u, den);
}

int AaSpot_BoxIn(const AaSpot *s, int x, int y, int w, int h)
{
	// The box as a quad, in the same order a hotspot uses: the
	// original builds exactly this on its stack before the edge loop.
	const int bx[4] = { x, x + w, x + w, x };
	const int by[4] = { y, y, y + h, y + h };
	unsigned i, j;

	// The cheap accept, and it is the box's **first** corner only.
	if (AaSpot_PointIn(s, x, y))
		return 1;
	// Sixteen edge pairs: the quad's four against the box's four, the
	// closing edge of each written out separately in the original and
	// folded into the modulo here.
	for (i = 0; i < 4; ++i)
		for (j = 0; j < 4; ++j)
			if (AaSpot_SegCross(s->x[i], s->y[i],
			                    s->x[(i + 1) & 3], s->y[(i + 1) & 3],
			                    bx[j], by[j],
			                    bx[(j + 1) & 3], by[(j + 1) & 3]))
				return 1;
	return 0;
}

// -- the room's table ---------------------------------------------------

const AaSpot *AaSpot_Table(unsigned section, unsigned room,
                           unsigned *count)
{
	unsigned i;

	for (i = 0; i < AA_SPOT_ROOMS; ++i)
		if (aa_spot_room[i].section == section
		    && aa_spot_room[i].room == room) {
			*count = aa_spot_room[i].count;
			// The generated record is this struct, field for
			// field; src/aa_spot.h and the generator's header
			// are written to match and the check below says so.
			return (const AaSpot *)
			       &aa_spot_rec[aa_spot_room[i].first];
		}
	*count = 0;
	return 0;
}

// The two layouts have to agree, and a comment saying so is not a
// check. This is: a negative array size if ever they drift.
typedef char aa_spot_layout_check[
	(sizeof(AaSpot) == sizeof(AaSpotRec)
	 && offsetof(AaSpot, kind) == offsetof(AaSpotRec, kind)
	 && offsetof(AaSpot, flag) == offsetof(AaSpotRec, flag)
	 && offsetof(AaSpot, x) == offsetof(AaSpotRec, x)
	 && offsetof(AaSpot, y) == offsetof(AaSpotRec, y)) ? 1 : -1];

int AaSpot_At(unsigned section, unsigned room, int origin_x, int origin_y,
              int cursor_x, int cursor_y)
{
	unsigned count = 0;
	const AaSpot *t = AaSpot_Table(section, room, &count);
	int x, y, w, h;
	unsigned i;

	if (!t)
		return -1;
	AaSpot_Box(origin_x, origin_y, cursor_x, cursor_y, &x, &y, &w, &h);
	// **First in table order**, which is sub_020353D8's: it walks
	// forward and stops at its first hit, so two hotspots that overlap
	// are decided by the table rather than by which is nearer.
	for (i = 0; i < count; ++i)
		if (AaSpot_BoxIn(&t[i], x, y, w, h))
			return (int) i;
	return -1;
}
