// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The interface element engine** (notes\docs\input.md): the one
// subsystem behind the court record's screen, Move, Talk and the choice
// screen. Four screens were waiting on one piece of work, and this is
// it: a 32-slot pool, a pointer with three phases, and one rectangle
// test in three flavours.
//
// The original keeps the pool at 0x020CE3F4 and the pointer at
// 0x020CE3E4. Neither is in the globals, so neither is in AaGlobals;
// they are their own block, the way AaTouch and AaScreen are.

#ifndef __AA_ELEMENT_H__
#define __AA_ELEMENT_H__

#include <stdint.h>

// sub_02036A64 refuses anything at or above 0x20, and sub_0203699C
// refuses it too, so the pool is exactly 32 whatever else changes.
#define AA_ELEMENTS 32

// The pointer's phase, from the three hit tests: sub_02036C18 takes 4
// alone, sub_02036BA4 takes 4 or 1, sub_02036B3C takes 2 alone.
#define AA_POINTER_UP      0u
#define AA_POINTER_PRESS   1u
#define AA_POINTER_HELD    2u
#define AA_POINTER_RELEASE 4u

// Which phases a test accepts, as the original's three routines do.
#define AA_HIT_TAP   0u         // sub_02036C18: release only
#define AA_HIT_PRESS 1u         // sub_02036BA4: release or press
#define AA_HIT_DRAG  2u         // sub_02036B3C: held only

// One 16-byte record of the pool. The four bytes and the word are
// whatever the caller puts there; the engine only reads bit 0 of
// `flags`, which is "taken".
#define AA_ELEMENT_TAKEN 0x01u

typedef struct AaElement {
	uint8_t flags;                  // +0x00
	uint8_t byte1, byte2, byte3;    // +0x01, +0x02, +0x03
	uint8_t byte4;                  // +0x04
	uint32_t word;                  // +0x08
	uint8_t byte0c;                 // +0x0C
} AaElement;

// The pointer (0x020CE3E4). `press` is where it went down and the two
// phase-4/1 tests use it; `at` is where it is now and only the drag
// test uses it. The port fills this from the pad or the XN-110 mouse:
// down, held, up, with a position each, which is what the mouse gives
// and what the pad has to stand in for.
typedef struct AaPointer {
	uint8_t phase;                  // +0x00
	uint16_t press_x, press_y;      // +0x02, +0x04  unsigned
	int16_t x, y;                   // +0x0C, +0x0E  signed
} AaPointer;

// -- the pieces: the touch screen's display list ------------------------
//
// **A 69-bit wish list** at sl + 0xE38 (notes\docs\input.md), and the
// whole of the drawing model. A layout does not draw: it says
//
//     AaPiece_Remember(p);   // bit 0 -> bit 1: what was wanted
//     AaPiece_WantNone(p);   // nothing is wanted
//     AaPiece_Want(p, n);    // ...except these
//
// and the engine brings pieces in and out to match, setting ARRIVED as
// each one lands. Bit 1 is how it knows which are newly wanted and
// which newly unwanted; AaPiece_Settled is what the record's phase 2
// waits on.
#define AA_PIECES 69

// The four bits, and they are a pair of pairs: two for what is wanted
// and two for what has happened.
#define AA_PIECE_WANTED  0x01u          // bit 0: wanted now
#define AA_PIECE_BEFORE  0x02u          // bit 1: wanted last frame
#define AA_PIECE_GONE    0x04u          // bit 2: has finished leaving
#define AA_PIECE_ARRIVED 0x08u          // bit 3: has finished arriving

typedef struct AaPieces {
	uint8_t flags[AA_PIECES];
} AaPieces;

// sub_02037A80: bit 0 into bit 1, for all of them.
void AaPiece_Remember(AaPieces *p);
// sub_02037A54: clear bit 0, for all of them.
void AaPiece_WantNone(AaPieces *p);
// sub_02037A0C(sl, n, bits, op): set or clear bits of one piece.
// **The original has no bound check here** and indexes sl + 0xE38 + n
// straight; the port refuses instead, the way opcode 32's room guard
// does.
void AaPiece_Bits(AaPieces *p, unsigned n, unsigned bits, int clear);
// The common case, AaPiece_Bits(p, n, AA_PIECE_WANTED, 0).
void AaPiece_Want(AaPieces *p, unsigned n);
// sub_02037AB8: 0 while any piece is **wanted and has not arrived**.
int AaPiece_Settled(const AaPieces *p);
// sub_02037B00: 0 while any piece **was wanted, is not now, and has not
// gone**. The mirror of AaPiece_Settled, and the two together are why
// there are four bits: coming in is tested against ARRIVED, going out
// against GONE.
//
// A piece's phase 0 consults this before letting anything in, so
// **nothing arrives while anything is still leaving** -- except five
// pieces (0x33, 0x34, 0x36, 0x37, 0x38) which are exempt.
int AaPiece_Cleared(const AaPieces *p);

typedef struct AaElements {
	AaElement slot[AA_ELEMENTS];
	AaPointer pointer;
} AaElements;

// sub_02036A64(n, ...): take slot `n` if it is free. 1 when it was.
int AaElement_Take(AaElements *e, unsigned n, unsigned b1, unsigned b2,
                   unsigned b3, unsigned b4, uint32_t word, unsigned b0c);
// sub_020369E4: take the first free slot. -1 when there is none;
// otherwise the slot it took.
int AaElement_TakeFirst(AaElements *e, unsigned b1, unsigned b2,
                        unsigned b3, unsigned b4, uint32_t word,
                        unsigned b0c);
// sub_0203699C(n): let slot `n` go. 1 when it had been taken.
int AaElement_Free(AaElements *e, unsigned n);

// sub_02036AE0: the rectangle test, by kind. **The rectangle is open at
// both ends** -- the original wants `x < px < x + w`, strictly, so a
// point exactly on the left edge misses and so does one exactly on the
// right. Transcribed, not tidied; see aa_element.c.
int AaElement_Hit(const AaElements *e, unsigned kind, int x, int y,
                  int w, int h);

#endif
