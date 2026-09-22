// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The court record's list: the cursor, the page and the turn.**
// Touch-screen state 12's mode 1, read out at 0x02091B18
// (notes\docs\frame.md), and the arithmetic behind the four sites that
// write `AaScreen.selected` -- 0x02092370, 0x0209238C, 0x02095948 and
// 0x02095964, which are the evidence and profile halves of one `if`,
// written twice because the screen has two language bodies.
//
// None of this needs a pointer. A direction is a direction, and the
// pad's left and right give one as readily as the DS's do; what waits
// on D16 is where a *free* cursor goes, not this.

#ifndef __AA_LIST_H__
#define __AA_LIST_H__

#include <stdint.h>

#include "aa_vm.h"

// The grid is eight wide and the row is the page (0x02091B74).
#define AA_LIST_ACROSS 8

// The cursor block at sl + 0xDF0 = 0x020D44C4, which mode 0 restores
// from its own saved pair and sub_020837B4 reads. Two cursors and a
// tab, which is how the screen remembers where you were in each list.
typedef struct AaListCursor {
	uint8_t row, col;               // +0, +2 -- the evidence's
	uint8_t last_row;               // +1 -- its last page
	uint8_t profile_row, profile_col;       // +3, +5
	uint8_t profile_last_row;               // +4
	uint8_t profiles;               // +8 -- the tab
} AaListCursor;

// What phase 0 writes to r8 + 0xB8 when the column runs off an end
// (0x02091D54). Anything below AA_LIST_PAGE_BACK is a plain column.
#define AA_LIST_PAGE_BACK  0x17u        // there is a page before this one
#define AA_LIST_WRAP_END   0x87u        // ...and this is the first, so wrap
#define AA_LIST_PAGE_ON    0x20u        // there is a page after this one
#define AA_LIST_WRAP_START 0x40u        // ...and this is the last, so wrap

// `column + row * 8`, for whichever list the tab names.
unsigned AaList_Selected(const AaListCursor *c);
// How many items the current page holds: min(count - row * 8, 8).
unsigned AaList_OnPage(const AaScreen *rec, const AaListCursor *c);

// One step of the cursor, `dir` being -1 or +1. Answers the code the
// original leaves at r8 + 0xB8: a column when it stayed on this page,
// or one of the four page codes above.
unsigned AaList_Step(const AaScreen *rec, const AaListCursor *c, int dir);

// sub_02083CB4: where the cursor lands once a page has turned -- one
// step further in the turn's own direction, wrapping round the list's
// ends. `dir` is the scroll direction the turn was started with.
unsigned AaList_AfterTurn(const AaScreen *rec, const AaListCursor *c,
                          int dir);

#endif
