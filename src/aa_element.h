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

#include "aa_vm.h"

// sub_02036A64 refuses anything at or above 0x20, and sub_0203699C
// refuses it too, so the pool is exactly 32 whatever else changes.
#define AA_ELEMENTS 32

// src\aa_pointer.h includes this file, so the snap's target is named
// rather than included: AaElement_Targets fills them.
struct AaPointerTarget;

// The pointer's phase, from the three hit tests: sub_02036C18 takes 4
// alone, sub_02036BA4 takes 4 or 1, sub_02036B3C takes 2 alone.
// **On the running game 4 is the frame the pen goes down, 1 is held and
// 2 is the frame after it lifts** (watched on the DS in an emulator),
// so a kind-0 element fires on the press, not the release. The numbers
// below were always the ROM's; the words beside them were wrong.
#define AA_POINTER_UP      0u
#define AA_POINTER_PRESS   1u
#define AA_POINTER_HELD    2u
#define AA_POINTER_RELEASE 4u

// Which phases a test accepts, as the original's three routines do.
#define AA_HIT_TAP   0u         // sub_02036C18: the press frame only (phase 4)
#define AA_HIT_PRESS 1u         // sub_02036BA4: the press frame or held (4 or 1)
#define AA_HIT_DRAG  2u         // sub_02036B3C: the release frame (2)

// One 16-byte record of the pool.
//
// **These fields were named from their writer and were named wrong.**
// This comment used to say "the four bytes and the word are whatever the
// caller puts there; the engine only reads bit 0 of `flags`". There is a
// reader, `sub_02036E18`, and it reads all of them: it is the pool's own
// walk, and it is what makes the pool a **display list of touch targets**
// rather than a bag of slots. See AaElement_Poll below.
//
//     for (i = 0; i < 0x20; ++i, e += 0x10)
//         if (e[0] & 1)
//             if (sub_02036AE0(e[1], e[2], e[3], e[4], e[0x0C]))
//                 if (!sub_0203BE18())
//                     if (e[8]) ((void (*)(void)) e[8])();
//
// So `byte1..byte4` are **x, y, w and h**, `byte0c` is **which of the
// three hit tests** to use, and the word at +8 is **the handler**.
#define AA_ELEMENT_TAKEN 0x01u

typedef struct AaElement {
	uint8_t flags;                  // +0x00  bit 0: taken
	uint8_t x, y, w, h;             // +0x01..+0x04  the rectangle
	// +0x08. **The original keeps a code pointer here and calls it.**
	// The port cannot: an ARM9 address means nothing on an SH-1, and a
	// function pointer out of data is not something this port wants
	// anywhere. So this is the caller's own handle -- a screen puts an
	// id here and AaElement_Poll hands it back, which is the same
	// dispatch with the switch on the caller's side.
	uint32_t tag;
	uint8_t kind;                   // +0x0C  AA_HIT_TAP / _PRESS / _DRAG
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
// AA_PIECES, the four bits and AaPieces are in aa_vm.h: the wish list
// lives in the touch block (+0xE38), so AaTouch carries it.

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

// sub_02038E88(block, n): one frame of piece n's own machine -- coming
// in over its row's frames, taking its element, the press feedback,
// going out -- with the four bits of the wish list as its record
// (aa_vm.h has the phases). The pad reaches the plates here: a piece's
// row names the keys that press it. Drawing is AaPort_Piece's.
struct AaGlobals;
struct AaPad;
void AaPiece_Frame(struct AaGlobals *g, const struct AaPad *pad, unsigned n);
// For the mouse (the port's own, decision D1): piece n at rest, as the
// rectangle its element answers over (the row's +0x0A, +0x0E) and the pad
// keys its row says press it. 0 while it is coming, going or away.
struct AaTouch;
int AaPiece_Hit(const struct AaTouch *t, unsigned n, int *x, int *y, int *w, int *h,
                unsigned *keys);
// The piece's plate, where it is this frame: `pressed` while the press
// feedback runs, and the row's kind names the art.
void AaPort_Piece(unsigned n, unsigned kind, int x, int y, int pressed);

typedef struct AaElements {
	AaElement slot[AA_ELEMENTS];
	AaPointer pointer;
} AaElements;

// sub_02036A64(n, ...): take slot `n` if it is free. 1 when it was.
int AaElement_Take(AaElements *e, unsigned n, unsigned x, unsigned y,
                   unsigned w, unsigned h, uint32_t tag, unsigned kind);
// sub_020369E4: take the first free slot. -1 when there is none;
// otherwise the slot it took.
int AaElement_TakeFirst(AaElements *e, unsigned x, unsigned y,
                        unsigned w, unsigned h, uint32_t tag,
                        unsigned kind);
// sub_0203699C(n): let slot `n` go. 1 when it had been taken.
int AaElement_Free(AaElements *e, unsigned n);

// sub_02036AE0: the rectangle test, by kind. **The rectangle is open at
// both ends** -- the original wants `x < px < x + w`, strictly, so a
// point exactly on the left edge misses and so does one exactly on the
// right. Transcribed, not tidied; see aa_element.c.
int AaElement_Hit(const AaElements *e, unsigned kind, int x, int y,
                  int w, int h);

// **The pool's own walk**, sub_02036E18: the first taken slot whose
// rectangle the pointer hits, by that slot's own kind. -1 when none
// does. The original calls the slot's handler here and stops; the port
// hands the slot back and the caller dispatches, because the handler is
// a ROM address (see AaElement above).
//
// **It stops at the first hit**, in slot order, which is allocation
// order -- so a screen that puts two elements over each other is
// deciding by which it took first, and the port keeps that rather than
// picking the topmost or the nearest.
//
// The original's extra test between the hit and the handler --
// `sub_0203BE18`, "the touch screen is busy" -- is the caller's here,
// the way Screen7Wait already asks AaTouch_Busy before anything else.
int AaElement_Poll(const AaElements *e);

// Every live slot's rectangle, for a cursor to snap between
// (src\aa_pointer.h). Fills at most `cap` and answers how many; each
// target's `id` is its slot, so what the snap lands on can be handed
// straight to the screen.
//
// **This is why D16 works without transcribing four screens' layouts.**
// The pool is the geometry, so a screen that takes its elements the way
// the original does gets a snapping cursor for nothing.
unsigned AaElement_Targets(const AaElements *e, struct AaPointerTarget *out,
                           unsigned cap);

#endif
