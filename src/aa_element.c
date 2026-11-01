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
#include "aa_sound.h"
#include "aa_gen/aa_piece_gen.h"
// For AaPointerTarget, which AaElement_Targets fills. aa_pointer.h
// includes this file, not the other way about, so the definition comes
// in here rather than in the header.
#include "aa_pointer.h"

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

int AaElement_Take(AaElements *e, unsigned n, unsigned x, unsigned y,
                   unsigned w, unsigned h, uint32_t tag, unsigned kind)
{
	AaElement *p;

	if (n >= AA_ELEMENTS)           // sub_02036A64's own first test
		return 0;
	p = &e->slot[n];
	if (p->flags & AA_ELEMENT_TAKEN)
		return 0;
	p->flags |= AA_ELEMENT_TAKEN;
	p->x = (uint8_t) x;
	p->y = (uint8_t) y;
	p->w = (uint8_t) w;
	p->h = (uint8_t) h;
	p->tag = tag;
	p->kind = (uint8_t) kind;
	return 1;
}

int AaElement_TakeFirst(AaElements *e, unsigned x, unsigned y,
                        unsigned w, unsigned h, uint32_t tag,
                        unsigned kind)
{
	unsigned n;

	// sub_020369E4 walks 0..0x1F and hands the first free one to
	// sub_02036A64, so the search is the allocation order and a caller
	// cannot depend on getting the same slot twice.
	for (n = 0; n < AA_ELEMENTS; ++n) {
		if (e->slot[n].flags & AA_ELEMENT_TAKEN)
			continue;
		if (AaElement_Take(e, n, x, y, w, h, tag, kind))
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

// sub_02036E18: the pool's own walk. **The first** taken slot whose
// rectangle the pointer hits, by that slot's own kind.
//
// The original runs the slot's handler and stops; this hands the slot
// back instead, because the handler is a ROM code pointer (aa_element.h).
// Stopping at the first is the original's, and in slot order, which is
// allocation order: two elements over each other are decided by which
// was taken first, not by which is on top.
int AaElement_Poll(const AaElements *e)
{
	unsigned n;

	for (n = 0; n < AA_ELEMENTS; ++n) {
		const AaElement *p = &e->slot[n];

		if (!(p->flags & AA_ELEMENT_TAKEN))
			continue;
		if (AaElement_Hit(e, p->kind, p->x, p->y, p->w, p->h))
			return (int) n;
	}
	return -1;
}

unsigned AaElement_Targets(const AaElements *e, struct AaPointerTarget *out,
                           unsigned cap)
{
	unsigned n, got = 0;

	for (n = 0; n < AA_ELEMENTS && got < cap; ++n) {
		const AaElement *p = &e->slot[n];

		if (!(p->flags & AA_ELEMENT_TAKEN))
			continue;
		// **A zero-sized element is not a target.** The rectangle is
		// open at both ends, so a width or height of 0 can never be
		// hit -- a cursor that could snap onto one would be sitting
		// on something the original cannot press.
		if (p->w == 0 || p->h == 0)
			continue;
		out[got].x = (int16_t) p->x;
		out[got].y = (int16_t) p->y;
		out[got].w = (int16_t) p->w;
		out[got].h = (int16_t) p->h;
		out[got].id = (int16_t) n;
		++got;
	}
	return got;
}

// -- sub_02038E88: a piece's own machine --------------------------------------

#define PIECE_PRESS_FRAMES 0x14
#define PIECE_COURT_RECORD 5            /* the one flags1 bit 4 suppresses */
#define PIECE_KIND_MUSIC   0x50u        /* its arrival ramps the music */
#define PIECE_ARROW_LEFT   8
#define PIECE_ARROW_RIGHT  10

// sub_020399D8: where the piece starts and how it moves to come in.
static void PieceSetupIn(AaTouch *t, unsigned n)
{
	const AaPieceRow *r = &aa_piece_rows[n];
	AaPieceState *p = &t->piece[n];
	int travel = (int) r->frames * (int) r->step;

	p->x = r->x;
	p->y = r->y;
	p->dx = p->dy = 0;
	switch (r->direction) {
	case 0: p->y = (int16_t) (r->y + travel); p->dy = (int16_t) -r->step; break;
	case 1: p->y = (int16_t) (r->y - travel); p->dy = (int16_t) r->step; break;
	case 2: p->x = (int16_t) (r->x + travel); p->dx = (int16_t) -r->step; break;
	case 3: p->x = (int16_t) (r->x - travel); p->dx = (int16_t) r->step; break;
	default: break;
	}
	p->countdown = r->frames;
	// The two pan arrows swap without travelling when the other is up.
	if ((n == PIECE_ARROW_LEFT && (t->pieces.flags[PIECE_ARROW_RIGHT] & AA_PIECE_ARRIVED))
	    || (n == PIECE_ARROW_RIGHT && (t->pieces.flags[PIECE_ARROW_LEFT] & AA_PIECE_ARRIVED)))
		p->countdown = 0;
}

// sub_020398DC: the step reversed to go.
static void PieceSetupOut(AaTouch *t, unsigned n)
{
	const AaPieceRow *r = &aa_piece_rows[n];
	AaPieceState *p = &t->piece[n];

	p->dx = p->dy = 0;
	switch (r->direction) {
	case 0: p->dy = (int16_t) r->step; break;
	case 1: p->dy = (int16_t) -r->step; break;
	case 2: p->dx = (int16_t) r->step; break;
	case 3: p->dx = (int16_t) -r->step; break;
	default: break;
	}
	p->countdown = r->frames;
	if ((n == PIECE_ARROW_LEFT && (t->pieces.flags[PIECE_ARROW_RIGHT] & AA_PIECE_WANTED))
	    || (n == PIECE_ARROW_RIGHT && (t->pieces.flags[PIECE_ARROW_LEFT] & AA_PIECE_WANTED)))
		p->countdown = 0;
}

static void PieceFree(AaGlobals *g, AaPieceState *p)
{
	if (p->element >= 0)
		AaElement_Free(g->elements, (unsigned) p->element);
	p->element = -1;
}

static void PieceGone(AaTouch *t, unsigned n)
{
	t->pieces.flags[n] &= (uint8_t) ~AA_PIECE_ARRIVED;
	t->pieces.flags[n] |= AA_PIECE_GONE;
}

int AaPiece_Hit(const AaTouch *t, unsigned n, int *x, int *y, int *w, int *h,
                unsigned *keys)
{
	const AaPieceRow *r;
	const AaPieceState *p;

	if (n >= AA_PIECES)
		return 0;
	r = &aa_piece_rows[n];
	p = &t->piece[n];
	if ((p->phase != 2 && p->phase != 4) || !(t->pieces.flags[n] & AA_PIECE_ARRIVED))
		return 0;
	*x = r->hx;
	*y = r->hy;
	*w = r->w;
	*h = r->h;
	*keys = r->pad;
	return 1;
}

void AaPiece_Frame(AaGlobals *g, const AaPad *pad, unsigned n)
{
	AaTouch *t = g->touch;
	const AaPieceRow *r;
	AaPieceState *p;
	uint8_t *f;

	if (n >= AA_PIECES)
		return;
	r = &aa_piece_rows[n];
	p = &t->piece[n];
	f = &t->pieces.flags[n];
	switch (p->phase) {
	case 0:
		if (!(*f & AA_PIECE_WANTED))
			return;
		// Nothing comes in while something is still going, except the
		// five pieces the original exempts (0x33, 0x34, 0x36..0x38).
		if (!AaPiece_Cleared(&t->pieces) && n != 0x33 && n != 0x34
		    && (n < 0x36 || n > 0x38))
			return;
		if (n == PIECE_COURT_RECORD && (g->flags1 & AA_GF1_BIT4)) {
			t->busy_byte = 4;
			*f &= (uint8_t) ~AA_PIECE_WANTED;
			p->phase = 7;
			return;
		}
		if (r->kind == PIECE_KIND_MUSIC)
			AaSound_MusicRamp(g->sound, 0x54, 10);      /* sub_020253D4 */
		*f &= (uint8_t) ~AA_PIECE_GONE;
		PieceSetupIn(t, n);
		p->phase = 1;
		return;
	case 1:
		if (p->countdown == 0) {
			p->x = r->x;
			p->y = r->y;
			*f |= AA_PIECE_ARRIVED;
			if (!r->handler) {
				p->phase = 4;
			} else {
				// The element at the row's +0x0A/+0x0C (0x02039050),
				// not where the piece rests.
				p->element = (int8_t) AaElement_TakeFirst(
				        g->elements, (unsigned) r->hx, (unsigned) r->hy,
				        r->w, r->h, n, r->hit);
				p->phase = 2;
			}
		} else {
			p->x = (int16_t) (p->x + p->dx);
			p->y = (int16_t) (p->y + p->dy);
			p->countdown--;
		}
		AaPort_Piece(n, r->kind, p->x, p->y, 0);
		return;
	case 2:
		if (!(*f & AA_PIECE_WANTED)) {
			// Pieces 0x11 and 0x0E are replaced in place when their
			// relatives are wanted; otherwise the piece goes.
			if ((n == 0x11 && (t->pieces.flags[0x33] & AA_PIECE_WANTED))
			    || (n == 0x0E && ((t->pieces.flags[0x34] & AA_PIECE_WANTED)
			                      || (t->pieces.flags[0x36] & AA_PIECE_WANTED)))) {
				PieceGone(t, n);
				PieceFree(g, p);
				p->phase = 0;
				p->pressed = 0;
			} else {
				PieceFree(g, p);
				PieceSetupOut(t, n);
				p->phase = 3;
			}
		}
		if (p->pressed == 1) {
			if (r->hit == AA_HIT_PRESS) {
				if (!AaElement_Hit(g->elements, AA_HIT_PRESS, r->hx, r->hy, r->w, r->h)
				    && !(pad->held & r->pad)) {
					p->countdown = 0;
					p->pressed = 0;
				}
			} else if (p->countdown == 0) {
				p->pressed = 0;
			} else {
				p->countdown--;
			}
			if (p->hold == 1)
				p->pressed = 0;
		}
		if (p->hold == 0 && AaPiece_Settled(&t->pieces) && AaPiece_Cleared(&t->pieces)
		    && (*f & AA_PIECE_WANTED)) {
			if (r->hit == AA_HIT_PRESS) {
				if (AaElement_Hit(g->elements, AA_HIT_PRESS, r->hx, r->hy, r->w, r->h)
				    || (pad->held & r->pad)) {
					p->pressed = 1;
					p->countdown = PIECE_PRESS_FRAMES;
				}
			} else if (r->hit == AA_HIT_TAP
			           && (AaElement_Hit(g->elements, AA_HIT_TAP, r->hx, r->hy, r->w, r->h)
			               || (pad->pressed & r->pad))) {
				p->pressed = 1;
				p->countdown = PIECE_PRESS_FRAMES;
			}
			if (n == PIECE_COURT_RECORD) {
				if (g->flags1 & AA_GF1_BIT4) {
					t->busy_byte = 4;
					*f &= (uint8_t) ~AA_PIECE_WANTED;
					PieceFree(g, p);
					PieceSetupOut(t, n);
					p->phase = 6;
					return;
				}
				// The record's plate answers only while the script is
				// waiting: flags 1 or 8 on the panel's screens, 1 or 4
				// elsewhere.
				if (t->state[0] == 5) {
					if (!(g->ctx_flags & 9))
						p->pressed = 0;
				} else if (!(g->ctx_flags & 5)) {
					p->pressed = 0;
				}
			}
		}
		AaPort_Piece(n, r->kind, p->x, p->y, p->pressed);
		return;
	case 3:
		if (p->countdown == 0) {
			PieceGone(t, n);
			p->phase = 0;
			p->pressed = 0;
			return;
		}
		p->x = (int16_t) (p->x + p->dx);
		p->y = (int16_t) (p->y + p->dy);
		p->countdown--;
		AaPort_Piece(n, r->kind, p->x, p->y, p->pressed);
		return;
	case 4:
		AaPort_Piece(n, r->kind, p->x, p->y, 0);
		if (!(*f & AA_PIECE_WANTED)) {
			if (r->kind == PIECE_KIND_MUSIC)
				AaSound_MusicRamp(g->sound, 0xFE, 10);
			PieceSetupOut(t, n);
			p->phase = 3;
		}
		return;
	case 5:
		if (p->countdown == 0)
			p->phase = 2;
		else
			p->countdown--;
		AaPort_Piece(n, r->kind, p->x, p->y, p->pressed);
		return;
	case 6:
		if (p->countdown != 0) {
			p->countdown--;
			p->x = (int16_t) (p->x + p->dx);
			p->y = (int16_t) (p->y + p->dy);
			AaPort_Piece(n, r->kind, p->x, p->y, p->pressed);
			return;
		}
		PieceGone(t, n);
		*f &= (uint8_t) ~AA_PIECE_WANTED;
		p->phase = 7;
		return;
	case 7: {
		unsigned kind = t->state[t->depth < AA_TOUCH_DEPTH ? t->depth : 0];

		if (kind != 2 && kind != 0x0A && kind != 5) {
			p->phase = 0;
			return;
		}
		if (!(g->flags1 & AA_GF1_BIT4)) {
			if (t->state[0] == 5 && (kind == 5 || kind == 0x0A)) {
				if (g->ctx_flags & 0x0B) {
					t->busy_byte = 0x3C;
					*f |= AA_PIECE_WANTED;
					p->phase = 0;
				}
			} else if (t->state[0] == 2 && (g->ctx_flags & 1)) {
				t->busy_byte = 0x3C;
				*f |= AA_PIECE_WANTED;
				p->phase = 0;
			}
			return;
		}
		*f &= (uint8_t) ~AA_PIECE_WANTED;
		if (t->busy_byte == 0x3C)
			t->busy_byte = 4;
		return;
	}
	default:
		p->phase = 0;
		return;
	}
}
