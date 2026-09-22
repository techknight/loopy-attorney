// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// The court record's list (notes\docs\frame.md).
//
//     // 0x02091B68, the page
//     n    = (tab == 0) ? rec[0x10] : rec[0x11];
//     row  = tab ? cursor[3] : cursor[0];
//     col  = tab ? cursor[5] : cursor[2];
//     left = (int16_t) (n - row * 8);  if (left > 8) left = 8;
//
//     // 0x02091D54, off an end
//     if (col < 0) {
//             if (last_row != 0) r8[0xB8] = (row != 0) ? 0x17 : 0x87;
//             else               r8[0xB8] = min(left - 1, 7);
//     } else if (col >= left) {
//             if (last_row != 0) r8[0xB8] = (row < last_row) ? 0x20 : 0x40;
//             else               r8[0xB8] = 0;
//     } else
//             r8[0xB8] = col;
//
// **Off the end is a page turn, not a wrap** -- except in a list that
// has only one page, where it runs to that page's own last column and
// back. `cursor[1]` and `cursor[4]` are each list's last row, which is
// what says whether there is a page to turn to.

#include "aa_list.h"

unsigned AaList_Selected(const AaListCursor *c)
{
	if (c->profiles)
		return c->profile_col + c->profile_row * AA_LIST_ACROSS;
	return c->col + c->row * AA_LIST_ACROSS;
}

static unsigned Count(const AaScreen *rec, const AaListCursor *c)
{
	return c->profiles ? rec->profile_count : rec->evidence_count;
}

static unsigned Row(const AaListCursor *c)
{
	return c->profiles ? c->profile_row : c->row;
}

static unsigned Col(const AaListCursor *c)
{
	return c->profiles ? c->profile_col : c->col;
}

static unsigned LastRow(const AaListCursor *c)
{
	return c->profiles ? c->profile_last_row : c->last_row;
}

unsigned AaList_OnPage(const AaScreen *rec, const AaListCursor *c)
{
	int left = (int) Count(rec, c) - (int) (Row(c) * AA_LIST_ACROSS);

	// The original computes this signed and clamps only the top: a row
	// past the count gives a negative, and the comparisons below treat
	// it as "no room at all". Transcribed that way.
	if (left > (int) AA_LIST_ACROSS)
		left = (int) AA_LIST_ACROSS;
	return left < 0 ? 0u : (unsigned) left;
}

unsigned AaList_Step(const AaScreen *rec, const AaListCursor *c, int dir)
{
	int col = (int) Col(c) + dir;
	unsigned left = AaList_OnPage(rec, c);
	unsigned last = LastRow(c);

	if (col < 0) {
		if (last != 0)
			return Row(c) != 0 ? AA_LIST_PAGE_BACK : AA_LIST_WRAP_END;
		// One page only: to its own last column, and no further than
		// the grid's width.
		return left == 0 ? 0u
		                 : (left - 1 < 7u ? left - 1 : 7u);
	}
	if ((unsigned) col >= left) {
		if (last != 0)
			return Row(c) < last ? AA_LIST_PAGE_ON : AA_LIST_WRAP_START;
		return 0u;
	}
	return (unsigned) col;
}

unsigned AaList_AfterTurn(const AaScreen *rec, const AaListCursor *c,
                          int dir)
{
	unsigned n = Count(rec, c);
	unsigned sel = AaList_Selected(c);

	if (n == 0)
		return 0u;
	// sub_02083CB4, both halves: one step further in the turn's own
	// direction, wrapping round the whole list rather than the page.
	if (dir == 1)
		return sel == 0 ? n - 1 : sel - 1;
	return sel == n - 1 ? 0u : sel + 1;
}

// 0x02094FF4: the consumer of the code AaList_Step answers, and what
// showed the four constants to be a bitfield rather than four magic
// numbers. One bit at a time, in the original's own order, and the tab
// picks which cursor -- the profile half is the same decode through
// `+3` and `+4`, written out twice there and once here.
//
// The original writes the answer to the cursor's `+9`; this answers it,
// and the caller stores it, because a routine that both decides and
// writes is harder to falsify than one that only decides.
unsigned AaList_TurnRow(const AaListCursor *c, unsigned code)
{
	unsigned row = Row(c);

	// **No guard on row 0, because the original has none**: it is a
	// plain `sub`. It cannot underflow in practice -- AaList_Step only
	// answers AA_LIST_PAGE_BACK when the row is not 0, and answers
	// AA_LIST_WRAP_END when it is -- so the guard would be unreachable
	// code standing where a transcription should be.
	if (code & AA_LIST_TURN_BACK)
		return row - 1u;
	if (code & AA_LIST_TURN_ON)
		return row + 1u;
	if (code & AA_LIST_TURN_START)
		return 0u;
	if (code & AA_LIST_TURN_END)
		return LastRow(c);
	return row;                     // a plain column: the row stays
}
