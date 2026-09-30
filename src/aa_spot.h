// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The investigation's examine hotspots**, which are the one interface
// in this game that is not a rectangle.
//
// Game state 4's examine hit test is `sub_020353D8`. It walks a table of
// `0x14`-byte records at `0x020CE888` -- installed per room by the
// section's own code, which is how `tools/aa_spot_report.py` finds all
// 106 of them -- and each record is
//
//     +0   u16  the message it plays
//     +2   u8   0x00 plain, 0xFD conditional, 0xFF ends the table
//     +3   u8   the flag a 0xFD record tests
//     +4   four points, a pair of int16 each: **a quadrilateral**
//
// A room holds at most **32** of them: `0x020279F0` copies the table in
// `0x280`-byte blocks and `0x280` is `32 * 0x14`.
//
// The cursor is not a point either -- it is a **16 x 16 box** around the
// pointer -- so the full test is box-against-quad. `sub_02022748` does
// that in two parts, and this file has the first: `sub_0201A2CC`, which
// asks whether the box's top-left corner is inside the quad and is the
// whole answer whenever it is.

#ifndef __AA_SPOT_H__
#define __AA_SPOT_H__

#include <stdint.h>

// `0x280 / 0x14`.
#define AA_SPOTS 32

// A record's `+2`.
#define AA_SPOT_PLAIN       0x00u
#define AA_SPOT_CONDITIONAL 0xFDu
#define AA_SPOT_END         0xFFu

// The cursor's box: 16 x 16, and the 8 it is offset by.
#define AA_SPOT_BOX  0x10
#define AA_SPOT_HALF 8

typedef struct AaSpot {
	uint16_t message;               // +0
	uint8_t kind;                   // +2
	uint8_t flag;                   // +3
	// +4: **q0, q1, q2, q3**, and the order matters to the test below
	// -- q0 and q2 are opposite corners, and the four edges tested are
	// the ones radiating from those two. For an upright hotspot that
	// is top-left, top-right, bottom-right, bottom-left.
	int16_t x[4], y[4];
} AaSpot;

// `sub_020353D8`'s own box, from the room's scroll origin and the
// cursor. **The clamp is not a clip and must not be tidied into one**:
// where a true clip of a 16-wide box whose left edge is -3 would leave
// 13, this leaves `8 - (-3)` = 11. Narrower, so a hotspot hard against
// the left or top edge is very slightly harder to reach than the
// geometry suggests -- which is exactly what `tools/aa_spot_report.py`'s
// edge list is about, and a "correction" here would erase it.
void AaSpot_Box(int origin_x, int origin_y, int cursor_x, int cursor_y,
                int *x, int *y, int *w, int *h);

// `sub_0201A2CC`: is (px, py) inside the quad? Four cross products, one
// per edge radiating from q0 and q2, and **every one of them allows
// equality** -- so a point exactly on an edge is inside.
//
// That is the opposite of the interface element pool's rectangle, which
// is open at both ends (`src\aa_element.h`), and the two live a few
// hundred bytes apart in the same ROM. Both are transcribed as they
// are.
int AaSpot_PointIn(const AaSpot *s, int px, int py);

// `sub_020228D0`: do the segments a0->a1 and b0->b1 cross? A parametric
// intersection with both parameters tested **inclusively** against the
// denominator, so touching at an endpoint counts.
//
// **Parallel is never a crossing**, even when the two are collinear and
// overlap: the denominator is zero and the routine answers 0 at once.
// That matters here more than it looks, because an upright hotspot and
// an upright cursor box have parallel edges everywhere -- the corner
// test is what catches those.
int AaSpot_SegCross(int a0x, int a0y, int a1x, int a1y,
                    int b0x, int b0y, int b1x, int b1y);

// `sub_02022748`: does the cursor's box touch the hotspot? The whole
// test, and it is two things and no more:
//
//   * the box's **top-left corner** inside the quad (AaSpot_PointIn),
//     which answers at once when it hits;
//   * otherwise every one of the quad's four edges against every one of
//     the box's four -- sixteen pairs.
//
// **There is no third case, and the gap is the original's.** A hotspot
// lying wholly inside the cursor's box crosses no edge and does not
// contain the box's corner, so the original does not find it. Nothing
// in cases 1-4 is that small as far as `tools/aa_spot_report.py` shows,
// and the port keeps the behaviour rather than improving on it.
int AaSpot_BoxIn(const AaSpot *s, int x, int y, int w, int h);

// **Which table is installed is the section's business.** The original
// copies one of several tables into 0x020CE888 when a room is entered --
// which one depends on story flags, and section 3's per-frame routine
// swaps one in mid-room -- so a room does not *have* a table, it has
// whichever its tree last named (src/aa_section.c, AaGlobals.spot_table).
// AA_SPOT_NONE is the list cleared and nothing installed.
#define AA_SPOT_NONE 0xFFFFu

// Table `table` of the baked set (tools/aa_spot_gen.py, by address). 0
// and a count of 0 for AA_SPOT_NONE or anything out of range.
const AaSpot *AaSpot_Table(unsigned table, unsigned *count);

// The hotspot the cursor is on, or -1: the first in the table whose
// quadrilateral the box touches. **First in table order**, which is the
// original's -- `sub_020353D8` walks forward and stops at its first
// hit, so two hotspots that overlap are decided by which the room's
// table lists first.
//
// `origin_x` is the room's pan, so a wide room's hotspots are tested at
// their own x (`src\aa_pointer.h`).
int AaSpot_At(unsigned table, int origin_x, int origin_y,
              int cursor_x, int cursor_y);

// **The whole of sub_020353D8**: the message an examine at the cursor
// plays. Before any hotspot, sections below 0x11 answer 0x8D until flag
// 0x41 is set. Then **two passes over the installed table**: first the
// conditional records (kind 0xFD), each with its own rule keyed by the
// flag byte -- 0x0D flag 0x49 set, 0x0E flag 0x72 clear, 0x10 always,
// 0x11 flag 0xA0 clear, 0x12 and 0x13 sections 0x11-0x12 with flag
// 0x43 / 0x44 clear, 0xBA flag 0x44 set -- then the plain ones (kind 0),
// and 0x2B when nothing is hit. First hit in table order in each pass.
struct AaGlobals;
unsigned AaSpot_Message(const struct AaGlobals *g, int origin_x, int origin_y,
                        int cursor_x, int cursor_y);

#endif
