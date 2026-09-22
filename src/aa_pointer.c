// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The pad's stand-in for a pointer (decision D16). What is the
// original's and what is this port's is set out in src\aa_pointer.h; the
// short version is that the **pointer record and the pan** are the
// original's and the **cursor** is not, because the DS has a stylus.

#include <stdint.h>

#include "aa_pointer.h"
#include "aa_screen.h"
#include "aa_vm.h"

static int Inside(const AaPointerTarget *t, int x, int y)
{
	return x >= t->x && x < t->x + t->w && y >= t->y && y < t->y + t->h;
}

static void Centre(const AaPointerTarget *t, int *x, int *y)
{
	*x = t->x + t->w / 2;
	*y = t->y + t->h / 2;
}

void AaPointer_Reset(AaPointerState *p, unsigned mode)
{
	p->x = AA_VIEW_W / 2;
	p->y = AA_VIEW_H / 2;
	p->mode = (uint8_t) (mode == AA_POINTER_FREE ? AA_POINTER_FREE
	                                             : AA_POINTER_SNAP);
	p->down = 0;
	p->was_down = 0;
	p->press_x = 0;
	p->press_y = 0;
	p->pan = 0;
	p->pan_rest = 0;
	p->on = -1;
}

void AaPointer_Room(AaPointerState *p, unsigned width)
{
	// The DS's two cases are a 512-wide room resting at 0 and 0x100 and
	// a 384-wide one resting at 0 and 0x80 (docs\frame.md). Both are
	// width - 256, so the rest position is computed rather than looked
	// up, and a room that fits the view has no far rest and no pan.
	p->pan_rest = (int16_t) (width > AA_VIEW_W ? width - AA_VIEW_W : 0);
	if (p->pan > p->pan_rest)
		p->pan = p->pan_rest;
}

int AaPointer_On(const AaPointerState *p)
{
	return p->on;
}

// **The snap.** Among the live targets, the nearest one whose centre
// lies in the direction pressed. Distance along the axis of travel
// counts four times what the sideways distance does, so a list picks its
// own next item rather than jumping to a nearer thing beside it -- which
// is what a column of court-record items or a row of Move places wants.
//
// A target level with the cursor is **not** in any direction: `> 0`
// strictly, so a press never picks the thing it is already on and never
// picks its neighbour by a rounding accident.
static int Snap(const AaPointerTarget *targets, unsigned count,
                int from_x, int from_y, int dx, int dy)
{
	int best = -1;
	long best_score = 0;
	unsigned i;

	for (i = 0; i < count; ++i) {
		int cx, cy, along, across;
		long score;

		Centre(&targets[i], &cx, &cy);
		along = dx ? (cx - from_x) * dx : (cy - from_y) * dy;
		if (along <= 0)
			continue;               // level with it, or behind
		across = dx ? (cy - from_y) : (cx - from_x);
		if (across < 0)
			across = -across;
		score = (long) along * 4 + across;
		if (best < 0 || score < best_score) {
			best = (int) i;
			best_score = score;
		}
	}
	return best;
}

// **The pan, and the only thing that moves it**: the cursor pushing at
// the edge of the view in a room wider than it. Six pixels a frame, the
// original's own rate, and it stops at each of the two rest positions
// rather than anywhere between -- which is what game state 4's `[1]` and
// `[3]` do.
//
// No button is spent, which is the point: the Loopy pad has no shoulder
// buttons and the DS pans on L.
static void Pan(AaPointerState *p, int dx)
{
	if (p->pan_rest == 0)
		return;
	if (dx > 0 && p->x >= AA_VIEW_W - AA_POINTER_MARGIN) {
		p->pan = (int16_t) (p->pan + AA_PAN_STEP);
		if (p->pan > p->pan_rest)
			p->pan = p->pan_rest;
	} else if (dx < 0 && p->x < AA_POINTER_MARGIN) {
		p->pan = (int16_t) (p->pan - AA_PAN_STEP);
		if (p->pan < 0)
			p->pan = 0;
	}
}

void AaPointer_Step(AaPointerState *p, const AaPointerTarget *targets,
                    unsigned count, unsigned held, unsigned pressed,
                    unsigned button, int dx, int dy, AaPointer *out)
{
	int mx = 0, my = 0;

	if (pressed & AA_KEY_LEFT)
		mx = -1;
	else if (pressed & AA_KEY_RIGHT)
		mx = 1;
	else if (pressed & AA_KEY_UP)
		my = -1;
	else if (pressed & AA_KEY_DOWN)
		my = 1;

	if (p->mode == AA_POINTER_SNAP && targets && count) {
		int cx, cy;

		// **The list is rebuilt every frame and nothing is kept
		// between them.** A screen that has just freed an element
		// hands a shorter list, and the cursor lands on a live
		// target or on none -- it cannot be left pointing at a slot
		// that has gone. (A stale list is what two of aa_move.c's
		// own falsifications are about.)
		if (p->on >= (int) count)
			p->on = -1;
		if (p->on < 0) {
			p->on = 0;
		} else if (mx || my) {
			int to;

			Centre(&targets[p->on], &cx, &cy);
			to = Snap(targets, count, cx, cy, mx, my);
			if (to >= 0)
				p->on = (int8_t) to;
		}
		Centre(&targets[p->on], &cx, &cy);
		p->x = (int16_t) cx;
		p->y = (int16_t) cy;
	} else {
		// Free: the cursor travels, and the room pans when it
		// pushes at an edge.
		int held_x = 0, held_y = 0;

		if (held & AA_KEY_LEFT)
			held_x = -1;
		else if (held & AA_KEY_RIGHT)
			held_x = 1;
		if (held & AA_KEY_UP)
			held_y = -1;
		else if (held & AA_KEY_DOWN)
			held_y = 1;
		p->x = (int16_t) (p->x + held_x * AA_POINTER_STEP + dx);
		p->y = (int16_t) (p->y + held_y * AA_POINTER_STEP + dy);
		if (p->x < 0)
			p->x = 0;
		if (p->x >= AA_VIEW_W)
			p->x = AA_VIEW_W - 1;
		if (p->y < 0)
			p->y = 0;
		if (p->y >= AA_VIEW_H)
			p->y = AA_VIEW_H - 1;
		Pan(p, held_x);
		// Whatever the cursor is over, in the **room's** coordinates
		// rather than the view's: a panning room's hotspots are
		// quadrilaterals at their own x, and the pan is how far the
		// view has slid along it.
		p->on = -1;
		if (targets)
			for (unsigned i = 0; i < count; ++i)
				if (Inside(&targets[i], p->x + p->pan, p->y)) {
					p->on = (int8_t) i;
					break;
				}
	}

	// **The three phases, which are the original's.** 1 the frame it
	// goes down, 2 while it stays down, 4 the frame it comes up, 0
	// otherwise -- and the press position is taken on the down frame,
	// because that is what the two phase-4/1 tests compare against
	// (src\aa_element.h).
	p->was_down = p->down;
	p->down = (held & button) != 0;
	if (p->down && !p->was_down) {
		out->phase = AA_POINTER_PRESS;
		p->press_x = p->x;
		p->press_y = p->y;
	} else if (p->down) {
		out->phase = AA_POINTER_HELD;
	} else if (p->was_down) {
		out->phase = AA_POINTER_RELEASE;
	} else {
		out->phase = AA_POINTER_UP;
	}
	out->press_x = (uint16_t) p->press_x;
	out->press_y = (uint16_t) p->press_y;
	out->x = (int16_t) (p->x + p->pan);
	out->y = p->y;
}
