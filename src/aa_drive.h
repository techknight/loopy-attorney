// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **Steering the game's screens from the pad**, shared by the host
// walker (host/walk_inv.c) and the route player (src/aa_route.c): where
// to put Examine's cursor for a hotspot, which key moves the court
// record's cursor toward an item, where the trial's evidence examine
// has its spots. None of it is transcribed from the original: it is
// what a player's thumb does, written once so both drivers do it the
// same way. Nothing here touches hardware.

#ifndef __AA_DRIVE_H__
#define __AA_DRIVE_H__

#include <stdint.h>

#include "aa_vm.h"
#include "aa_spot.h"

// Examine's cursor limits (src/aa_touch_inv.c's clamp).
#define AA_DRIVE_CUR_MIN_X 8
#define AA_DRIVE_CUR_MAX_X 0xF9
#define AA_DRIVE_CUR_MIN_Y 0x18
#define AA_DRIVE_CUR_MAX_Y 0xA9

// A point the cursor could sit on for hotspot `s`: the centre, then
// four points half way out to the corners. Answers 1 with the screen
// position when the hit test lands on `s` itself at the room's current
// pan, 0 when it does not at any of the five, and -1 when the hotspot
// lies off the screen at this pan (it may come into view with the pan).
int AaDrive_SpotPoint(const AaGlobals *g, const AaSpot *s, int *sx_out, int *sy_out);

// The evidence index of `item` in the record's list, or -1.
int AaDrive_EvidenceIndex(const AaGlobals *g, unsigned item);

// One step of the court record's grid from evidence index `cur` toward
// `want`: the page by Right off its right edge or Left off its left
// (0x02084EB4's landings), then the row, then the column. The column
// first, then the row: Down from a column the lower row has not got
// does nothing (the grid is filled left to right), and a Right off
// column 3 turns the page. The caller reads the cursor again after
// every key, so a landing elsewhere only costs a step.
unsigned AaDrive_RecordKey(unsigned cur, unsigned want);

// The cursor's box against a quadrilateral of the evidence-examine
// table, as the screen's answer tests it (AaSpot_BoxIn on the scrolled
// box).
int AaDrive_XexamHit(const AaGlobals *g, const int16_t *qx, const int16_t *qy,
                     int px, int py);

// Where to put the cursor for spot `k` of row `row` of the evidence
// examine: the centre of quad a (0) or b (1), or, for the miss (2), the
// first point of a grid that neither quad takes. -1 when the miss has
// nowhere to go.
int AaDrive_XexamSpot(const AaGlobals *g, unsigned row, unsigned k, int *x, int *y);

// The direction keys that move a cursor at (cx, cy) toward (tx, ty), to
// be held; 0 once it is within two pixels on both axes.
unsigned AaDrive_Steer(int cx, int cy, int tx, int ty);

#endif
