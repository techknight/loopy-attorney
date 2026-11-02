// Loopy Attorney
// Copyright (C) 2026 Derek Quenneville
// SPDX-License-Identifier: GPL-2.0-or-later
//
// **The court record's two touch screens**: state 0B, the list
// (sub_0209621C through the eleven-mode table at 0x020CA380), and state
// 0C, the detail (sub_020928A8, nine modes at 0x020CA35C). The reading
// is notes\docs\input.md ("The court record is TWO screens") and
// notes\docs\frame.md ("The court record's screen: the cursor block and
// the grid"); the arithmetic of the grid is src/aa_list.c's.
//
// **What is here and what is not.** Every mode and phase the
// investigation reaches is transcribed: the entry, the pad's walk of
// the grid, the page turns, the tab flip, the list-to-detail slide and
// back, Back, Present with the table sub_020304CC walks, and the trial's
// present (`state_b3` 1: sub_02031514). One thing is named at its sites
// and not transcribed: the fifth case's guided record (+0xE9D, mode 10)
// and its X (+0xE4E), which cases 1-4 never set.
//
// **The pen's paths are transcribed where they decide something and
// named where they only draw.** The item elements' handlers
// (0x02083950: a tap on another slot moves the cursor there and sets
// +0xE33) and the drag that steps the detail are the mouse's way in
// (D16); the pad's paths are the DS's own, from sub_02084EB4 and the
// key tests in each mode.
//
// The slides -- a plate coming up from below, the grid shrinking away,
// a page sliding across -- are positions the DS's 3D engine drew. The
// port keeps them because they are the **timing**: a mode ends when a
// word reaches its rest, and the frame counts fall out of the steps.
// What is drawn with them is the platform's (platform/lp_record.c).

#include "aa_touch.h"
#include "aa_anim.h"
#include "aa_element.h"
#include "aa_list.h"
#include "aa_sound.h"
#include "aa_state.h"
#include "aa_touch_inv.h"
#include "aa_gen/aa_item_gen.h"
#include "aa_gen/aa_present_gen.h"

// The requests only these two screens accept (sub_0203BE50).
#define REQ_REC_BACK     0x19   /* the Back plate (0x02038ABC, kind 0B) */
#define REQ_REC_OPEN     0x1A   /* A on the list (state7_sub1) */
#define REQ_REC_PRESENT  0x1B   /* X, through sub_02031514 */
#define REQ_DET_BACK     0x1F   /* the Back plate (0x02038ABC, kind 0C) */
#define REQ_ADVANCE_TEXT 0x07

// The effects.
#define EFFECT_MOVE_CURSOR 0x2Au
#define EFFECT_OPEN        0x33u   /* the detail opening */
#define EFFECT_DETAIL_STEP 0x36u   /* the detail stepping to the next item */
#define EFFECT_TAB         0x31u

// The pieces the two screens name (tools/aa_piece_gen.py's rows):
// 2 Back (B), 7 the Profiles plate and 0x14 the Evidence plate (R),
// 0x16 Present (X), 0xC Check (A), 0x25/0x26, 0x28/0x29 and 0x2B..0x2E
// the list's own furniture.
#define PIECE_BACK      2u
#define PIECE_PROFILES  7u
#define PIECE_EVIDENCE  0x14u
#define PIECE_PRESENT   0x16u
#define PIECE_CHECK     0x0Cu
#define LAYOUT_TRIAL    9u
#define LAYOUT_RECORD   0x0Bu
#define LAYOUT_EMPTY    0x23u

// The button sets (+0xE32) the screens ask for.
#define SET_TRIAL        0x1Cu
#define SET_PLAIN        0x0Eu
#define SET_FORCED       0x14u
#define SET_PRESENT      0x16u
#define SET_TRIAL_PRESENT 0x1Eu

// The grid: the eight rectangles at 0x020B12E4, in the (x, y, w, h)
// form the Move and Talk slots use, four across and two down
// (notes\docs\input.md, "And the item grid is eight").
#define GRID_X0   34
#define GRID_Y0   62
#define GRID_STEP 48
#define GRID_SIDE 44
// The two page arrows' elements, English layout (globals + 4 == 1):
// (0, 0x28) and (0xEC, 0x28), 0x14 x 0x40 (sub_02084A1C).
#define ARROW_Y   0x28
#define ARROW_W   0x14
#define ARROW_H   0x40
#define ARROW_RIGHT_X 0xEC
// The list's own pair, from 0x020B1264 (0x02084BB8): the side bars'
// whole height, where the detail's (above) are its shorter bars'.
#define LIST_ARROW_Y       0x38
#define LIST_ARROW_W       0x18
#define LIST_ARROW_H       0x60
#define LIST_ARROW_RIGHT_X 0xE8

// The slides' rests and steps.
#define PLATE_BELOW    (-0x32)  /* the bottom plates start 50 below their rest */
#define PLATE_STEP     8
#define FLIP_STEP      10       /* the tab turns ten a frame... */
#define FLIP_END       0xB4     /* ...over 180 */
#define ENTRY_COUNT    0x5A     /* and the entry counts from 90 */
#define PAGE_STEP      0x10     /* a page slides sixteen a frame over 256 */
#define PAGE_SPAN      0x100
#define DETAIL_FLIP_STEP 0x800  /* the detail's tab flips 0x800 a frame to 0x8000 */
#define DETAIL_FLIP_END  0x8000u
#define ICON_FULL      0x100
#define ICON_SHRINK    0x18
#define FRAME_EASE_MUL 0x66666667u /* the frame eases 0.4 of the way a frame (DAT_02094BAC) */
#define LEAVE_HOLD     10
#define FORCED_BLINK   0x2D
#define FORCED_WIPE_KIND 3      /* sub_0201B378(3, 0xE): on round the ring */
#define FORCED_WIPE_STEP 0x0E
#define DETAIL_IN_FROM 0x160
#define DETAIL_IN_HOLD 5

// -- the record's own view of the block ------------------------------------

static AaListCursor *Cursor(AaTouch *t) { return &t->cursor; }

static unsigned Count(const AaGlobals *g, int profiles)
{
	return profiles ? g->screen->profile_count : g->screen->evidence_count;
}

// 0x02091B68 / 0x02084EB4: how many the current page holds.
static unsigned OnPage(const AaGlobals *g, const AaListCursor *c)
{
	return AaList_OnPage(g->screen, c);
}

static unsigned Col(const AaListCursor *c)
{
	return c->profiles ? c->profile_col : c->col;
}

static unsigned Row(const AaListCursor *c)
{
	return c->profiles ? c->profile_row : c->row;
}

static void SetCol(AaListCursor *c, unsigned col)
{
	if (c->profiles)
		c->profile_col = (uint8_t) col;
	else
		c->col = (uint8_t) col;
}

static void SetRow(AaListCursor *c, unsigned row)
{
	if (c->profiles)
		c->profile_row = (uint8_t) row;
	else
		c->row = (uint8_t) row;
}

// The item under the cursor, from whichever list the tab names
// (rec + 0x18 or rec + 0x38, by column + row * 8). AA_RECORD_EMPTY past
// the end.
static unsigned ItemAt(const AaGlobals *g, const AaListCursor *c)
{
	const uint8_t *list = c->profiles ? g->screen->profile : g->screen->evidence;
	unsigned sel = AaList_Selected(c);

	return sel < AA_RECORD_SLOTS ? list[sel] : AA_RECORD_EMPTY;
}

// The four sites that write `rec->selected` (0x02092370, 0x0209238C,
// 0x02095948, 0x02095964): the list on show and the cursor's product.
static void Choose(AaGlobals *g, const AaListCursor *c)
{
	g->screen->profiles = c->profiles;
	g->screen->selected = (uint8_t) AaList_Selected(c);
}

// Whether the present routine (sub_02031514) runs this frame: always,
// unless the script is asking for a present (flags1 bit 8, opcode 21) --
// then only once the answer banner is up, the main context's +0x82 at
// 0xFFFC (src/aa_fx.c). The list and the detail both test it
// (0x02095968, 0x02092390); without it X presented before the banner
// had risen (the routine review, 2026-10-26).
#define CTX_WORD_82 7u                  // +0x82, mode word 7
static int PresentOpen(const AaCtx *ctx, const AaGlobals *g)
{
	return !(g->flags1 & AA_GF1_BIT8) || ctx->mode_words[CTX_WORD_82] == 0xFFFCu;
}

// sub_02083868(col): the cursor's column, and the textures for the item
// now under it (sub_02083C70, sub_02083CB4). The port's textures are
// the item's three blocks, which AaPort_ItemArt loads.
static void Show(AaGlobals *g)
{
	unsigned item = ItemAt(g, Cursor(g->touch));

	if (item != AA_RECORD_EMPTY)
		AaPort_ItemArt(item);
}

static void CursorCol(AaGlobals *g, unsigned col)
{
	SetCol(Cursor(g->touch), col);
	Show(g);
}

// The four page-landing helpers, 0x02084638 / 0x020846E4 / 0x02084790 /
// 0x0208486C: the row a turn lands on and the column clamped to that
// page (`reload` is their third argument: the page's icons again).
//
//     last:  row = last_row;   col = min(col, on_page - 1)
//     first: row = 0;          the same clamp
//     on:    row++;            col = col < on_page ? col : (on_page < 5 ? 0 : on_page - 1)
//     back:  row--;            the same clamp as `last`
static void LandRow(AaGlobals *g, unsigned row, unsigned col, int wrap_short)
{
	AaListCursor *c = Cursor(g->touch);
	unsigned on;

	SetRow(c, row);
	on = OnPage(g, c);
	if (on != 0 && col > on - 1)
		col = (wrap_short && on < 5) ? 0 : on - 1;
	SetCol(c, col);
	Show(g);
}

