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
//
// **Eight per page, drawn four across by two down** -- settled
// 2026-09-22 from the screen's own rectangle table at `0x020B12E4`,
// eight 8-byte records in the same (x, y, w, h) form the Move and Talk
// slots use:
//
//     ( 34, 62)  ( 82, 62)  (130, 62)  (178, 62)     44 x 44 each
//     ( 34,110)  ( 82,110)  (130,110)  (178,110)
//
// So `AA_LIST_ACROSS` is the **page**, not a row: the row is four.
// Checked against the live element pool in a running investigation,
// where the first four matched to the pixel (notes\docs\input.md).
#define AA_LIST_ACROSS 8
// What the screen actually shows in one row, and the slot's size.
#define AA_LIST_ROW    4
#define AA_LIST_SLOT_W 44
#define AA_LIST_SLOT_H 44

// The cursor block at sl + 0xDF0 = 0x020D44C4, which mode 0 restores
// from its own saved pair and sub_020837B4 reads. Two cursors and a
// tab, which is how the screen remembers where you were in each list.
typedef struct AaListCursor {
	uint8_t row, col;               // +0, +2 -- the evidence's
	uint8_t last_row;               // +1 -- its last page
	uint8_t profile_row, profile_col;       // +3, +5
	uint8_t profile_last_row;               // +4
	uint8_t profiles;               // +8 -- the tab
	// +9, found 2026-09-22 with the decode below: **the row a turn is
	// heading to**, written while the page slides and read when it
	// lands. The struct went without it for as long as nothing in the
	// port turned a page.
	uint8_t target_row;
} AaListCursor;

// What phase 0 writes to r8 + 0xB8 when the column runs off an end
// (0x02091D54). Anything below AA_LIST_PAGE_BACK is a plain column.
//
// **These four are a bitfield, which is why they look arbitrary.**
// `0x02094FF4` is the consumer and it tests one bit each -- so
// `AA_LIST_PAGE_BACK` is bit `0x10` **plus the column 7** to land on,
// and `AA_LIST_WRAP_END` is bit `0x80` plus the same. Running off the
// left end puts you on the last column of the page before, which is
// what the low bits were carrying all along (found 2026-09-22;
// `notes\docs\input.md`).
#define AA_LIST_PAGE_BACK  0x17u        // there is a page before this one
#define AA_LIST_WRAP_END   0x87u        // ...and this is the first, so wrap
#define AA_LIST_PAGE_ON    0x20u        // there is a page after this one
#define AA_LIST_WRAP_START 0x40u        // ...and this is the last, so wrap

// The four bits the consumer tests, and the column the low bits carry.
#define AA_LIST_TURN_BACK  0x10u
#define AA_LIST_TURN_ON    0x20u
#define AA_LIST_TURN_START 0x40u
#define AA_LIST_TURN_END   0x80u
#define AA_LIST_TURN_COL   0x0Fu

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

// **The row a turn is heading to**, from the code AaList_Step answered.
// `0x02094FF4`, one bit at a time and in this order:
//
//     0x10 -> the row before this one
//     0x20 -> the row after it
//     0x40 -> the first row
//     0x80 -> the last row (the cursor's own `last_row`)
//
// and the tab at `+8` picks which of the two cursors it reads, the
// profile half repeating the whole decode through `+3` and `+4`. A code
// with none of the four bits is a plain column and the row does not
// move, so this answers the row unchanged.
unsigned AaList_TurnRow(const AaListCursor *c, unsigned code);

#endif
