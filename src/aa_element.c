// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The interface element engine: sub_02036A64, sub_020369E4,
// sub_0203699C and the three hit tests sub_02036AE0 dispatches
// (notes\docs\input.md).
//
// ## The rectangle is open at both ends
//
// All three tests compare the same way, and it is not the way a
// rectangle test is usually written. sub_02036BA4, on the x axis:
//
//     cmp r0, lr;  bhs fail      // x     >= press_x  -> miss
//     add r0, r0, r2             // x + w
//     cmp lr, r0;  bge fail      // press_x >= x + w  -> miss
//
// so a hit needs **`x < press_x` and `press_x < x + w`**, strictly at
// both ends: a point exactly on the left edge misses, and so does one
// exactly on the right. The y axis is the same. That is transcribed
// rather than corrected -- the port's job is to be wrong in the same
// places -- and it matters, because the screens' rectangles are given
// as (x, y, w, h) with x and y on the boundary: `sub_02036BA4(0, 0,
// 0x100, 0xC0)`, game state 7's "is the pointer anywhere on this
// screen", misses the pointer at x = 0 exactly.
//
// ## Which phases each kind takes
//
// The three routines differ **only** in that, and in which pair of
// coordinates they read:
//
//     kind 0  sub_02036C18  phase 4       press_x, press_y  unsigned
//     kind 1  sub_02036BA4  phase 4 or 1  press_x, press_y  unsigned
//     kind 2  sub_02036B3C  phase 2       x, y              signed
//
// -- a tap, a tap or a press, and a drag.

#include "aa_element.h"

// -- the pieces ---------------------------------------------------------
//
// sub_02037A80, sub_02037A54, sub_02037A0C and sub_02037AB8, all on the
// 69 bytes at sl + 0xE38. Together they are the whole drawing model:
// each of sub_02037B50's 36 layouts is "remember, want nothing, want
// exactly these", and the engine catches up.

void AaPiece_Remember(AaPieces *p)
{
	unsigned n;

	for (n = 0; n < AA_PIECES; ++n) {
		if (p->flags[n] & AA_PIECE_WANTED)
			p->flags[n] |= AA_PIECE_BEFORE;
		else
			p->flags[n] &= (uint8_t) ~AA_PIECE_BEFORE;
	}
}

void AaPiece_WantNone(AaPieces *p)
{
	unsigned n;

	for (n = 0; n < AA_PIECES; ++n)
		p->flags[n] &= (uint8_t) ~AA_PIECE_WANTED;
}

void AaPiece_Bits(AaPieces *p, unsigned n, unsigned bits, int clear)
{
	if (n >= AA_PIECES)             // the port's guard; see aa_element.h
		return;
	if (clear)
		p->flags[n] &= (uint8_t) ~bits;
	else
		p->flags[n] |= (uint8_t) bits;
}

void AaPiece_Want(AaPieces *p, unsigned n)
{
	AaPiece_Bits(p, n, AA_PIECE_WANTED, 0);
}

int AaPiece_Settled(const AaPieces *p)
{
	unsigned n;

	// sub_02037AB8 answers 0 the moment it finds one wanted and not
	// arrived, and walks all 69 otherwise.
	for (n = 0; n < AA_PIECES; ++n) {
		unsigned f = p->flags[n];

		if ((f & AA_PIECE_WANTED) && !(f & AA_PIECE_ARRIVED))
			return 0;
	}
	return 1;
}

int AaPiece_Cleared(const AaPieces *p)
{
	unsigned n;

	// sub_02037B00: was wanted, is not now, and has not gone.
	for (n = 0; n < AA_PIECES; ++n) {
		unsigned f = p->flags[n];

		if ((f & AA_PIECE_BEFORE) && !(f & AA_PIECE_WANTED)
				&& !(f & AA_PIECE_GONE))
			return 0;
	}
	return 1;
}

// -- the pool -----------------------------------------------------------

int AaElement_Take(AaElements *e, unsigned n, unsigned b1, unsigned b2,
                   unsigned b3, unsigned b4, uint32_t word, unsigned b0c)
{
	AaElement *p;

	if (n >= AA_ELEMENTS)           // sub_02036A64's own first test
		return 0;
	p = &e->slot[n];
	if (p->flags & AA_ELEMENT_TAKEN)
		return 0;
	p->flags |= AA_ELEMENT_TAKEN;
	p->byte1 = (uint8_t) b1;
	p->byte2 = (uint8_t) b2;
	p->byte3 = (uint8_t) b3;
	p->byte4 = (uint8_t) b4;
	p->word = word;
	p->byte0c = (uint8_t) b0c;
	return 1;
}

int AaElement_TakeFirst(AaElements *e, unsigned b1, unsigned b2,
                        unsigned b3, unsigned b4, uint32_t word,
                        unsigned b0c)
{
	unsigned n;

	// sub_020369E4 walks 0..0x1F and hands the first free one to
	// sub_02036A64, so the search is the allocation order and a caller
	// cannot depend on getting the same slot twice.
	for (n = 0; n < AA_ELEMENTS; ++n) {
		if (e->slot[n].flags & AA_ELEMENT_TAKEN)
			continue;
		if (AaElement_Take(e, n, b1, b2, b3, b4, word, b0c))
			return (int) n;
	}
	return -1;
}

int AaElement_Free(AaElements *e, unsigned n)
{
	AaElement *p;

	if (n >= AA_ELEMENTS)
		return 0;
	p = &e->slot[n];
	if (!(p->flags & AA_ELEMENT_TAKEN))
		return 0;               // sub_0203699C answers 0 for a free slot
	p->flags &= (uint8_t) ~AA_ELEMENT_TAKEN;
	return 1;
}

// The one rectangle, open at both ends. `px`, `py` are whichever pair
// the kind reads.
static int Inside(int px, int py, int x, int y, int w, int h)
{
	if (x >= px || px >= x + w)
		return 0;
	if (y >= py || py >= y + h)
		return 0;
	return 1;
}

int AaElement_Hit(const AaElements *e, unsigned kind, int x, int y,
                  int w, int h)
{
	const AaPointer *p = &e->pointer;

	switch (kind) {
	case AA_HIT_TAP:
		if (p->phase != AA_POINTER_RELEASE)
			return 0;
		return Inside((int) p->press_x, (int) p->press_y, x, y, w, h);
	case AA_HIT_PRESS:
		if (p->phase != AA_POINTER_RELEASE
				&& p->phase != AA_POINTER_PRESS)
			return 0;
		return Inside((int) p->press_x, (int) p->press_y, x, y, w, h);
	case AA_HIT_DRAG:
		if (p->phase != AA_POINTER_HELD)
			return 0;
		return Inside(p->x, p->y, x, y, w, h);
	default:
		// sub_02036AE0's switch falls through to nought for anything
		// else, rather than trapping.
		return 0;
	}
}