static void LandByCode(AaGlobals *g, unsigned code)
{
	AaListCursor *c = Cursor(g->touch);
	unsigned col = code & AA_LIST_TURN_COL;

	if (code & AA_LIST_TURN_BACK)
		LandRow(g, Row(c) - 1u, col, 0);            /* 0x0208486C */
	else if (code & AA_LIST_TURN_ON)
		LandRow(g, Row(c) + 1u, col, 1);            /* 0x02084790 */
	else if (code & AA_LIST_TURN_START)
		LandRow(g, 0, col, 0);                      /* 0x020846E4 */
	else if (code & AA_LIST_TURN_END)
		LandRow(g, c->profiles ? c->profile_last_row : c->last_row, col, 0);
	else
		CursorCol(g, col);                          /* sub_02083868 */
}

// sub_02084A1C: the screen's elements -- two a slot (a tap-or-press
// with the slot's own handler, a drag with the pool's) for the items on
// this page, and the two page arrows when there is more than one page.
// The detail takes only the arrows, and only with two or more items.
static void TakeElements(AaGlobals *g, AaTouchScreen *s, unsigned kind)
{
	AaTouch *t = g->touch;
	AaListCursor *c = Cursor(t);
	unsigned i, on;
	int e;

	AaInv_FreeElements(g, s);
	if (kind == AA_TS_RECORD) {
		on = OnPage(g, c);
		for (i = 0; i < on && s->taken + 2u <= AA_TOUCH_ELEMENTS; ++i) {
			unsigned x = GRID_X0 + (i & 3u) * GRID_STEP;
			unsigned y = GRID_Y0 + (i >> 2) * GRID_STEP;

			e = AaElement_TakeFirst(g->elements, x, y, GRID_SIDE, GRID_SIDE,
			                        i, AA_HIT_PRESS);
			if (e >= 0)
				s->element[s->taken++] = (uint8_t) e;
			e = AaElement_TakeFirst(g->elements, x, y, GRID_SIDE, GRID_SIDE,
			                        i, AA_HIT_DRAG);
			if (e >= 0)
				s->element[s->taken++] = (uint8_t) e;
		}
		if ((c->profiles ? c->profile_last_row : c->last_row) == 0)
			return;
		// The list's arrows: 0x020B1264's rectangles, press kind
		// (0x02084BFC, 0x02084C94).
		e = AaElement_TakeFirst(g->elements, 0, LIST_ARROW_Y, LIST_ARROW_W, LIST_ARROW_H,
		                        0x10, AA_HIT_PRESS);
		if (e >= 0 && s->taken < AA_TOUCH_ELEMENTS)
			s->element[s->taken++] = (uint8_t) e;
		e = AaElement_TakeFirst(g->elements, LIST_ARROW_RIGHT_X, LIST_ARROW_Y,
		                        LIST_ARROW_W, LIST_ARROW_H, 0x11, AA_HIT_PRESS);
		if (e >= 0 && s->taken < AA_TOUCH_ELEMENTS)
			s->element[s->taken++] = (uint8_t) e;
		return;
	}
	if (Count(g, c->profiles) < 2u)
		return;
	e = AaElement_TakeFirst(g->elements, 0, ARROW_Y, ARROW_W, ARROW_H, 0x10, AA_HIT_TAP);
	if (e >= 0 && s->taken < AA_TOUCH_ELEMENTS)
		s->element[s->taken++] = (uint8_t) e;
	e = AaElement_TakeFirst(g->elements, ARROW_RIGHT_X, ARROW_Y, ARROW_W, ARROW_H,
	                        0x11, AA_HIT_TAP);
	if (e >= 0 && s->taken < AA_TOUCH_ELEMENTS)
		s->element[s->taken++] = (uint8_t) e;
}

// sub_020837B4: the one item that can be presented outside Present --
// an evidence item whose row at 0x020AB048 has 0x54 at +0, from the
// investigation's [4] with the script context's +0x64 set, b3 not 2.
// Only item 0x90 has that +0, a fifth-case item past the port's
// AA_ITEMS, so in cases 1-4 the answer is always no.
static int SpecialPresent(const AaGlobals *g)
{
	(void) g;
	return 0;
}

// sub_0208368C: the item under the cursor has a Check -- +0xA of its
// row at 0x020AB048 -- which puts the Check plate up. Sections 0x11
// and 0x12 add a flag test the fifth case owns.
static int HasCheck(const AaGlobals *g)
{
	unsigned item = ItemAt(g, &g->touch->cursor);

	if (item >= AA_ITEMS)
		return 0;
	return aa_item_check[item] != 0;
}

// sub_0208E244(sl, 0xC): the button set by the plates showing.
static void ButtonSet(AaGlobals *g)
{
	AaTouch *t = g->touch;

	if (g->state_b3 == 1 || g->state_b3 == 2)
		t->busy_byte = HasCheck(g) ? 0x18 : 0x1A;
	else if (SpecialPresent(g))
		t->busy_byte = 0x18;
	else
		t->busy_byte = HasCheck(g) ? 0x10 : 0x12;
}

// The layout the entry and every return ask for, by how the record was
// opened (0x02095DE0 in mode 0, repeated in mode 8's phase 5).
static void EntryLayout(AaGlobals *g)
{
	AaTouch *t = g->touch;

	if (t->by_present) {
		AaTouch_Layout(t, LAYOUT_RECORD);
		AaPiece_Bits(&t->pieces, PIECE_BACK, AA_PIECE_WANTED, 1);
		t->busy_byte = SET_PRESENT;
	} else if (g->state_b3 == 1 || g->state_b3 == 2) {
		AaTouch_Layout(t, LAYOUT_TRIAL);
		t->busy_byte = SET_TRIAL;
	} else if (g->state_b3 == 3) {
		AaTouch_Layout(t, LAYOUT_RECORD);
		AaPiece_Bits(&t->pieces, PIECE_BACK, AA_PIECE_WANTED, 1);
		AaPiece_Bits(&t->pieces, PIECE_PROFILES, AA_PIECE_WANTED, 1);
		t->busy_byte = SET_FORCED;
	} else {
		AaTouch_Layout(t, LAYOUT_RECORD);
		t->busy_byte = SET_PLAIN;
	}
	if (g->flags1 & AA_GF1_BIT8) {
		AaPiece_Bits(&t->pieces, PIECE_BACK, AA_PIECE_WANTED, 1);
		t->busy_byte = SET_TRIAL_PRESENT;
	}
}

// The list's own furniture pieces for a tab: its plate first, then six
// (the pairs 0x26/0x29 or 0x25/0x28, 0x2E, 0x2B-0x2D). `first` 1 leaves
// the plate out, as a flip's phase 2 does.
static void TabPieces(AaTouch *t, int profiles, int on, unsigned first)
{
	static const uint8_t evidence[] = { 7, 0x26, 0x29, 0x2E, 0x2B, 0x2C, 0x2D };
	static const uint8_t profile[] = { 0x14, 0x25, 0x28, 0x2E, 0x2B, 0x2C, 0x2D };
	const uint8_t *set = profiles ? profile : evidence;
	unsigned i;

	for (i = first; i < 7u; ++i)
		AaPiece_Bits(&t->pieces, set[i], AA_PIECE_WANTED, !on);
}

// A tab flip's phase 0 (0x02094C0C-0x02094D50, 0x02091454-0x02091598):
// the old tab's plate and six off, and already the incoming tab's plate
// wanted, so it starts its entrance while the old plate turns over.
static void TabFlipOut(AaTouch *t, int profiles)
{
	AaPiece_Remember(&t->pieces);
	TabPieces(t, profiles, 0, 0);
	AaPiece_Bits(&t->pieces, profiles ? PIECE_PROFILES : PIECE_EVIDENCE,
	             AA_PIECE_WANTED, 0);
}

// The Present plate and its set, as the pad path's tail and mode 5's
// phase 3 do it (0x02085300): the plate only for the special item.
static void PresentPlate(AaGlobals *g)
{
	AaTouch *t = g->touch;

	if (g->state_b3 == 1 || g->state_b3 == 2 || t->by_present)
		return;
	if (SpecialPresent(g)) {
		AaPiece_Bits(&t->pieces, PIECE_PRESENT, AA_PIECE_WANTED, 0);
		t->busy_byte = SET_TRIAL;
	} else {
		AaPiece_Bits(&t->pieces, PIECE_PRESENT, AA_PIECE_WANTED, 1);
		t->busy_byte = SET_PLAIN;
	}
}

