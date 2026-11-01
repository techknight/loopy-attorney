// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The XN-110 mouse** (decision D1; notes\docs\mouse.md). The port's
// own, not the DS's: the DS has a stylus on its second screen, and the
// port draws that screen's plates as the strip's words and its lists in
// the view. So the mouse does not feed the DS's touch code; it becomes
// the keys each screen already reads, and the game cannot tell a mouse
// player from a pad player.
//
// Every frame the platform registers **targets** for what it has drawn
// -- a rectangle and what a left click there does -- and the lists they
// belong to. A left click on nothing is A; the right button is B, held
// as held. A click on a list item moves that list's own cursor with its
// own direction keys, one press at a time until the screen says it is
// there, and then presses the item's key (A, or nothing). Both buttons
// held are B and R held: the erase prompt's chord at power-on.

#ifndef __AA_MOUSE_H__
#define __AA_MOUSE_H__

#include <stdint.h>

#define AA_MOUSE_W        256
#define AA_MOUSE_H        224
#define AA_MOUSE_TARGETS  48
#define AA_MOUSE_LISTS    6
#define AA_MOUSE_NO_LIST  0xFFu

// What a left click on a target does.
#define AA_MT_KEY         0u    // press `key`
#define AA_MT_CHOOSE      1u    // move list `list` to `index`, then press `key` (0: none)
#define AA_MT_CHOOSE_OR   2u    // on the item already chosen press `key`; elsewhere only move
#define AA_MT_TAP_OR      3u    // on the item already chosen press `key`; elsewhere a tap
                                // on `index`, for the caller to hand the screen (AaMouse_Tap)

// The mouse's buttons, as the platform reads them.
#define AA_MOUSE_LEFT     1u
#define AA_MOUSE_RIGHT    2u

typedef struct AaMouseTarget {
	int16_t x, y, w, h;
	uint8_t kind, list, index;
	uint16_t key;
} AaMouseTarget;

// A list the mouse can move through: where its cursor is now (read from
// the game every frame), and the keys that move it.
typedef unsigned (*AaMouseCurrent)(const void *arg);
typedef struct AaMouseList {
	AaMouseCurrent current;
	const void *arg;
	uint16_t prev_key, next_key;
	uint8_t wraps;          // next_key goes round: always press it
	// A grid whose keys toggle (the command menu's two by two): `cols`
	// across; next_key changes the column, vert_key the row. 0: a line.
	uint8_t cols;
	uint16_t vert_key;
} AaMouseList;

typedef struct AaMouse {
	int x, y;               // the pointer, on the Loopy's 256 x 224
	AaMouseTarget target[AA_MOUSE_TARGETS];
	unsigned targets;
	AaMouseList list[AA_MOUSE_LISTS];
	unsigned lists;
	// A choice in progress: the list (a copy, the frame's lists are
	// rebuilt), the item, the key to finish with, and its clocks.
	struct {
		uint8_t active, index;
		uint16_t key;
		AaMouseList list;
		unsigned wait, age;
	} go;
	uint8_t held;           // the buttons last frame
	uint8_t tapped;         // a tap this frame: its index + 1, 0 none
} AaMouse;

void AaMouse_Init(AaMouse *m);
// The deltas already shaped to pixels; the pointer stays on the screen.
void AaMouse_Move(AaMouse *m, int dx, int dy);
// The frame's targets and lists are rebuilt from here (the drawing).
void AaMouse_Begin(AaMouse *m);
// -> the list's number, for its targets (AA_MOUSE_NO_LIST when full).
unsigned AaMouse_List(AaMouse *m, AaMouseCurrent current, const void *arg,
                      unsigned prev_key, unsigned next_key, int wraps);
// A grid of toggling keys (see AaMouseList); -> the list's number.
unsigned AaMouse_Grid(AaMouse *m, AaMouseCurrent current, const void *arg,
                      unsigned cols, unsigned horiz_key, unsigned vert_key);
void AaMouse_Target(AaMouse *m, int x, int y, int w, int h, unsigned kind,
                    unsigned list, unsigned index, unsigned key);
// The target under the pointer, or -1.
int AaMouse_Hit(const AaMouse *m);
// One frame: `buttons` held now (AA_MOUSE_*). -> the keys pressed this
// frame; *held the keys held.
unsigned AaMouse_Keys(AaMouse *m, unsigned buttons, unsigned *held);
// The AA_MT_TAP_OR item the last AaMouse_Keys tapped, as index + 1, or 0;
// cleared by the read.
unsigned AaMouse_Tap(AaMouse *m);

#endif
