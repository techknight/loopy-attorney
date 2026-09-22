// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The pad's stand-in for a pointer** -- decision D16, taken by the user
// 2026-09-22 (notes\decisions-needed.md).
//
// The DS drives four of its touch screens -- Examine, Move, Talk and the
// court record -- through **one** pointer record and **one** rectangle
// test in three flavours (notes\docs\input.md, src\aa_element.h). The
// XN-110 mouse maps onto that almost exactly: a position and two buttons
// give down, held and up with a position each, which is what the record
// wants. **The pad is the harder half**, and this is it.
//
// The model the user chose: **a cursor the pad moves, snapping between
// the live elements, and a room pans when the cursor pushes at the edge
// of the view.** One answer for all four screens rather than four, and
// the pan spends no button -- which matters, because the Loopy pad has
// no shoulder buttons and the DS pans on L.
//
// ## What is the original's and what is not
//
// The original's, and cited:
//
//   * the **pointer record's own shape and phases** -- 1 pressed, 2 held,
//     4 released, the press at +2/+4 and the position at +0x0C/+0x0E --
//     which is AaPointer in src\aa_element.h, read from 0x020CE3E4;
//   * the **pan**: six pixels a frame between two rest positions, 0 and
//     0x100 for a 512-wide room or 0 and 0x80 for a 384-wide one (game
//     state 4's `[1]` and `[3]`, notes\docs\frame.md).
//
// **Not the original's**, because the DS has a stylus and no cursor at
// all, and marked here so it is not mistaken for a reading:
//
//   * that there is a cursor;
//   * how fast it travels in free mode, and the edge margin that starts
//     a pan. Both are named constants below and both are stand-ins.
//
// ## Two motion modes, and why
//
// **Snap** is for a screen whose elements are a list -- Move, Talk, the
// court record, the choice screen. A direction picks the nearest live
// element that way, so a menu is as quick on the pad as it is under a
// stylus.
//
// **Free** is for Examine, and it has to be: its hotspots are 707
// quadrilaterals in 106 tables (notes\spot-report.md), not a menu, and
// the DS tests a 16x16 box around the stylus against them. A cursor that
// snapped would be unable to reach most of a room.
//
// ## What this does not do
//
// It does not know any screen's layout. **The element pool carries no
// geometry** -- `AaElement_Hit` takes the rectangle from its caller -- so
// the targets are passed in, and each screen supplies its own as its
// rectangles are read out of the ARM9. That reading is the rest of M6.

#ifndef __AA_POINTER_H__
#define __AA_POINTER_H__

#include <stdint.h>

#include "aa_element.h"

// **Stand-ins, not readings** (see the head of this file). The DS has no
// cursor, so it has no speed for one and no edge margin either.
#define AA_POINTER_STEP   3     // pixels a frame in free mode
#define AA_POINTER_MARGIN 8     // how near an edge starts a pan

// The original's: game state 4's `[1]` and `[3]` move the room six
// pixels a frame between two rest positions.
#define AA_PAN_STEP       6

#define AA_POINTER_SNAP 0
#define AA_POINTER_FREE 1

// One thing the cursor can be on. A screen builds these from its own
// layout each frame; nothing here remembers them between frames, so a
// list that shrinks cannot leave a dangling index.
//
// **Usually a screen does not build them at all**: the interface element
// pool is already a list of rectangles, so `AaElement_Targets` fills
// these straight out of it and `id` comes back as the slot
// (src\aa_element.h).
typedef struct AaPointerTarget {
	int16_t x, y, w, h;
	int16_t id;             // the caller's own; the pool puts its slot here
} AaPointerTarget;

typedef struct AaPointerState {
	int16_t x, y;           // the cursor, in the view's coordinates
	uint8_t mode;           // AA_POINTER_SNAP or AA_POINTER_FREE
	uint8_t down;           // the button is held, this frame
	uint8_t was_down;       // ...and last frame, which is what makes a phase
	int16_t press_x, press_y;       // where it went down
	int16_t pan;            // the room's scroll, 0..pan_rest
	int16_t pan_rest;       // the far rest position, 0 when the room fits
	int8_t on;              // which target, or -1
} AaPointerState;

// Put the cursor in the middle of the view and let go of everything.
void AaPointer_Reset(AaPointerState *p, unsigned mode);

// The room this screen shows, so the pan knows its rest positions: a
// width of 256 (or less) means no pan at all. The original's two cases
// are 512 -> 0x100 and 384 -> 0x80, which is width - 256 both times, so
// that is what this computes rather than carrying a table.
void AaPointer_Room(AaPointerState *p, unsigned width);

// **One frame.** `pad` is the port's; `targets` is this screen's live
// elements, or 0 in free mode. Fills `out` -- the original's own pointer
// record -- so `AaElement_Hit` can be asked the three questions it asks.
//
// `held` and `pressed` are the pad's two words; `button` is the mask
// that counts as the pointer's own button (A), and `dx`/`dy` are a
// mouse's movement this frame, 0 when there is no mouse.
void AaPointer_Step(AaPointerState *p, const AaPointerTarget *targets,
                    unsigned count, unsigned held, unsigned pressed,
                    unsigned button, int dx, int dy, AaPointer *out);

// Which target the cursor is on, or -1. In free mode this is whichever
// target contains it, which is how an examine screen knows what it is
// over without a second search.
int AaPointer_On(const AaPointerState *p);

#endif