// sub_02084EB4: **the pad's walk of the grid.** Right and Left step
// the column; Up and Down move by four, the other row of the page,
// only when that row has a slot to land on. Off either end is a page
// turn when the list has more than one page -- the code goes to +0xB8
// and mode 4 slides -- or a wrap to the page's own far column when it
// has one. Then the pen's verdict at +0xE33, and the Present plate.
static void PadWalk(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;
	unsigned on, col, to;
	int pages;

	(void) ctx;
	if (Count(g, c->profiles) == 1u)
		return;
	on = OnPage(g, c);
	col = Col(c);
	to = col;
	if (pad->pressed & AA_KEY_RIGHT) {
		to = col + 1u;
	} else if (pad->pressed & AA_KEY_LEFT) {
		to = col - 1u;
	} else if (pad->pressed & (AA_KEY_UP | AA_KEY_DOWN)) {
		if (col < 4u) {
			if (col + 4u < on)
				to = col + 4u;
		} else {
			to = col - 4u;
		}
	}
	pages = (c->profiles ? c->profile_last_row : c->last_row) != 0;
	if (to != col) {
		AaSound_Effect(EFFECT_MOVE_CURSOR);
		if ((int) to > (int) on - 1) {
			if (pages) {
				int more = Row(c) < (c->profiles ? c->profile_last_row : c->last_row);

				s->byteb8 = (uint8_t) (more ? (on - 1 < 4u ? 0x20 : 0x24)
				                            : (on - 1 < 4u ? 0x40 : 0x44));
				t->mode[d] = 4;
				t->phase[d] = 0;
			} else {
				CursorCol(g, on - 1 < 4u ? 0u : 4u);
			}
		} else if ((int) to < 0) {
			if (pages) {
				s->byteb8 = (uint8_t) (Row(c) != 0 ? 0x13 : 0x83);
				t->mode[d] = 4;
				t->phase[d] = 0;
			} else {
				CursorCol(g, on - 1 < 3u ? on - 1 : 3u);
			}
		} else if (to == 4u && col == 3u) {
			if (pages) {
				int more = Row(c) < (c->profiles ? c->profile_last_row : c->last_row);

				s->byteb8 = (uint8_t) (more ? 0x20 : 0x40);
				t->mode[d] = 4;
				t->phase[d] = 0;
			} else {
				CursorCol(g, 0);
			}
		} else if (to == 3u && col == 4u) {
			if (pages) {
				s->byteb8 = (uint8_t) (Row(c) != 0 ? 0x17 : 0x87);
				t->mode[d] = 4;
				t->phase[d] = 0;
			} else {
				CursorCol(g, on - 1 < 7u ? on - 1 : 7u);
			}
		} else {
			CursorCol(g, to);
		}
		if (g->state_b3 == 1 || g->state_b3 == 2 || t->by_present)
			return;
		PresentPlate(g);
		return;
	}
	// The pen's verdict (0x02085380): the tap handlers leave it.
	if (t->tap_verdict == 0)
		return;
	if (t->tap_verdict == 1) {
		CursorCol(g, col);
	} else if (t->tap_verdict == 2 && pages) {
		s->byteb8 = (uint8_t) (Row(c) != 0 ? 0x10 : 0x80);
		t->mode[d] = 4;
		t->phase[d] = 0;
	} else if (t->tap_verdict == 3 && pages) {
		int more = Row(c) < (c->profiles ? c->profile_last_row : c->last_row);

		s->byteb8 = (uint8_t) (more ? 0x20 : 0x40);
		t->mode[d] = 4;
		t->phase[d] = 0;
	}
	AaSound_Effect(EFFECT_MOVE_CURSOR);
	t->tap_verdict = 0;
	if (g->state_b3 == 1 || g->state_b3 == 2 || t->by_present)
		return;
	PresentPlate(g);
}

// **The pen's handlers for the list's elements** (the mouse's way in,
// D16). 0x02083950, a slot: on the tab's own cursor (+2, or +5 for the
// profiles), a slot other than the one it is on becomes it, +0xE33 is 1
// and the screen's +0x3B (the cursor frame) is set; the same slot does
// nothing here. 0x020839DC and 0x02083A94, the arrows: on the list
// (kind 0x0B), +0xE33 is 3 (a page on) or 2 (a page back) when the pen
// first comes down (their [..] == 4); the held pen's repeat after 0x14
// frames, then every 0xA, is a stylus's and is not here, and their
// other kinds' calls (sub_020367EC, sub_02036818) are not the list's.
// PadWalk above reads +0xE33 on the list's next frame.
void AaRecord_TapSlot(AaGlobals *g, unsigned col)
{
	AaTouch *t = g->touch;
	AaListCursor *c = Cursor(t);
	uint8_t *at = c->profiles ? &c->profile_col : &c->col;

	if (*at == col)
		return;
	*at = (uint8_t) col;
	t->tap_verdict = 1;
	AaInv_Scr(t)->byte3b = 1;
}

void AaRecord_TapArrow(AaGlobals *g, int on)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0u;

	if (t->state[d] == AA_TS_RECORD)
		t->tap_verdict = (uint8_t) (on ? 3u : 2u);
}

// The trial's present, sub_02031514 (src/aa_trial.c): b3 1 is the
// trial's; b3 2 is answered where the list reads X below.
static void TrialPresent(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaState_TrialPresent(ctx, g, pad);
}

// **Present**, from the list's mode 9 and the detail's mode 5 (b3 = 2):
// the cursor saved for the record's return, the parent screen made the
// dialogue (0A at mode 0), and the message sub_020304CC finds for the
// item, the room and the character on screen, run with the window
// sliding in (sub_020250B4, sub_0201C4B0(5)).
static unsigned PresentMessage(const AaGlobals *g, unsigned item)
{
	unsigned section = g->section < AA_PRESENT_SECTIONS ? g->section : 0u;
	const AaPresentRange *r = &aa_present_range[section];
	unsigned character = g->character ? g->character->character : 0u;
	unsigned i, miss;

	if (r->count == 0)
		return 0;
	miss = aa_present_rows[r->first].miss;
	for (i = 0; i < r->count; ++i) {
		const AaPresentRow *row = &aa_present_rows[r->first + i];

		if (row->character == character && row->room == g->room_index) {
			miss = row->miss;
			if (row->item == item)
				return row->hit;
		}
	}
	return miss;
}

static void Present(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaListCursor *c = Cursor(t);
	unsigned item = ItemAt(g, c);
	unsigned msg;

	c->saved_row = c->row;
	c->saved_col = c->col;
	t->restore_cursor = 1;
	// **In place, not popped** (0x02093B8C's case 2 writes 0x0A over
	// this record and leaves the depth alone): the dialogue takes the
	// list's slot above the panel, and its mode 3 turns the slot back
	// into the list, in Present mode, when the message halts. The port
	// popped here until 2026-09-23 and wrote the dialogue over the
	// panel, which left the record with no way back to the menu.
	t->state[t->depth] = AA_TS_DIALOGUE;
	t->mode[t->depth] = 0;
	t->phase[t->depth] = 0;
	t->state_b3[t->depth] = 0;
	msg = PresentMessage(g, item);
	if (msg == 0) {
		g->state_trap = 1;
		return;
	}
	AaVm_GoTo(ctx, g, msg);
	AaFrame_WindowStart(ctx, g, 5);
}

// The list's leaving by b3, shared by mode 9's phase 2 and the detail's
// mode 5 phase 3 (0x02093CF0, 0x02090410).
static void LeaveBy(AaCtx *ctx, AaGlobals *g, unsigned b3)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (b3) {
	case 1:
		AaTouch_Pop(t);
		break;
	case 2:
		Present(ctx, g);
		break;
	case 3:
		AaTouch_Pop(t);
		break;
	case 4:
		t->phase[d]++;          /* to the screen 0x10 the fifth case owns */
		break;
	default:
		AaTouch_Pop(t);
		g->sub_state = 1;
		break;
	}
}

// The detail's own leaving by b3 (0x020904B8), which is not the list's:
// it sets the depth outright, and **presents from the list's depth** --
// one down, where the dialogue takes the list's slot, as it does when the
// list presents. Through the list's LeaveBy the dialogue took the
// detail's slot over the list, and when its message halted the list came
// back with neither C nor A working (the user, perf9: presenting the
// passport from its description).
static void DetailLeaveBy(AaCtx *ctx, AaGlobals *g, unsigned b3)
{
	AaTouch *t = g->touch;
	unsigned d = t->depth;

	switch (b3) {
	case 1:
		t->depth = 0;
		break;
	case 2:
		t->depth = d - 1u;
		Present(ctx, g);
		break;
	case 3:
		t->depth = d - 2u;
		break;
	case 4:
		t->phase[d]++;
		break;
	default:
		t->depth = d - 1u;
		g->sub_state = 1;
		break;
	}
}

// -- state 0B, the list -------------------------------------------------

// Mode 0, sub_02095D00: the cursor block set up by how the record was
// opened, the layout, the art, and the slides' starting places.
static void ListSetup(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;
	unsigned n;

	(void) ctx;
	if (t->phase[d] == 0) {
		c->profiles = 1;        /* the tab reads 1 through the entry and flips to 0 */
		c->profile_col = 0;
		c->col = 0;
		c->profile_row = 0;
		c->row = 0;
		n = g->screen->evidence_count;
		c->last_row = (uint8_t) (n ? (n - 1u) / 8u : 0u);
		n = g->screen->profile_count;
		c->profile_last_row = (uint8_t) (n ? (n - 1u) / 8u : 0u);
		if (g->state_b3 == 3) {
			// The script's forced show: the cursor on the item at
			// globals + 0x3F, or the list's end when it is not there.
			unsigned i, count = g->screen->evidence_count;

			for (i = 0; i < count; ++i)
				if (g->screen->evidence[i] == g->popup_item)
					break;
			if (i < count) {
				c->row = (uint8_t) (i / 8u);
				c->col = (uint8_t) (i % 8u);
			} else {
				unsigned left;

				c->row = c->last_row;
				left = count - c->row * 8u;
				if (left > 8u)
					left = 8u;
				c->col = (uint8_t) (left ? left - 1u : 0u);
			}
			t->state_b3[d] = 3;
			t->byte_ea8 = 1;
		} else if (t->restore_cursor == 1) {
			c->row = c->saved_row;
			c->col = c->saved_col;
			if (c->col + c->row * 8u >= AA_RECORD_SLOTS
			    || g->screen->evidence[c->col + c->row * 8u] == AA_RECORD_EMPTY) {
				c->row = 0;
				c->col = 0;
			}
			t->restore_cursor = 0;
		}
		AaInv_FreeElements(g, s);
		c->profiles = 0;
		EntryLayout(g);
		c->profiles = 1;
		/* sub_02019878 x3: the tab and bar art; sub_0204301C sai_11,
		   sai_13; the eight icons of both pages (0x0208455C,
		   0x02084480) and both tabs' name, icon and detail textures. */
		c->profiles = 0;
		Show(g);
		c->profiles = 1;
		AaTouch_ScreenFill1C(s);        /* 0x020960F8: the record's slots cleared */
		s->cursor_x = 0x20;
		s->cursor_y = 0x24;
		s->word28 = 0xC0;       /* the table's [0x20]: the bar's x */
		s->word2a = 0x13;
		s->word3e = GRID_X0;    /* the rect of column 0 */
		s->word40 = GRID_Y0;
		s->word42 = 10;
		s->byte3b = 1;
		s->word58 = 0xFF;
		s->byte55 = 1;
		s->word78 = 0;
		s->byte6f = 1;
		s->word8e = (uint16_t) PLATE_BELOW;
		s->worda6 = PLATE_BELOW;
		s->worda8 = 0x38;
		s->wordac = 0x60;
		c->slide = ENTRY_COUNT;
		t->phase[d]++;
	} else if (t->phase[d] == 1 && AaPiece_Cleared(&t->pieces)) {
		AaPort_TouchArt((g->state_b3 == 1 || g->state_b3 == 2) ? 5 : 8);
		t->mode[d] = 1;
		t->phase[d] = 0;
	}
	// Every phase: the tab's flip counts on to 180.
	if (c->slide + FLIP_STEP < FLIP_END)
		c->slide = (uint16_t) (c->slide + FLIP_STEP);
	else
		c->slide = FLIP_END;
}

// Mode 1, sub_02095B38: the two bottom plates rise and the tab finishes
// its flip (seven frames); then, once the pieces have settled, the
// elements are taken and the list waits at mode 2 -- or a forced show
// goes to mode 6.
static void ListEnter(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	(void) ctx;
	if (t->phase[d] == 0) {
		int v = (int16_t) s->word8e + PLATE_STEP;

		s->word8e = (uint16_t) (v < 0 ? v : 0);
		v = s->worda6 + PLATE_STEP;
		s->worda6 = (int16_t) (v < 0 ? v : 0);
		if (c->slide + FLIP_STEP < FLIP_END)
			c->slide = (uint16_t) (c->slide + FLIP_STEP);
		else
			c->slide = FLIP_END;
		if ((int16_t) s->word8e != 0 || s->worda6 != 0)
			return;
		if (c->slide == FLIP_END) {
			c->profiles = 0;
			c->slide = 0;
			t->phase[d]++;
		}
		return;
	}
	if (t->phase[d] != 1)
		return;
	if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
		return;
	if (g->state_b3 == 3) {
		t->mode[d] = 6;
		t->phase[d] = 0;
		return;
	}
	if (t->demo) {
		g->state_trap = 1;      /* mode 10: the fifth case's guided record */
		return;
	}
	t->busy_word = 0;
	if (t->request == REQ_ADVANCE_TEXT) {
		AaTouch_Pop(t);
		return;
	}
	t->request = 0;
	TakeElements(g, s, AA_TS_RECORD);
	s->word3e = (int16_t) (GRID_X0 + (Col(c) & 3u) * GRID_STEP);
	s->word40 = (int16_t) (GRID_Y0 + (Col(c) >> 2) * GRID_STEP);
	s->byte3b = 0;
	t->mode[d] = 2;
	t->phase[d] = 0;
}

// Mode 2, sub_020954C0: **the list waiting.** The pad walks the grid;
// the requests are Present (0x1B), open (0x1A) and Back (0x19, or B);
// R flips the tab. With b3 1 or 2 the trial's present runs instead.
static void ListInput(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	if (t->phase[d] == 1) {
		// The trial's present ran a frame: wait for the pieces.
		if (g->state_b3 == 1 || g->state_b3 == 2)
			TrialPresent(ctx, g, pad);
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			return;
		t->busy_word = 0;
		t->phase[d]--;
		return;
	}
	if (t->phase[d] != 0)
		return;
	if (t->request == 0) {
		// sub_02036BA4(0, 0, 0xFF, 0xC0): the pen anywhere on the
		// screen quiets the pad's four directions. No pen here.
		s->byte3b = 0;
		PadWalk(ctx, g, pad);
	}
	s->word3e = (int16_t) (GRID_X0 + (Col(c) & 3u) * GRID_STEP);
	s->word40 = (int16_t) (GRID_Y0 + (Col(c) >> 2) * GRID_STEP);
	if (t->mode[d] != 2)
		return;
	if (t->request == REQ_REC_PRESENT) {
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		s->byte3b = 0;
		if (d >= 1 && t->state[d - 1] == AA_TS_TEXT2) {
			t->depth = 0;
			t->mode[0] = 6;
			t->phase[0] = 0;
			t->state_b3[0] = 0;
			return;
		}
		if (t->state[0] != AA_TS_PANEL) {
			if (d >= 1 && t->state[d - 1] == AA_TS_TEXT) {
				t->mode[d] = 9;
				t->phase[d] = 0;
				t->state_b3[d] = 1;
			}
			return;
		}
		t->mode[d] = 9;
		t->phase[d] = 0;
		t->state_b3[d] = (uint8_t) (g->sub_state == 7 ? 3 : 2);
		return;
	}
	if (t->request == REQ_REC_OPEN) {
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		AaSound_Effect(EFFECT_OPEN);
		t->mode[d] = 7;
		t->phase[d] = 0;
		return;
	}
	// The DS gates the pad's B off in Present mode (`&& !by_present` in
	// 0x020957E4) and leaves the Back *plate*; the port's B stands for
	// that plate there (DIFFERENCES.md), so the gate is only the trial
	// present's (bit 8), which has no way out but an item.
	if (t->request == REQ_REC_BACK
	    || ((pad->pressed & AA_KEY_B) && !(g->flags1 & AA_GF1_BIT8))) {
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		// **The way out is the saved word put back whole** (0x020957E4):
		// b3 2 rewrites it first as the investigation's [9] at b2 3.
		if (g->state_b3 == 2)
			g->return_state = 0x00030904u;
		AaInv_SetGameWord(g, g->return_state);
		AaSound_Effect(EFFECT_BACK);
		t->mode[d] = 3;
		t->phase[d] = 0;
		return;
	}
	if (g->state_b3 != 1 && g->state_b3 != 2) {
		if (pad->pressed & AA_KEY_R) {
			AaSound_Effect(EFFECT_TAB);
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			t->mode[d] = 5;
			t->phase[d] = 0;
			return;
		}
		if ((t->byte_e4e & 1u) && (pad->pressed & AA_KEY_X)) {
			AaSound_Effect(EFFECT_CHOOSE);
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			t->mode[d] = 9;
			t->phase[d] = 0;
			t->state_b3[d] = 4;
		}
		return;
	}
	// b3 1 or 2: the item chosen is the record's, then the trial's
	// present routine (sub_02031514) -- for b3 2, X presents from the
	// investigation: effect 0x2B, the game word 0x104, request 0x1B.
	Choose(g, c);
	if (!PresentOpen(ctx, g))       /* 0x02095968-0x02095990 */
		return;
	if (g->state_b3 == 2) {
		if (pad->pressed & AA_KEY_X) {
			AaSound_Effect(EFFECT_CHOOSE);
			AaInv_SetGameWord(g, IDLE_WORD);
			AaTouch_Request(t, REQ_REC_PRESENT, g->lives);
		}
		return;
	}
	TrialPresent(ctx, g, pad);
}

// Mode 3, sub_02095398: leaving -- the two plates drop (seven frames)
// and the record pops; a forced show hands b3 3 to the parent.
static void ListLeave(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:
		s->byte3b = 1;
		t->phase[d]++;
		break;
	case 1: {
		int v = (int16_t) s->word8e - PLATE_STEP;

		s->word8e = (uint16_t) (v < PLATE_BELOW ? PLATE_BELOW : v);
		v = s->worda6 - PLATE_STEP;
		s->worda6 = (int16_t) (v < PLATE_BELOW ? PLATE_BELOW : v);
		c->slide = (uint16_t) (c->slide + FLIP_STEP < ENTRY_COUNT
		                       ? c->slide + FLIP_STEP : ENTRY_COUNT);
		if ((int16_t) s->word8e == PLATE_BELOW && s->worda6 == PLATE_BELOW
		    && c->slide == ENTRY_COUNT)
			t->phase[d]++;
		break;
	}
	case 2:
		AaTouch_Pop(t);
		if (t->byte_ea8 == 1) {
			ctx->flags |= AA_CF_ADVANCE;    /* [0x020CF4B4] |= 2 */
			t->state_b3[t->depth] = 3;
		}
		break;
	default:
		break;
	}
}

// Mode 4, sub_02094FB0: **a page turn.** The row it heads to from the
// code the walk left, the incoming page's icons, sixteen frames of
// slide, then the landing helper for the code.
static void ListTurn(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;
	unsigned code = s->byteb8;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		c->target_row = (uint8_t) AaList_TurnRow(c, code);
		/* 0x02083B4C(sl, target_row, tab): the target page's icons */
		if (code & (AA_LIST_TURN_BACK | AA_LIST_TURN_END))
			s->word60 = (int16_t) -PAGE_SPAN;    /* the page comes from the left */
		else
			s->word60 = PAGE_SPAN;
		s->byte3b = 1;
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		t->phase[d]++;
		break;
	case 1:
		if (s->word60 > 0) {
			s->word60 = (int16_t) (s->word60 - PAGE_STEP);
			if (s->word60 > 0)
				break;
		} else {
			s->word60 = (int16_t) (s->word60 + PAGE_STEP);
			if (s->word60 < 0)
				break;
		}
		s->word60 = 0;
		t->phase[d]++;
		LandByCode(g, code);
		break;
	case 2:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		Show(g);
		t->busy_word = 0;
		if (t->demo) {
			g->state_trap = 1;
			break;
		}
		TakeElements(g, s, AA_TS_RECORD);
		t->mode[d] = 2;
		t->phase[d] = 0;
		if (g->state_b3 == 1 || g->state_b3 == 2 || t->by_present)
			break;
		PresentPlate(g);
		break;
	default:
		break;
	}
}

// Mode 5, sub_02094BBC: **the tab flips** -- the old furniture off, the
// plate turning over eighteen frames, the other list's furniture on,
// and the list again at its remembered cursor.
static void ListTab(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		TabFlipOut(t, c->profiles);
		s->byte3b = 1;
		c->slide = 0;
		t->phase[d]++;
		break;
	case 1:
		c->slide = (uint16_t) (c->slide + FLIP_STEP);
		if (c->slide < FLIP_END)
			break;
		c->slide = 0;
		c->profiles = (uint8_t) (1u - c->profiles);
		// From here the name bar draws the new tab's own texture
		// (0x02092D14), which holds that tab's item: the port's one name
		// buffer is loaded with it now (the DS reloads Profiles' at phase
		// 3, 0x02094F10, the same item).
		Show(g);
		t->phase[d]++;
		break;
	case 2:
		if (!AaPiece_Cleared(&t->pieces))
			break;
		AaPiece_Remember(&t->pieces);
		TabPieces(t, c->profiles, 1, 1);    /* the six; the plate came in at phase 0 */
		t->phase[d]++;
		break;
	case 3:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		t->busy_word = 0;
		TakeElements(g, s, AA_TS_RECORD);
		if (g->state_b3 != 1 && g->state_b3 != 2 && !t->by_present)
			PresentPlate(g);
		t->mode[d] = 2;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

// Mode 6, sub_02094A00: **a forced show** (b3 3): the cursor frame on
// the item, blinking for forty-five frames, then -- once the pop-up's
// slide up has parked and the script is at its wait -- any key takes
// it on: the same tilemap slide carries on round the ring at fourteen
// a frame (sub_0201B378(3, 0xE)) until it parks again, and the list
// leaves. Game state 8 steps that slide (Popup8Wait2, Popup8Down).
static void ListForced(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	switch (t->phase[d]) {
	case 0:
		s->word3e = (int16_t) (GRID_X0 + (Col(c) & 3u) * GRID_STEP);
		s->word40 = (int16_t) (GRID_Y0 + (Col(c) >> 2) * GRID_STEP);
		s->byte39 = FORCED_BLINK;
		t->phase[d]++;
		break;
	case 1:
		if (s->byte39) {
			s->byte39--;
			s->byte3b = (uint8_t) ((s->byte39 / 5u) & 1u);   /* DAT_02094BAC: /5 */
			break;
		}
		t->phase[d]++;
		break;
	case 2:
		t->busy_word = 0;
		t->request = 0;
		t->phase[d]++;
		break;
	case 3:
		if (g->screen->step != 0)
			break;
		if (!(ctx->flags & AA_CF_IN_WAIT))
			break;
		if (!(pad->pressed & (AA_KEY_A | AA_KEY_B)))
			break;
		AaSound_Effect(EFFECT_CHOOSE);
		AaScreen_SlideStart(g->screen, FORCED_WIPE_KIND, FORCED_WIPE_STEP);
		t->phase[d]++;
		break;
	case 4:
		if (g->screen->step == 0) {
			t->mode[d] = 3;
			t->phase[d] = 0;
		}
		break;
	default:
		break;
	}
}

// Mode 7, sub_020943B0 (the English half, globals + 4 == 1): **the list
// becomes the detail.** The chosen icon shrinks, the cursor frame eases
// to (0x13, 0x26), the header's words slide to their detail places, and
// when the last two land the detail screen is pushed with this one
// parked at mode 8 for the way back.
static void ListToDetail(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;
	int v, delta;

	(void) ctx;
	if (t->phase[d] == 1) {
		if (s->byte1f) {
			s->byte1f--;
			return;
		}
		// DAT_020949FC = 0x0000080B: this record to mode 8, phase 0.
		t->mode[d] = 8;
		t->phase[d] = 0;
		t->state_b3[d] = 0;
		AaTouch_Push(t, AA_TS_DETAIL);  /* with this record's +4, the texture bank */
		return;
	}
	if (t->phase[d] != 0)
		return;
	s->byte6f = 0;
	s->byte55 = 0;
	v = s->word58 - ICON_SHRINK;
	s->word58 = (int16_t) (v < 1 ? 0 : v);
	// The frame eases 0.4 of the way each frame, then closes by 8.
	delta = 0x13 - s->word3e;
	s->word3e = (int16_t) (s->word3e + (delta * 2) / 5);
	delta = 0x26 - s->word40;
	s->word40 = (int16_t) (s->word40 + (delta * 2) / 5);
	v = s->word3e - 0x13;
	if (v > 0 && v <= 0xB)
		s->word3e = (int16_t) (s->word3e - 8 < 0x14 ? 0x13 : s->word3e - 8);
	else if (v < 0 && v > -0xC)
		s->word3e = (int16_t) (s->word3e + 8 < 0x13 ? s->word3e + 8 : 0x13);
	v = s->word40 - 0x26;
	if (v > 0 && v <= 8)
		s->word40 = (int16_t) (s->word40 - 8 < 0x27 ? 0x26 : s->word40 - 8);
	else if (v < 0 && v > -9)
		s->word40 = (int16_t) (s->word40 + 8 < 0x26 ? s->word40 + 8 : 0x26);
	s->cursor_x = (int16_t) (s->cursor_x + 8 < 0x60 ? s->cursor_x + 8 : 0x60);
	s->cursor_y = (int16_t) (s->cursor_y - 2 < 0x27 ? 0x26 : s->cursor_y - 2);
	s->word28 = (int16_t) (s->word28 - 8 < 0x86 ? 0x85 : s->word28 - 8);
	if (s->cursor_x == 0x60 && s->word28 == 0x85 && s->word58 == 0) {
		s->word2a = (int16_t) (s->word2a + 3 < 0x42 ? s->word2a + 8 : 0x42);
		s->word78 = (int16_t) (s->word78 + 3 < 0x30 ? s->word78 + 8 : 0x30);
	}
	if (s->word3e == 0x13 && s->word40 == 0x26 && s->word2a > 0x2C)
		s->word42 = (int16_t) (s->word42 + 3 < 0x22 ? s->word42 + 8 : 0x22);
	s->worda8 = (int16_t) (s->worda8 - 0x20 < 0x29 ? 0x28 : s->worda8 - 0x20);
	s->wordac = (int16_t) (s->wordac - 0x20 < 0x41 ? 0x40 : s->wordac - 0x20);
	if (s->word2a != 0x42 || s->word42 != 0x22)
		return;
	s->byte1f = 1;
	t->phase[d]++;
}

// Mode 8, sub_02093E38: **the detail has popped; the list comes back.**
// The icons of the page again, the frame slides out to the right as the
// header's words go home, a count-in of nine frames, the words reset,
// the layout and art again, and the list waits at mode 2.
static void ListFromDetail(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;
	int v, done;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		/* 0x0208455C, 0x02084480: both pages' icons; the tab's textures */
		Show(g);
		t->phase[d]++;
		break;
	case 1:
		v = s->word78 - 8;
		if (v > 0) {
			s->word78 = (int16_t) v;
			break;
		}
		s->word78 = 0;
		s->byte6f = 1;
		t->phase[d]++;
		break;
	case 2:
		done = 1;
		v = s->word58 + 0x18;
		if (v > 0xFF) {
			s->word58 = ICON_FULL;
		} else {
			s->word58 = (int16_t) v;
			s->word3e = (int16_t) (s->word3e + 0x18);
			done = 0;
		}
		v = s->cursor_x - 8;
		s->cursor_x = (int16_t) (v < 0x21 ? 0x20 : v);
		if (v > 0x20)
			done = 0;
		v = s->cursor_y - 8;
		s->cursor_y = (int16_t) (v < 0x25 ? 0x24 : v);
		if (v > 0x24)
			done = 0;
		v = s->word28 - 8;
		s->word28 = (int16_t) (v > 0xC0 ? v : 0xC0);
		if (v > 0xC0)
			done = 0;
		v = s->word2a - 8;
		s->word2a = (int16_t) (v < 0x14 ? 0x13 : v);
		if (v >= 0x14)
			done = 0;
		if (!done)
			break;
		s->worda8 = 0x38;
		s->wordac = 0x60;
		// The English layout (globals + 4 == 1) goes straight to the
		// reset; the Japanese counts nine frames down first (phase 3).
		t->phase[d] = 4;
		break;
	case 3:
		c->slide = (uint16_t) (c->slide - FLIP_STEP);
		if (c->slide != 0)
			break;
		t->phase[d]++;
		break;
	case 4:
		AaTouch_ScreenFill1C(s);        /* 0x02094030: the record's slots cleared */
		s->cursor_x = 0x20;
		s->cursor_y = 0x24;
		s->word28 = 0xC0;
		s->word2a = 0x13;
		s->word3e = (int16_t) (GRID_X0 + (Col(c) & 3u) * GRID_STEP);
		s->word40 = (int16_t) (GRID_Y0 + (Col(c) >> 2) * GRID_STEP);
		s->word42 = 10;
		s->byte3b = 0;
		s->word58 = ICON_FULL;
		s->word78 = 0;
		s->byte6f = 1;
		s->worda6 = 0;
		s->worda8 = 0x38;
		s->wordac = 0x60;
		t->phase[d]++;
		break;
	case 5:
		if (!AaPiece_Cleared(&t->pieces))
			break;
		AaPort_TouchArt((g->state_b3 == 1 || g->state_b3 == 2) ? 5 : 8);
		EntryLayout(g);
		if (SpecialPresent(g))
			AaPiece_Bits(&t->pieces, PIECE_PRESENT, AA_PIECE_WANTED, 0);
		if (g->state_b3 != 1 && g->state_b3 != 2) {
			AaPiece_Remember(&t->pieces);
			TabPieces(t, c->profiles, 1, 0);
			AaPiece_Bits(&t->pieces, c->profiles ? PIECE_PROFILES : PIECE_EVIDENCE,
			             AA_PIECE_WANTED, 1);
		}
		t->phase[d]++;
		break;
	case 6:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		t->busy_word = 0;
		t->request = 0;
		TakeElements(g, s, AA_TS_RECORD);
		t->mode[d] = 2;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

// Mode 9, sub_02093B8C: **leaving to present, or to the fifth case's
// screen.** The frame and the label slide to the middle and the plates
// drop, ten frames' hold, the label rises off, then the way out by b3.
static void ListLeaveBy(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;
	int v, done;

	switch (t->phase[d]) {
	case 0:
		done = 1;
		if (s->word3e < 0x61) {
			v = s->word3e + 8;
			s->word3e = (int16_t) (v < 0x60 ? v : 0x60);
			if (v < 0x60)
				done = 0;
		} else {
			v = s->word3e - 8;
			s->word3e = (int16_t) (v < 0x61 ? 0x60 : v);
			if (v >= 0x61)
				done = 0;
		}
		if (s->word40 < 0x41) {
			v = s->word40 + 8;
			s->word40 = (int16_t) (v < 0x40 ? v : 0x40);
			if (v < 0x40)
				done = 0;
		} else {
			v = s->word40 - 8;
			s->word40 = (int16_t) (v < 0x41 ? 0x40 : v);
			if (v >= 0x41)
				done = 0;
		}
		v = s->word42 + 3;
		s->word42 = (int16_t) (v < 0x22 ? s->word42 + 8 : 0x22);
		if (v < 0x22)
			done = 0;
		v = (int16_t) s->word8e - 8;
		s->word8e = (uint16_t) (v < PLATE_BELOW ? PLATE_BELOW : v);
		if (v > PLATE_BELOW)
			done = 0;
		v = s->worda6 - 8;
		s->worda6 = (int16_t) (v < PLATE_BELOW ? PLATE_BELOW : v);
		if (v > PLATE_BELOW)
			done = 0;
		if (c->slide + FLIP_STEP < ENTRY_COUNT) {
			c->slide = (uint16_t) (c->slide + FLIP_STEP);
			done = 0;
		} else {
			c->slide = ENTRY_COUNT;
		}
		if (!done)
			break;
		s->dir38 = 1;
		s->byte1f = LEAVE_HOLD;
		t->phase[d]++;
		break;
	case 1:
		if (s->byte1f) {
			s->byte1f--;
			break;
		}
		if (s->word40 - 0x10 > -0x40) {
			s->word40 = (int16_t) (s->word40 - 0x10);
			break;
		}
		s->word40 = -0x40;
		s->dir38 = 0;
		t->phase[d]++;
		break;
	case 2:
		t->request = 0;
		t->busy_word = 0;
		LeaveBy(ctx, g, t->state_b3[d]);
		break;
	case 3:
		// The fifth case's screen 0x10 in this record's place.
		g->state_trap = 1;
		break;
	default:
		break;
	}
}

void AaTouch_State0B(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;

	switch (t->mode[t->depth]) {
	case 0: ListSetup(ctx, g); break;
	case 1: ListEnter(ctx, g); break;
	case 2: ListInput(ctx, g, pad); break;
	case 3: ListLeave(ctx, g); break;
	case 4: ListTurn(ctx, g); break;
	case 5: ListTab(ctx, g); break;
	case 6: ListForced(ctx, g, pad); break;
	case 7: ListToDetail(ctx, g); break;
	case 8: ListFromDetail(ctx, g); break;
	case 9: ListLeaveBy(ctx, g); break;
	case 10:
		// sub_02093834: the fifth case's guided walk of the record.
		g->state_trap = 1;
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// -- state 0C, the detail -----------------------------------------------

// Mode 0, sub_020925CC: the words' rests -- or, coming back after a
// present, the saved cursor and the panel's start off the right -- the
// pieces the item earns, and the elements.
static void DetailSetup(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		// fill8(record + 0x1C, 0, 0x9C) first (0x02092628): the detail
		// starts from a clean record. Not done until 2026-10-26, and its
		// way out (DetailLeave) ran on whatever the last detail or step
		// had left -- 3 to 40 frames where the DS takes 25.
		AaTouch_ScreenFill1C(s);
		s->byte3b = 1;
		s->byte6f = 0;
		if (t->restore_cursor == 1) {
			c->profiles = 0;
			c->row = c->saved_row;
			c->col = c->saved_col;
			if (c->col + c->row * 8u >= AA_RECORD_SLOTS
			    || g->screen->evidence[c->col + c->row * 8u] == AA_RECORD_EMPTY) {
				c->row = 0;
				c->col = 0;
			}
			c->slide = 0;
			Show(g);
			s->cursor_x = 0x18;
			s->word2a = -0x30;
			s->word3e = DETAIL_IN_FROM;
			s->word8c = DETAIL_IN_FROM;
			g->sub_state = 8;
		}
		t->phase[d]++;
		break;
	case 1:
		AaPiece_Remember(&t->pieces);
		if (SpecialPresent(g))
			AaPiece_Bits(&t->pieces, PIECE_PRESENT, AA_PIECE_WANTED, 0);
		if (HasCheck(g))
			AaPiece_Bits(&t->pieces, PIECE_CHECK, AA_PIECE_WANTED, 0);
		if ((g->flags1 & AA_GF1_BIT8) || t->by_present)
			AaPiece_Bits(&t->pieces, PIECE_BACK, AA_PIECE_WANTED, 0);
		ButtonSet(g);
		t->phase[d]++;
		break;
	case 2:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		t->busy_word = 0;
		t->request = 0;
		TakeElements(g, s, AA_TS_DETAIL);
		if (t->demo) {
			g->state_trap = 1;      /* mode 8: the guided detail */
			break;
		}
		if (t->restore_cursor == 1) {
			t->restore_cursor = 0;
			t->mode[d] = 7;
		} else {
			t->mode[d] = 1;
		}
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

// Mode 1, sub_02091B18: **the detail waiting.** Left and Right step to
// the neighbouring item (the pen's drag does the same); A opens the
// Check when the item has one; B and the Back plate pop; R flips the
// tab; the requests are Present (0x1B) and Back (0x1F).
static void DetailInput(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;
	unsigned n, col, to, on;

	if (t->phase[d] == 1) {
		// A Check was asked for: once the second screen's fade is
		// done (+0x4E, always 0 here), the Check screen above.
		if (g->fade2_kind != 0)         /* 0x020924CC */
			return;
		t->mode[d] = 6;
		t->phase[d] = 0;
		AaTouch_Push(t, AA_TS_CHECK);   /* with +4, and its +0xB8 cleared */
		t->scr[t->depth].byteb8 = 0;
		return;
	}
	if (t->phase[d] == 2) {
		if (g->state_b3 == 1 || g->state_b3 == 2)
			TrialPresent(ctx, g, pad);
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			return;
		t->busy_word = 0;
		t->phase[d] = 0;
		return;
	}
	if (t->phase[d] != 0)
		return;
	n = Count(g, c->profiles);
	col = Col(c);
	to = col;
	on = OnPage(g, c);
	if (n > 1u && t->request == 0) {
		if (pad->pressed & AA_KEY_RIGHT) {
			s->dir38 = -1;
			to = col + 1u;
		} else if (pad->pressed & AA_KEY_LEFT) {
			s->dir38 = 1;
			to = col - 1u;
		}
		// The pen's drag (0x02091C4C) accumulates into +0x5E and
		// steps at eight: the mouse's, D16.
	}
	if (to != col) {
		AaSound_Effect(EFFECT_DETAIL_STEP);
		if ((int) to < 0) {
			if ((c->profiles ? c->profile_last_row : c->last_row) != 0)
				s->byteb8 = (uint8_t) (Row(c) != 0 ? 0x17 : 0x87);
			else
				s->byteb8 = (uint8_t) (on - 1 < 7u ? on - 1 : 7u);
		} else if (to < on) {
			s->byteb8 = (uint8_t) to;
		} else if ((c->profiles ? c->profile_last_row : c->last_row) != 0) {
			int more = Row(c) < (c->profiles ? c->profile_last_row : c->last_row);

			s->byteb8 = (uint8_t) (more ? 0x20 : 0x40);
		} else {
			s->byteb8 = 0;
		}
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		t->mode[d] = 2;
		t->phase[d] = 0;
		return;
	}
	if (t->request != 0) {
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		if (t->request == REQ_DET_BACK) {
			AaSound_Effect(EFFECT_BACK);
			g->sub_state = 1;
			AaTouch_Pop(t);
			return;
		}
		if (t->request != REQ_REC_PRESENT)
			return;
		// Two down, not one: the list is under the detail, and the
		// screen it was opened over is under that (0x02091F64,
		// `sub r3, r3, #2`; 0x02092000 tests the same r3).
		if (d >= 2 && t->state[d - 2] == AA_TS_TEXT2) {
			t->depth = 0;
			t->mode[0] = 6;
			t->phase[0] = 0;
			t->state_b3[0] = 0;
			return;
		}
		if (t->state[0] == AA_TS_PANEL) {
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = (uint8_t) (g->sub_state == 7 ? 3 : 2);
			return;
		}
		if (d >= 2 && t->state[d - 2] == AA_TS_TEXT) {
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = 1;
		}
		return;
	}
	// **The Check plate**, (176, 160) on the DS's touch screen, is A on
	// the Loopy (DIFFERENCES, the court record). The DS's own pad A here
	// is gated by +0xE44 bit 0 (0x02092040), which nothing sets: the
	// detail's opening writes it 0, and A on a detail does nothing (seen
	// on the DS, notes\bizhawk\e44_check.lua, 2026-10-26). So A does what
	// a tap on the plate does, and only where the item has a Check and so
	// the plate -- not, as this was until then, on the bit taken as set,
	// which also played the plate's sound under items with no plate.
	if ((pad->pressed & AA_KEY_A) && HasCheck(g)) {
		AaSound_Effect(EFFECT_CHOOSE);
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		t->mode[d] = 4;
		t->phase[d] = 0;
		return;
	}
	if (pad->pressed & AA_KEY_B) {
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		AaSound_Effect(EFFECT_BACK);
		g->sub_state = 1;
		AaTouch_Pop(t);
		return;
	}
	if (g->state_b3 != 1 && g->state_b3 != 2) {
		if (pad->pressed & AA_KEY_R) {
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			AaSound_Effect(EFFECT_TAB);
			t->mode[d] = 3;
			t->phase[d] = 0;
			return;
		}
		if ((t->byte_e4e & 1u) && (pad->pressed & AA_KEY_X)) {
			AaSound_Effect(EFFECT_CHOOSE);
			AaInv_FreeElements(g, s);
			AaInv_Busy3(t);
			t->mode[d] = 5;
			t->phase[d] = 0;
			t->state_b3[d] = 4;
		}
		return;
	}
	Choose(g, c);
	if (!PresentOpen(ctx, g))       /* 0x02092390-0x020923B8 */
		return;
	if (g->state_b3 == 2) {
		if (pad->pressed & AA_KEY_X) {
			AaSound_Effect(EFFECT_CHOOSE);
			AaInv_SetGameWord(g, IDLE_WORD);
			AaTouch_Request(t, REQ_REC_PRESENT, g->lives);
		}
		return;
	}
	TrialPresent(ctx, g, pad);
}

// Mode 2, sub_02091844: **the next item slides in**, sixteen frames
// across, and the cursor lands by the code the step left.
static void DetailStep(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		/* 0x02083C28, 0x02083CB4: the incoming item's textures */
		s->word3e = s->word5e;
		t->phase[d]++;
		break;
	case 1:
		s->byte3b = 0;
		if (s->dir38 != 1) {
			s->word3e = (int16_t) (s->word3e < -0xFF ? -0x100 : s->word3e - 0x10);
			s->word40 = (int16_t) (s->word3e + 0x100);
			if (s->word3e == -0x100)
				t->phase[d]++;
			s->word60 = (int16_t) ((s->word60 - 0xC) & 0xF);
		} else {
			s->word3e = (int16_t) (s->word3e < 0x100 ? s->word3e + 0x10 : 0x100);
			s->word40 = (int16_t) (s->word3e - 0x100);
			if (s->word3e == 0x100)
				t->phase[d]++;
			s->word60 = (int16_t) ((s->word60 + 0xC) & 0xF);
		}
		break;
	case 2:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		t->busy_word = 0;
		s->byte3b = 1;
		LandByCode(g, s->byteb8);
		AaPiece_Remember(&t->pieces);
		AaPiece_Bits(&t->pieces, PIECE_PRESENT, AA_PIECE_WANTED, !SpecialPresent(g));
		AaPiece_Bits(&t->pieces, PIECE_CHECK, AA_PIECE_WANTED, !HasCheck(g));
		ButtonSet(g);
		TakeElements(g, s, AA_TS_DETAIL);
		AaTouch_ScreenFill1C(s);        /* 0x02091AF4: the step's record cleared */
		s->byte3b = 1;
		t->mode[d] = 1;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

// Mode 3, sub_02091404: **the tab flips on the detail**, sixteen
// frames, then the other list's item at its own cursor.
static void DetailTab(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		TabFlipOut(t, c->profiles);
		c->slide = 0;
		t->phase[d]++;
		break;
	case 1:
		c->slide = (uint16_t) (c->slide + DETAIL_FLIP_STEP);
		if (c->slide < DETAIL_FLIP_END)
			break;
		c->slide = 0;
		c->profiles = (uint8_t) (1u - c->profiles);
		Show(g);
		t->phase[d]++;
		break;
	case 2:
		if (!AaPiece_Cleared(&t->pieces))
			break;
		AaPiece_Remember(&t->pieces);
		if (g->state_b3 != 1 && g->state_b3 != 2 && !t->by_present)
			AaPiece_Bits(&t->pieces, PIECE_PRESENT, AA_PIECE_WANTED, !SpecialPresent(g));
		AaPiece_Bits(&t->pieces, PIECE_CHECK, AA_PIECE_WANTED, !HasCheck(g));
		TabPieces(t, c->profiles, 1, 1);
		ButtonSet(g);
		t->phase[d]++;
		break;
	case 3:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		t->busy_word = 0;
		t->request = 0;
		TakeElements(g, s, AA_TS_DETAIL);
		t->mode[d] = 1;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

// Mode 5, sub_020902B0: **leaving the detail** by b3 -- the header
// rises, the panel slides off right (twenty-two frames), a hold of ten,
// the plate drops, then the way out.
static void DetailLeave(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;
	int v;

	switch (t->phase[d]) {
	case 0:
		// The English layout moves the other tab's word too.
		v = s->word2a - 0x10;
		s->word2a = (int16_t) (v < -0x2F ? -0x30 : v);
		v = s->cursor_x + 8;
		s->cursor_x = (int16_t) (v < 0x18 ? v : 0x18);
		if (s->word2a != -0x30 || s->cursor_x != 0x18)
			break;
		s->byte1f = 0;
		t->phase[d]++;
		break;
	case 1:
		if (s->byte1f) {
			s->byte1f--;
			break;
		}
		v = s->word3e + 0x10;
		s->word3e = (int16_t) (v < DETAIL_IN_FROM ? v : DETAIL_IN_FROM);
		v = (int16_t) s->word8c + 0x10;
		if (v < 0x50) {
			s->word8c = (uint16_t) v;
			break;
		}
		s->word8c = 0x50;
		s->byte1f = LEAVE_HOLD;
		t->phase[d]++;
		break;
	case 2: {
		int done = 1;

		if (s->byte1f == 0) {
			v = (int16_t) s->word8e - 0x10;
			if (v > -0x80)
				s->word8e = (uint16_t) v;
			done = v < -0x7F;
			if (done)
				s->word8e = (uint16_t) -0x80;
		} else {
			s->byte1f--;
		}
		v = s->word3e + 0x10;
		if (v < DETAIL_IN_FROM) {
			s->word3e = (int16_t) v;
			done = 0;
		} else {
			s->word3e = DETAIL_IN_FROM;
		}
		if (done)
			t->phase[d]++;
		break;
	}
	case 3:
		DetailLeaveBy(ctx, g, t->state_b3[d]);
		break;
	case 4:
		g->state_trap = 1;      /* the fifth case's screen 0x10 */
		break;
	default:
		break;
	}
}

// Mode 6, sub_020900FC: **back from the Check**: the layout and art
// again, then the elements and mode 1.
static void DetailFromCheck(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		AaTouch_Layout(t, (g->state_b3 == 1 || g->state_b3 == 2) ? LAYOUT_TRIAL
		                                                          : LAYOUT_RECORD);
		if (SpecialPresent(g))
			AaPiece_Bits(&t->pieces, PIECE_PRESENT, AA_PIECE_WANTED, 0);
		if (HasCheck(g))
			AaPiece_Bits(&t->pieces, PIECE_CHECK, AA_PIECE_WANTED, 0);
		ButtonSet(g);
		t->phase[d]++;
		break;
	case 1:
		if (!AaPiece_Cleared(&t->pieces))
			break;
		AaPort_TouchArt((g->state_b3 == 1 || g->state_b3 == 2) ? 5 : 8);
		AaFrame_Fade2Start(g, 1, 1, 1, 0x1F);   /* 0x02090230 */
		t->phase[d]++;
		break;
	case 2:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		if (g->fade2_kind != 0)         /* 0x02090268: the second screen's fade */
			return;
		t->busy_word = 0;
		t->request = 0;
		TakeElements(g, s, AA_TS_DETAIL);
		t->mode[d] = 1;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

// Mode 7, 0x0208FFA0 (a bare label the export missed; read from the
// listing): **the detail slides in after a present** -- the panel from
// 0x160 by 0x10 a frame, five frames' hold, the header's two words
// home, and mode 1.
static void DetailSlideIn(AaCtx *ctx, AaGlobals *g)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	unsigned d = t->depth;
	int v;

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		v = s->word3e - 0x10;
		if (v > 0) {
			s->word3e = (int16_t) v;
			s->word8c = (uint16_t) v;
			break;
		}
		s->word8c = 0;
		s->word3e = 0;
		s->byte1f = DETAIL_IN_HOLD;
		t->phase[d]++;
		break;
	case 1:
		if (s->byte1f) {
			s->byte1f--;
			break;
		}
		v = s->word2a + 0x10;
		s->word2a = (int16_t) (v < 0 ? v : 0);
		v = s->cursor_x - 8;
		s->cursor_x = (int16_t) (v > 0 ? v : 0);
		if (s->word2a != 0 || s->cursor_x != 0)
			break;
		s->byte1f = 0;
		t->phase[d]++;
		break;
	case 2:
		if (s->byte1f) {
			s->byte1f--;
			break;
		}
		t->mode[d] = 1;
		t->phase[d] = 0;
		break;
	default:
		break;
	}
}

// Mode 4, sub_020905B8: **the Check.** The item's picture from the table
// at 0x020B1390 takes the touch screen -- here the view -- behind a
// fade of that screen (sub_02017AA8; the port's view fades with it,
// AaRecord_CheckLevel); a paged entry turns its pages on A and the
// directions (0xF1: A, Right and Down forward, Left and Up back,
// wrapping), the pages being the rows after the
// first *other* row with the same picture; B or the Back plate takes
// it down and the room's picture comes back. The fifth case's models
// (kind 1 and 2, phases 7-10, touch state 0D) are not here.
#define CHECK_PAD_ANY   (AA_KEY_A | AA_KEY_RIGHT | AA_KEY_LEFT | AA_KEY_UP | AA_KEY_DOWN)
#define CHECK_PAD_NEXT  (AA_KEY_A | AA_KEY_RIGHT | AA_KEY_DOWN)
#define CHECK_ARROW_X   0xECu           /* sub_02023A08(.., 1): the second screen's */
#define CHECK_ARROW_Y   0xA0u
#define LAYOUT_CHECK    0x1Cu

static const AaCheckRow *CheckRow(unsigned n)
{
	return &aa_check_rows[n < AA_CHECK_ROWS ? n : 0];
}

// 0x02090D3C: the first row that is not this one with the same picture.
static unsigned CheckBase(unsigned idx)
{
	unsigned n;

	for (n = 0; n < AA_CHECK_ROWS; ++n)
		if (n != idx && aa_check_rows[n].picture == aa_check_rows[idx].picture)
			return n;
	return AA_CHECK_ROWS;
}

static void CheckShow(AaGlobals *g, unsigned picture)
{
	/* sub_0201EC30, sub_0205D77C(picture, 0), sub_0201E164, sub_0203ADD0(0xD) */
	AaPort_PictureNow(picture);
	AaInvest_RoomDetail(g, picture);
	AaScene_PictureShow(g, picture);
	AaPort_TouchVram(0x0D);
}

static void DetailCheck(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;
	AaTouchScreen *s = AaInv_Scr(t);
	AaListCursor *c = Cursor(t);
	unsigned d = t->depth;
	unsigned item = ItemAt(g, c);
	unsigned idx = item < AA_ITEMS ? aa_item_check[item] : 0u;
	const AaCheckRow *row = CheckRow(idx);

	(void) ctx;
	switch (t->phase[d]) {
	case 0:
		s->byte52 = 0;
		AaFrame_Fade2Start(g, 2, 1, 1, 0xD);  /* sub_02017AA8: the second screen fades out */
		AaTouch_Layout(t, LAYOUT_EMPTY);
		s->byte55 = 1;
		t->phase[d]++;
		break;
	case 1:
		if (g->fade2_kind != 0)         /* 0x0209069C: the second screen's fade */
			return;
		if (row->pages == 0xFFu) {
			// The fifth case's models (0x020906D4, sub_0206B480): not
			// ported. They keep the room's picture too and clear +0x698.
			g->state_trap = 1;
			break;
		}
		t->picture = g->scene->picture;         /* 0x02090764 */
		// The 0x77 and 0x9F flag settings are the fifth case's.
		CheckShow(g, row->picture);
		AaTouch_Layout(t, LAYOUT_CHECK);
		AaInv_LayoutPans(g, LAYOUT_CHECK);
		t->busy_byte = row->kind != 0 ? 0x20 : 0x22;
		t->phase[d]++;
		break;
	case 2:
		if (!AaPiece_Cleared(&t->pieces))
			break;
		AaPort_TouchArt(9);
		/* [0x020CE23C + 0xA4] |= 0x800: a display word the port does not model */
		s->byte6f = 1;
		s->byte2f = 0;
		if (row->pages) {
			int e = AaElement_TakeFirst(g->elements, 0, 8, 0xFF, 0xA0, 0x20, AA_HIT_TAP);

			if (e >= 0 && s->taken < AA_TOUCH_ELEMENTS)
				s->element[s->taken++] = (uint8_t) e;
			/* sub_020239B4(1): the second screen's arrow set up */
		}
		AaFrame_Fade2Start(g, 1, 1, 1, 0xD);  /* sub_02017AA8: and fades in */
		t->phase[d]++;
		break;
	case 3:
		if (g->fade2_kind != 0)         /* 0x02090A2C: the second screen's fade */
			return;
		t->busy_word = 0;
		if (row->pages) {
			static const uint8_t bob[6] = { 0, 1, 2, 3, 2, 1 };

			/* sub_02023A08(0, 1): the arrow, bobbing */
			AaPort_Arrow(CHECK_ARROW_X + bob[(g->frames / 3u) % 6u], CHECK_ARROW_Y);
			if (pad->pressed & CHECK_PAD_ANY) {
				unsigned base = CheckBase(idx);

				AaSound_Effect(EFFECT_CHOOSE);
				if (!(pad->pressed & CHECK_PAD_NEXT))
					s->byte2f = (uint8_t) (s->byte2f == 0 ? row->pages - 1u : s->byte2f - 1u);
				else
					s->byte2f = (uint8_t) (s->byte2f == row->pages - 1u ? 0u : s->byte2f + 1u);
				CheckShow(g, CheckRow(base + s->byte2f)->picture);
			}
		}
		/* kind 1 with L (0x200): the model, phase 7 -- the fifth case's */
		if (t->request != REQ_DET_BACK && !(pad->pressed & AA_KEY_B))
			break;
		AaSound_Effect(EFFECT_BACK);
		/* sub_0202396C: the arrow off */
		AaInv_FreeElements(g, s);
		AaInv_Busy3(t);
		AaFrame_Fade2Start(g, 2, 1, 1, 0xD);  /* sub_02017AA8 */
		t->phase[d]++;
		break;
	case 4:
		if (g->fade2_kind != 0)         /* 0x02090CA4: the second screen's fade */
			return;
		AaTouch_Layout(t, (g->state_b3 == 1 || g->state_b3 == 2) ? LAYOUT_TRIAL
		                                                          : LAYOUT_RECORD);
		if ((g->flags1 & AA_GF1_BIT8) || t->by_present)
			AaPiece_Bits(&t->pieces, PIECE_BACK, AA_PIECE_WANTED, 0);
		if (HasCheck(g))
			AaPiece_Bits(&t->pieces, PIECE_CHECK, AA_PIECE_WANTED, 0);
		ButtonSet(g);
		/* sub_020444E0(sl, depth - 2): the parent screen's VRAM mode */
		t->phase[d]++;
		break;
	case 5:
		if (!AaPiece_Cleared(&t->pieces))
			break;
		AaPort_TouchArt((g->state_b3 == 1 || g->state_b3 == 2) ? 5 : 8);
		AaFrame_Fade2Start(g, 1, 1, 1, 0xD);  /* sub_02017AA8 */
		s->byte6f = 0;
		t->phase[d]++;
		break;
	case 6:
		if (!AaPiece_Settled(&t->pieces) || t->busy_byte != 0)
			break;
		if (g->fade2_kind != 0)         /* 0x020910FC: the second screen's fade */
			return;
		/* sub_0201EC30(display, [scene + 0xC]), sub_0205D77C: the room again */
		AaPort_PictureNow(g->scene->picture);
		AaInvest_RoomDetail(g, g->scene->picture);
		s->byte55 = 0;
		t->busy_word = 0;
		t->request = 0;
		TakeElements(g, s, AA_TS_DETAIL);
		t->mode[d] = 1;
		t->phase[d] = 0;
		break;
	default:
		// 7..10: the model's own (sub_0206B450, sub_0206A6D4).
		g->state_trap = 1;
		break;
	}
}

// Whether the Check has the view: its picture is up from the frame it
// is loaded to the frame the detail's art is laid again (phase 5), which
// is what the second screen fades back in on.
int AaRecord_CheckUp(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0;

	return t->state[d] == AA_TS_DETAIL && t->mode[d] == 4
	       && t->phase[d] >= 2 && t->phase[d] <= 4;
}

// The four sub_02017AA8 fades above are the second screen's, which is
// where the DS has the record and the Check; the port has both in the
// view, so the view takes that screen's level (display + 0xA0) while
// they run. They are all to and from black (kinds 1 and 2).
unsigned AaRecord_CheckLevel(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0;

	if (t->state[d] != AA_TS_DETAIL || t->mode[d] != 4 || t->phase[d] > 6)
		return 0;
	return g->display->brightness2;
}

int AaRecord_CheckPaged(const AaGlobals *g)
{
	unsigned item = ItemAt(g, &g->touch->cursor);
	unsigned idx = item < AA_ITEMS ? aa_item_check[item] : 0u;

	return CheckRow(idx)->pages != 0;
}

void AaTouch_State0C(AaCtx *ctx, AaGlobals *g, const AaPad *pad)
{
	AaTouch *t = g->touch;

	switch (t->mode[t->depth]) {
	case 0: DetailSetup(ctx, g); break;
	case 1: DetailInput(ctx, g, pad); break;
	case 2: DetailStep(ctx, g); break;
	case 3: DetailTab(ctx, g); break;
	case 4: DetailCheck(ctx, g, pad); break;
	case 5: DetailLeave(ctx, g); break;
	case 6: DetailFromCheck(ctx, g); break;
	case 7: DetailSlideIn(ctx, g); break;
	case 8:
		// sub_0208FDB8: the fifth case's guided detail.
		g->state_trap = 1;
		break;
	default:
		g->state_trap = 1;
		break;
	}
}

// What the platform asks: is either record screen the current one, and
// which item the cursor is on.
//
// Not the list at mode 0, phase 0: its draw, sub_020928E0, returns at
// once there, so the list is first drawn after ListSetup's phase 0 has
// loaded the page and the name -- and the frame that pushed it, which
// the port draws after the push, keeps the screen it had. Drawn there,
// it was the grid empty under the last item's name for as long as the
// next frame's unpacking took.
int AaRecord_ScreenUp(const AaGlobals *g)
{
	const AaTouch *t = g->touch;
	unsigned d = t->depth < AA_TOUCH_DEPTH ? t->depth : 0;
	unsigned kind = t->state[d];

	if (kind == AA_TS_RECORD && t->mode[d] == 0 && t->phase[d] == 0)
		return 0;
	return kind == AA_TS_RECORD || kind == AA_TS_DETAIL;
}

unsigned AaRecord_CursorItem(const AaGlobals *g)
{
	return ItemAt(g, &g->touch->cursor);
}

int AaRecord_HasCheck(const AaGlobals *g)
{
	return HasCheck(g);
}
